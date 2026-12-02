// DriverForge — lienzo de objetos (cajas y punteros), animación del flujo y vista del Object Manager
#include "app.h"
#include <cmath>

namespace {
struct VField { df::FieldView f; bool visible = true; };
struct VBox {
    std::wstring key, title, subtitle, family; u64 addr = 0, size = 0; bool dead = false; int col = 0;
    std::vector<VField> fields; int hidden = 0; df::Obj* obj = nullptr; std::wstring note, doc;
    std::vector<df::CodeRef> code; std::vector<df::FieldEdit> edits; df::CodeRef created;
};
struct FamDef { const wchar_t* label; u32 color; };
FamDef fam(const std::wstring& f) {
    if (f == L"DRIVER") return { L"DRIVER", 0xFF4D6D }; if (f == L"DRIVER_EXT") return { L"DRIVER_EXT", 0xFF7A90 }; if (f == L"LDR") return { L"LDR", 0x22D3EE };
    if (f == L"DEVICE") return { L"DEVICE", 0x4DA3FF }; if (f == L"FILE") return { L"FILE", 0xFFB020 }; if (f == L"IRP") return { L"IRP", 0xFF8A3D }; if (f == L"STACK") return { L"STACK", 0xF97316 };
    if (f == L"MDL") return { L"MDL", 0xE879F9 }; if (f == L"PROCESS") return { L"PROCESO", 0xA970FF }; if (f == L"TOKEN") return { L"TOKEN", 0xFFD84D }; if (f == L"THREAD") return { L"HILO", 0xC77DFF };
    if (f == L"HANDLE_TABLE" || f == L"HANDLE") return { L"HANDLE", 0xFB923C }; if (f == L"OBJ_HEADER") return { L"OBJ_HEADER", 0x7C8BA1 }; if (f == L"SEC_DESC") return { L"SEC_DESC", 0x10B981 };
    if (f == L"SYMLINK") return { L"SYMLINK", 0x38BDF8 }; if (f == L"UNICODE_STRING") return { L"STRING", 0x94A3B8 }; if (f == L"EXT") return { L"EXTENSIÓN", 0x60A5FA }; if (f == L"POOL") return { L"POOL", 0x9CA3AF };
    return { L"ESTRUCTURA", 0x8B9CB3 };
}
int colFor(const std::wstring& schema) {
    if (schema == L"EPROCESS" || schema == L"ETHREAD" || schema == L"TOKEN" || schema == L"HANDLE_TABLE") return 0;
    if (schema == L"HANDLE_TABLE_ENTRY") return 1;
    if (schema == L"FILE_OBJECT" || schema == L"IO_SECURITY_CONTEXT") return 2;
    if (schema == L"IRP" || schema == L"IO_STACK_LOCATION" || schema == L"MDL" || schema == L"POOL_IO") return 3;
    if (schema == L"OBJECT_SYMBOLIC_LINK" || schema == L"DEVICE_OBJECT" || schema == L"SECURITY_DESCRIPTOR" || schema == L"EXT" || schema == L"DEVOBJ_EXTENSION") return 4;
    return 5;
}
const float kBoxW = 400, kColW = 470, kRow = 21;
std::vector<VBox> g_boxes; std::map<std::wstring, int> g_index;
D2D1_RECT_F g_canvas{};
double g_lastClock = -1; bool g_wantFit = false;

std::wstring tagText(u32 tag) { std::wstring t; for (int i = 0; i < 4; i++) { wchar_t ch = (wchar_t)((tag >> (i * 8)) & 0xFF); t += iswprint(ch) ? ch : L'.'; } return t; }
const df::StructDef* extType(df::Drv* d, u64 size) {
    if (!d || !d->unit) return nullptr;
    for (auto& kv : d->unit->structs) if (kv.second && kv.second->complete && (u64)kv.second->size == size) return kv.second.get();
    return nullptr;
}
void memRows(VBox& b, u64 base, u64 size) {
    for (u64 o = 0; o < size && o < 256; o += 8) {
        df::FieldView f; f.name = L"+" + df::hexw(o, 2, false); f.off = (u32)o; f.size = (u32)std::min<u64>(8, size - o); f.type = L"bytes";
        std::wstring hx, as; for (u64 i = 0; i < f.size; i++) { u8 c = 0; A.w.read(base + o + i, &c, 1); hx += df::hexw(c, 2, false) + L" "; as += (c >= 32 && c < 127) ? (wchar_t)c : L'·'; }
        u64 q = 0; A.w.read(base + o, &q, std::min<u32>(8, f.size)); f.raw = q;
        f.value = hx + L" " + as; f.editable = f.size == 8; f.important = o < 64;
        if (f.size == 8 && (q >> 48) == 0xFFFF) { f.ptr = true; f.target = q; }
        b.fields.push_back({ f, f.important });
    }
}
float boxHeight(const VBox& b, const BoxUi& u);
void buildBoxes() {
    g_boxes.clear(); g_index.clear();
    auto& w = A.w; auto& st = A.st;
    // límites de objetos «muertos» que se siguen mostrando
    std::map<std::wstring, int> deadCount;
    std::vector<const df::Obj*> objs; for (auto& kv : w.objs) objs.push_back(&kv.second);
    std::sort(objs.begin(), objs.end(), [](auto a, auto b) { return a->addr > b->addr; });
    std::set<u64> sysOwned; if (!st.showSystem) if (auto sp = w.system()) { sysOwned = { sp->eprocess, sp->token, sp->ethread, sp->handleTable }; }
    for (auto po : objs) {
        auto& o = *po;
        const std::wstring& s = o.schema;
        bool show = s == L"DRIVER_OBJECT" || s == L"DEVICE_OBJECT" || s == L"FILE_OBJECT" || s == L"IRP" || s == L"IO_STACK_LOCATION" || s == L"MDL" || s == L"OBJECT_SYMBOLIC_LINK" ||
                    s == L"EPROCESS" || s == L"TOKEN" || s == L"ETHREAD" || s == L"HANDLE_TABLE" || s == L"HANDLE_TABLE_ENTRY" || s == L"IO_SECURITY_CONTEXT" || s == L"SECURITY_DESCRIPTOR";
        if (st.showDriverExt && (s == L"DRIVER_EXTENSION" || s == L"KLDR_DATA_TABLE_ENTRY" || s == L"DEVOBJ_EXTENSION")) show = true;
        if (st.showHeaders && (s == L"OBJECT_HEADER" || s == L"OBJECT_HEADER_NAME_INFO")) show = true;
        if (!show || sysOwned.count(o.addr)) continue;
        if (s == L"OBJECT_HEADER" && sysOwned.count(o.addr + 0x30)) continue;
        if (s == L"SECURITY_DESCRIPTOR") { bool used = false; for (auto& kv : w.objs) if (kv.second.schema == L"DEVICE_OBJECT" && w.fget(kv.first, L"SecurityDescriptor") == o.addr) used = true; if (!used) continue; }
        if (o.dead) {
            if (!st.showDead) continue;
            int lim = (s == L"IRP" || s == L"IO_STACK_LOCATION") ? 2 : (s == L"HANDLE_TABLE_ENTRY" || s == L"MDL") ? 2 : 3;
            if (++deadCount[s] > lim) continue;
        }
        VBox b; b.obj = const_cast<df::Obj*>(&o); b.key = BoxKey(o); b.addr = o.addr; b.dead = o.dead; b.title = o.schema; b.family = df::ObjFamily(o);
        if (s == L"OBJECT_SYMBOLIC_LINK") b.family = L"SYMLINK";
        b.subtitle = (o.label.empty() ? L"" : o.label + L"  ·  ") + df::addrw(o.addr) + (o.dead ? L"  ·  liberado" : L"");
        b.note = o.note; b.col = colFor(s); b.code = o.code; b.edits = o.edits; b.created = o.created;
        auto sch = df::GetSchema(s); b.size = sch ? sch->size : 0;
        for (auto& f : df::ViewObject(w, o)) {
            bool vis = f.important || f.edited || f.warn;
            if (f.name.compare(0, 14, L"MajorFunction[") == 0) vis = f.important;
            b.fields.push_back({ f, vis });
        }
        g_boxes.push_back(std::move(b));
        // DeviceExtension tipada
        if (s == L"DEVICE_OBJECT" && !o.dead) {
            u64 ext = w.fget(o.addr, L"DeviceExtension"); u64 sz = w.fget(o.addr, L"Size"); sz = sz > 0x150 ? sz - 0x150 : 0;
            if (ext && sz) {
                VBox e; e.key = L"EXT@" + df::hexw(ext, 16, false); e.addr = ext; e.size = sz; e.family = L"EXT"; e.col = 4;
                df::Drv* d = nullptr; for (auto& dd : w.drvs) if (dd->name == o.ownerDriver) d = dd.get();
                const df::StructDef* sd = extType(d, sz);
                e.title = sd ? sd->name : L"DeviceExtension"; e.subtitle = std::to_wstring(sz) + L" bytes contiguos al DEVICE_OBJECT  ·  " + df::addrw(ext);
                if (sd) for (auto& fld : sd->fields) {
                    df::FieldView f; f.name = fld.name; f.type = fld.t->str(); f.off = fld.off; f.size = df::TypeSize(fld.t); f.important = true; f.editable = fld.t->k == df::Type::Int || fld.t->k == df::Type::Ptr;
                    if (fld.t->k == df::Type::Array && fld.t->base && (fld.t->base->isChar || fld.t->base->isWChar)) {
                        std::wstring sv; int cs = fld.t->base->isWChar ? 2 : 1; for (int i = 0; i < fld.t->count && i < 80; i++) { u64 ch = 0; w.read(ext + fld.off + i * cs, &ch, cs); if (!ch) break; sv += (wchar_t)ch; }
                        f.value = L"\"" + sv + L"\""; f.editable = false;
                    } else if (fld.t->k == df::Type::Ptr) { u64 q = 0; w.read(ext + fld.off, &q, 8); f.raw = q; f.ptr = true; f.target = q; f.value = df::addrw(q) + L"  " + w.describeAddr(q); }
                    else if (fld.t->k == df::Type::Int) { u64 q = 0; w.read(ext + fld.off, &q, std::min(8, fld.t->size)); f.raw = q; f.value = df::hexw(q) + L" (" + std::to_wstring(q) + L")"; }
                    else { std::wstring hx; for (int i = 0; i < std::min(16, f.size ? (int)f.size : 0); i++) { u8 c = 0; w.read(ext + fld.off + i, &c, 1); hx += df::hexw(c, 2, false) + L" "; } f.value = hx; }
                    e.fields.push_back({ f, true });
                } else memRows(e, ext, sz);
                g_boxes.push_back(std::move(e));
            }
        }
    }
    // reservas de pool vivas de los drivers y SystemBuffer recientes
    for (auto& d : w.drvs) for (u64 a : d->pool) {
        auto it = w.mem.find(a); if (it == w.mem.end() || it->second.freed) continue;
        VBox b; b.key = L"MEM@" + df::hexw(a, 16, false); b.addr = a; b.size = it->second.size; b.family = L"POOL"; b.col = 5;
        b.title = L"Pool '" + tagText(it->second.tag) + L"'"; b.subtitle = std::to_wstring(it->second.size) + L" bytes de " + d->name + L"  ·  " + df::addrw(a);
        b.note = it->second.allocLine ? L"Reservado en la línea " + std::to_wstring(it->second.allocLine) : L"";
        if (it->second.allocLine) b.created = { L"drv:" + d->name, it->second.allocLine, L"" };
        memRows(b, a, it->second.size);
        g_boxes.push_back(std::move(b));
    }
    if (w.lastIrp) {
        u64 sb = w.fget(w.lastIrp, L"AssociatedIrp.SystemBuffer");
        auto it = w.mem.find(sb);
        if (sb && it != w.mem.end()) {
            VBox b; b.key = L"MEM@" + df::hexw(sb, 16, false); b.addr = sb; b.size = it->second.size; b.family = L"POOL"; b.col = 3; b.dead = it->second.freed;
            b.title = L"SystemBuffer"; b.subtitle = std::to_wstring(it->second.size) + L" bytes de pool 'Ioc '  ·  " + df::addrw(sb) + (b.dead ? L"  ·  liberado" : L"");
            memRows(b, sb, it->second.size);
            g_boxes.push_back(std::move(b));
        }
    }
    for (size_t i = 0; i < g_boxes.size(); i++) g_index[g_boxes[i].key] = (int)i;
    // colocación de las cajas nuevas
    double now = A.now();
    std::map<int, float> colBottom;
    for (auto& b : g_boxes) { auto it = A.boxes.find(b.key); if (it != A.boxes.end() && it->second.placed && !it->second.hidden) colBottom[b.col] = std::max(colBottom[b.col], it->second.y + std::max(60.f, it->second.h)); }
    bool placedNew = false; float nx0 = 1e9f, ny0 = 1e9f, nx1 = -1e9f, ny1 = -1e9f;
    for (auto& b : g_boxes) {
        auto& u = A.boxes[b.key];
        if (!u.placed) {
            u.x = b.col * kColW; u.y = colBottom.count(b.col) ? colBottom[b.col] + 30 : 0;
            if (b.family == L"OBJ_HEADER") { for (auto& o : g_boxes) if (o.addr == b.addr + 0x30 || o.addr == b.addr + 0x50) { auto& ou = A.boxes[o.key]; if (ou.placed) { u.x = ou.x - kColW * 0.55f; u.y = ou.y; } } }
            u.placed = true; u.bornAt = now; if (b.dead) u.collapsed = true;
            u.h = boxHeight(b, u);
            colBottom[b.col] = std::max(colBottom.count(b.col) ? colBottom[b.col] : 0.f, u.y + u.h);
            placedNew = true; nx0 = std::min(nx0, u.x); ny0 = std::min(ny0, u.y); nx1 = std::max(nx1, u.x + kBoxW); ny1 = std::max(ny1, u.y + std::min(u.h, 500.f));
        }
    }
    // si aparecen objetos fuera de la vista, se reencuadra el lienzo
    if (placedNew && A.st.autoFollow && RWd(g_canvas) > 50) {
        float vx0 = A.camX, vy0 = A.camY, vx1 = A.camX + RWd(g_canvas) / A.zoom, vy1 = A.camY + RHt(g_canvas) / A.zoom;
        if (nx0 < vx0 || nx1 > vx1 || ny0 < vy0 || ny1 > vy1) g_wantFit = true;
    }
    // marcar cajas cambiadas desde el último fotograma
    if (g_lastClock < 0) g_lastClock = w.clock;
    if (w.clock > g_lastClock) { for (auto& b : g_boxes) if (b.obj && b.obj->changedAt > g_lastClock) A.boxes[b.key].changedAt = now; g_lastClock = w.clock; }
    if (w.clock < g_lastClock) g_lastClock = w.clock;
}
int boxForAddr(u64 a) {
    if (!a) return -1;
    for (size_t i = 0; i < g_boxes.size(); i++) if (g_boxes[i].addr == a) return (int)i;
    for (size_t i = 0; i < g_boxes.size(); i++) { auto& b = g_boxes[i]; if (b.size && a > b.addr && a < b.addr + b.size) return (int)i; }
    return -1;
}
float boxHeight(const VBox& b, const BoxUi& u) {
    if (u.collapsed) return 46;
    int n = 0; bool more = false; for (auto& f : b.fields) { if (f.visible || u.showAll) n++; else more = true; }
    float h = 46 + n * kRow + (more || u.showAll ? kRow : 0) + 8;
    if (!b.note.empty()) h += kRow;
    h += 24; // pestaña de código
    if (u.codeOpen) h += (b.code.size() + b.edits.size() + (b.created.line ? 1 : 0)) * 19.f + 8;
    return h;
}
float fieldY(const VBox& b, const BoxUi& u, int fi) {
    if (u.collapsed) return u.y + 23;
    float y = u.y + 46 + (b.note.empty() ? 0 : kRow);
    for (int i = 0; i < fi; i++) if (b.fields[i].visible || u.showAll) y += kRow;
    if (!b.fields[fi].visible && !u.showAll) return u.y + 23;
    return y + kRow / 2;
}
void openFieldEditor(const VBox& b, int fi) {
    auto& f = b.fields[fi].f;
    A.ef = EditFieldState(); A.ef.obj = b.addr; A.ef.boxKey = b.key; A.ef.field = f.name; A.ef.off = f.off; A.ef.size = f.size ? std::min<u32>(8, f.size) : 8; A.ef.isPtr = f.ptr; A.ef.type = f.type; A.ef.orig = f.raw;
    A.ef.text = df::hexw(f.raw);
    if (f.name == L"(SDDL)") { A.ef.sddl = true; A.ef.text = f.value; }
    std::wstring sch = b.obj ? b.obj->schema : L"";
    auto addFlags = [&](const wchar_t* prefix) { for (auto& n : df::ConstNamesWithPrefix(prefix)) { i64 v; if (df::BuiltinConstant(n, v) && v && !(v & (v - 1))) A.ef.flags.push_back({ n, (u64)v }); } };
    if (sch == L"DEVICE_OBJECT" && f.name == L"Flags") addFlags(L"DO_");
    if (sch == L"FILE_OBJECT" && f.name == L"Flags") addFlags(L"FO_");
    if (sch == L"DEVICE_OBJECT" && f.name == L"Characteristics") for (auto n : { L"FILE_DEVICE_SECURE_OPEN", L"FILE_REMOVABLE_MEDIA", L"FILE_READ_ONLY_DEVICE", L"FILE_REMOTE_DEVICE", L"FILE_AUTOGENERATED_DEVICE_NAME", L"FILE_CHARACTERISTIC_PNP_DEVICE" }) { i64 v; if (df::BuiltinConstant(n, v)) A.ef.flags.push_back({ n, (u64)v }); }
    if (f.name.compare(0, 13, L"MajorFunction") == 0 || f.name == L"DriverUnload") {
        A.ef.choices.push_back({ L"nt!IopInvalidDeviceRequest", A.w.irpMjInvalid() }); A.ef.choices.push_back({ L"NULL", 0 });
        for (auto& d : A.w.drvs) if (d->loaded) for (auto& fa : d->funcAddr) A.ef.choices.push_back({ d->name + L"!" + fa.first, fa.second });
    }
    if (f.name == L"IoStatus.Status" || f.name == L"FinalStatus") for (auto n : { L"STATUS_SUCCESS", L"STATUS_ACCESS_DENIED", L"STATUS_INVALID_DEVICE_REQUEST", L"STATUS_BUFFER_TOO_SMALL", L"STATUS_PENDING" }) { i64 v; if (df::BuiltinConstant(n, v)) A.ef.choices.push_back({ n, (u64)(u32)v }); }
    A.modal = Modal::EditField; A.focus = L"ef"; A.caret[L"ef"] = A.ef.text.size(); A.selAnchor = 0;
}
}

// ---------------------------------------------------------------- edición de campos
void CommitFieldEdit() {
    auto& ef = A.ef; auto& w = A.w;
    df::Obj* o = w.obj(ef.obj);
    if (ef.sddl) {
        df::SecDesc sd; std::wstring err;
        if (!df::ParseSddl(ef.text, sd, err)) { ef.err = err; return; }
        auto it = w.sds.find(ef.obj); if (it == w.sds.end()) { ef.err = L"Descriptor no encontrado"; return; }
        df::FieldEdit fe; fe.field = L"DACL (SDDL)"; fe.before = it->second.sddl(); sd.owner = it->second.owner; sd.group = it->second.group; it->second = sd; fe.after = sd.sddl();
        if (!w.ops.empty() && w.ops.back().failed) fe.isFix = true;
        fe.when = L"editado en el lienzo"; if (o) { o->edits.push_back(fe); o->changedAt = w.clock + 0.5; }
        for (auto& kv : w.objs) if (kv.second.schema == L"DEVICE_OBJECT" && w.fget(kv.first, L"SecurityDescriptor") == ef.obj) kv.second.edits.push_back(fe);
        w.clock += 1; A.modal = Modal::None; A.focus.clear(); ToastMsg(L"Descriptor de seguridad modificado", fe.isFix ? T.danger : T.link); return;
    }
    // valor: hexadecimal, decimal o nombres simbólicos unidos por |
    u64 v = 0; bool ok = true; std::wstring txt = df::trimw(ef.text);
    for (auto& part : df::splitw(txt, L'|')) {
        std::wstring p = df::trimw(part); if (p.empty()) continue;
        i64 k; wchar_t* end = nullptr;
        if (df::BuiltinConstant(p, k)) { v |= (u64)k; continue; }
        bool found = false; for (auto& c : ef.choices) if (c.first == p) { v |= c.second; found = true; }
        if (found) continue;
        u64 x = (df::startsw(p, L"0x")) ? wcstoull(p.c_str() + 2, &end, 16) : wcstoull(p.c_str(), &end, df::startsw(p, L"FFFF") || p.find_first_of(L"ABCDEFabcdef`") != std::wstring::npos ? 16 : 10);
        if (p.find(L'`') != std::wstring::npos) { std::wstring q; for (wchar_t c : p) if (c != L'`') q += c; x = wcstoull(q.c_str(), &end, 16); }
        else if (end && *end) { ok = false; break; }
        v |= x;
    }
    if (!ok) { ef.err = L"Valor no válido: usa hexadecimal (0x…), decimal o nombres de constantes separados por |"; return; }
    u64 before = 0; w.read(ef.obj + ef.off, &before, ef.size);
    if (!w.write(ef.obj + ef.off, &v, ef.size)) { ef.err = L"No se puede escribir en esa dirección"; return; }
    df::FieldEdit fe; fe.field = ef.field; fe.before = df::hexw(before); fe.after = df::hexw(v); fe.when = L"editado en el lienzo";
    if (!w.ops.empty() && w.ops.back().failed) for (auto& s : w.ops.back().steps) if (s.kind >= 3 && (s.to == ef.obj || s.from == ef.obj)) fe.isFix = true;
    // si el objeto no es del Object Manager (DeviceExtension, pool) se anota en la caja virtual
    if (o) { o->edits.push_back(fe); o->changedAt = w.clock + 0.5; }
    else if (df::Obj* oc = w.objContaining(ef.obj, nullptr)) { fe.field = L"+" + df::hexw(ef.off) + L" " + ef.field; oc->edits.push_back(fe); }
    w.clock += 1;
    A.modal = Modal::None; A.focus.clear();
    ToastMsg(ef.field + L": " + fe.before + L" → " + fe.after + (fe.isFix ? L"  (corrección)" : L""), fe.isFix ? T.danger : T.link);
}

// ---------------------------------------------------------------- navegación
void FocusObj(u64 addr) {
    buildBoxes();
    int i = boxForAddr(addr); if (i < 0) { ToastMsg(L"Ese objeto no se muestra en el lienzo (" + A.w.describeAddr(addr) + L")", T.warn); return; }
    auto& u = A.boxes[g_boxes[i].key]; u.hidden = false; u.collapsed = false;
    A.selObj = g_boxes[i].addr; A.canvasTab = 0;
    float cw = RWd(g_canvas) > 10 ? RWd(g_canvas) : 900, ch = RHt(g_canvas) > 10 ? RHt(g_canvas) : 600;
    A.tZoom = std::max(A.zoom, 0.75f); A.tCamX = u.x + kBoxW / 2 - cw / 2 / A.tZoom; A.tCamY = u.y - ch * 0.18f / A.tZoom; A.camAnim = true;
}
void FitCanvas() {
    buildBoxes(); g_wantFit = false;
    float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f; int n = 0;
    for (auto& b : g_boxes) { auto& u = A.boxes[b.key]; if (u.hidden) continue; n++; minx = std::min(minx, u.x); miny = std::min(miny, u.y); maxx = std::max(maxx, u.x + kBoxW); maxy = std::max(maxy, u.y + std::min(u.h > 0 ? u.h : 300.f, 900.f)); }
    if (!n) return;
    float cw = RWd(g_canvas), ch = RHt(g_canvas);
    float z = clampv(std::min((cw - 60) / (maxx - minx), (ch - 60) / (maxy - miny)), 0.15f, 1.2f);
    A.tZoom = z; A.tCamX = minx - (cw / z - (maxx - minx)) / 2; A.tCamY = miny - 30 / z; A.camAnim = true;
}

// ---------------------------------------------------------------- dibujo del mundo
void DrawGraphWorld(bool interactive, const D2D1_RECT_F& vw, float ox, float oy) {
    double now = A.now(); float z = A.zoom;
    auto SR = [&](const D2D1_RECT_F& r) { return RC(ox + (r.left - A.camX) * z, oy + (r.top - A.camY) * z, ox + (r.right - A.camX) * z, oy + (r.bottom - A.camY) * z); };
    for (auto& b : g_boxes) A.boxes[b.key].h = boxHeight(b, A.boxes[b.key]);
    // paso del flujo animado
    u64 flowFrom = 0, flowTo = 0; double stepAge = 0; int stepKind = 0;
    if (A.flowOp >= 0 && A.flowOp < (int)A.w.ops.size()) {
        auto& op = A.w.ops[A.flowOp];
        int idx = A.flowSel >= 0 ? A.flowSel : (A.flowAnimating ? A.flowStepsShown - 1 : -1);
        if (idx >= 0 && idx < (int)op.steps.size()) { flowFrom = op.steps[idx].from; flowTo = op.steps[idx].to; stepKind = op.steps[idx].kind; stepAge = A.flowSel >= 0 ? fmod(now, 1.2) : (now - A.flowStart) - idx / (3.2 * A.st.animSpeed); }
    }
    // aristas
    struct E { float x1, y1, x2, y2; bool hi, back, dead; std::wstring label; };
    std::vector<E> edges;
    for (auto& b : g_boxes) {
        auto& u = A.boxes[b.key]; if (u.hidden) continue;
        for (int i = 0; i < (int)b.fields.size(); i++) {
            auto& f = b.fields[i].f; if (!f.ptr || !f.target) continue;
            int ti = boxForAddr(f.target); if (ti < 0 || g_boxes[ti].key == b.key) continue;
            auto& tb = g_boxes[ti]; auto& tu = A.boxes[tb.key]; if (tu.hidden) continue;
            if (!b.fields[i].visible && !u.showAll && !u.collapsed) { /* los punteros ocultos salen de la cabecera */ }
            float y1 = fieldY(b, u, i), x1 = u.x + kBoxW, x2 = tu.x, y2 = tu.y + 23; bool back = false;
            if (tu.x + kBoxW / 2 < u.x + kBoxW / 2) { x1 = u.x; x2 = tu.x + kBoxW; back = true; }
            bool hi = interactive && (A.selObj == b.addr || A.selObj == tb.addr);
            edges.push_back({ x1, y1, x2, y2, hi, back, b.dead || tb.dead, f.name });
        }
    }
    for (int pass = 0; pass < 2; pass++) for (auto& e : edges) {
        if ((pass == 1) != e.hi) continue;
        float dx = std::max(60.f, fabsf(e.x2 - e.x1) * 0.45f) * (e.back ? -1 : 1);
        if (e.back && e.x2 > e.x1) dx = -dx;
        u32 c = e.hi ? T.accent : T.accentDim;
        G.bezier(e.x1, e.y1, e.x1 + dx, e.y1, e.x2 - dx, e.y2, e.x2, e.y2, c, e.dead ? 0.15f : e.hi ? 0.95f : (T.dark ? 0.4f : 0.55f), e.hi ? 2.f : 1.2f, true);
        G.circle(e.x1, e.y1, e.hi ? 3.f : 2.2f, c, e.hi ? 1 : 0.7f);
        if ((e.hi || z > 0.9f) && !e.label.empty()) {
            float mx = (e.x1 + e.x2) / 2, my = (e.y1 + e.y2) / 2, w = G.measure(e.label, F_MONO_S) + 12;
            G.rfill(RW(mx - w / 2, my - 9, w, 18), 9, T.bg, 0.85f); G.rstroke(RW(mx - w / 2, my - 9, w, 18), 9, c, e.hi ? 0.8f : 0.3f);
            G.text(e.label, RW(mx - w / 2, my - 9, w, 18), F_MONO_S, e.hi ? T.accent : T.dim, 1, AL_CENTER);
        }
    }
    // recorrido: todos los saltos ya mostrados de la operación actual quedan dibujados y numerados,
    // para ver de un vistazo el camino completo (proceso → handle → FILE_OBJECT → DEVICE_OBJECT → DRIVER_OBJECT…)
    if (A.flowOp >= 0 && A.flowOp < (int)A.w.ops.size()) {
        auto& op = A.w.ops[A.flowOp];
        int last = A.flowSel >= 0 ? A.flowSel : (A.flowAnimating ? A.flowStepsShown - 1 : (int)op.steps.size() - 1);
        int n = 0; std::vector<std::pair<int, int>> seen;
        for (int k = 0; k <= last && k < (int)op.steps.size(); k++) {
            auto& st = op.steps[k]; int a = boxForAddr(st.from), b2 = boxForAddr(st.to);
            if (a < 0 || b2 < 0 || a == b2) continue;
            n++;
            bool dup = false; for (auto& sp : seen) if (sp.first == a && sp.second == b2) dup = true;
            if (dup) continue; seen.push_back({ a, b2 });
            auto& fu = A.boxes[g_boxes[a].key]; auto& tu = A.boxes[g_boxes[b2].key]; if (fu.hidden || tu.hidden) continue;
            float x1 = fu.x + kBoxW, y1 = fu.y + 30, x2 = tu.x, y2 = tu.y + 30;
            if (tu.x + kBoxW / 2 < fu.x + kBoxW / 2) { x1 = fu.x; x2 = tu.x + kBoxW; }
            float dx = std::max(60.f, fabsf(x2 - x1) * 0.45f) * (x2 >= x1 ? 1 : -1);
            u32 c = st.kind >= 3 ? T.danger : st.kind == 2 ? T.warn : st.kind == 1 ? T.ok : T.accent;
            G.bezier(x1, y1, x1 + dx, y1, x2 - dx, y2, x2, y2, c, k == last ? 0.0f : 0.55f, 1.8f, true);
            float mx = (x1 + x2) / 2, my = (y1 + y2) / 2;
            G.circle(mx, my, 10, T.bg, 0.95f); G.circle(mx, my, 10, c, 0.3f);
            G.text(std::to_wstring(n), RW(mx - 10, my - 9, 20, 18), F_SANS_S, c, 1, AL_CENTER);
        }
    }
    // animación: un pulso viaja del objeto origen al destino del paso actual
    int fi = boxForAddr(flowFrom), ti = boxForAddr(flowTo);
    if (fi >= 0 && ti >= 0 && fi != ti) {
        auto& fu = A.boxes[g_boxes[fi].key]; auto& tu = A.boxes[g_boxes[ti].key];
        float x1 = fu.x + kBoxW, y1 = fu.y + 23, x2 = tu.x, y2 = tu.y + 23;
        if (tu.x + kBoxW / 2 < fu.x + kBoxW / 2) { x1 = fu.x; x2 = tu.x + kBoxW; }
        float dx = std::max(60.f, fabsf(x2 - x1) * 0.45f) * (x2 >= x1 ? 1 : -1);
        u32 c = stepKind >= 3 ? T.danger : stepKind == 2 ? T.warn : T.accent;
        G.bezier(x1, y1, x1 + dx, y1, x2 - dx, y2, x2, y2, c, 0.85f, 2.6f, true);
        float t = (float)clampv(stepAge * 1.6, 0.0, 1.0); if (A.flowSel >= 0) t = (float)fmod(now * 0.9, 1.0);
        float mt = 1 - t; float bx = mt * mt * mt * x1 + 3 * mt * mt * t * (x1 + dx) + 3 * mt * t * t * (x2 - dx) + t * t * t * x2;
        float by = mt * mt * mt * y1 + 3 * mt * mt * t * y1 + 3 * mt * t * t * y2 + t * t * t * y2;
        G.circle(bx, by, 9, c, 0.25f); G.circle(bx, by, 5, c, 1);
    }
    // cajas
    for (auto& b : g_boxes) {
        auto& u = A.boxes[b.key]; if (u.hidden) continue;
        auto br = RW(u.x, u.y, kBoxW, u.h);
        if (br.right < vw.left || br.left > vw.right || br.bottom < vw.top || br.top > vw.bottom) continue;
        auto fd = fam(b.family); u32 fc = fd.color;
        bool sel = interactive && A.selObj == b.addr;
        bool isTo = b.addr && (b.addr == flowTo || (ti >= 0 && g_boxes[ti].key == b.key));
        float born = (float)std::max(0.0, 1.2 - (now - u.bornAt)), chg = (float)std::max(0.0, 1.8 - (now - u.changedAt));
        float alpha = b.dead ? 0.55f : 1.f;
        G.rfill(RW(u.x + 4, u.y + 6, kBoxW, u.h), 10, T.shadow, T.dark ? 0.55f : 0.12f);
        if (sel) G.rfill(RW(u.x - 4, u.y - 4, kBoxW + 8, u.h + 8), 13, fc, 0.14f);
        if (isTo) { float p = 0.5f + 0.5f * sinf((float)now * 6); G.rfill(RW(u.x - 7, u.y - 7, kBoxW + 14, u.h + 14), 15, stepKind >= 3 ? T.danger : T.accent, 0.12f + 0.12f * p); }
        if (born > 0) G.rfill(RW(u.x - 6, u.y - 6, kBoxW + 12, u.h + 12), 14, T.accent, born * 0.25f);
        G.rfill(br, 10, T.panel, alpha);
        G.push(RW(u.x, u.y, kBoxW, 40)); G.rfill(RW(u.x, u.y, kBoxW, 50), 10, fc, (T.dark ? 0.2f : 0.16f) * alpha); G.pop();
        G.fill(RW(u.x, u.y + 8, 4, 26), fc, alpha);
        G.text(b.title, RC(u.x + 14, u.y + 5, u.x + kBoxW - 90, u.y + 24), F_TITLE, b.dead ? T.dim : T.textHi);
        G.text(b.subtitle, RC(u.x + 14, u.y + 23, u.x + kBoxW - 12, u.y + 38), F_MONO_S, Mix(fc, T.text, T.dark ? 0.25f : 0.5f), alpha);
        G.text(fd.label, RC(u.x + kBoxW - 150, u.y + 5, u.x + kBoxW - 66, u.y + 22), F_SANS_S, fc, 0.8f, AL_RIGHT);
        G.line(u.x, u.y + 40, u.x + kBoxW, u.y + 40, fc, 0.35f);
        G.rstroke(br, 10, sel ? fc : chg > 0 ? T.accent : T.border, sel ? 1 : chg > 0 ? chg / 1.8f : 1, sel ? 2 : 1);
        if (interactive) {
            std::wstring key = b.key; u64 addr = b.addr;
            auto ib = [&](float off, wchar_t ic, const std::wstring& id, std::function<void()> f, const std::wstring& tip, bool act) {
                auto rr = RW(u.x + kBoxW - off, u.y + 6, 20, 18); bool hv = Hovered(id);
                if (hv) G.rfill(rr, 4, T.raised); G.icon(ic, rr, act ? T.accent : hv ? T.textHi : T.dim, 1, F_ICON_S); HitAt(SR(rr), id, f, tip);
            };
            ib(54, IC_CLOSE, L"bx:hide:" + key, [key] { A.boxes[key].hidden = true; }, L"Ocultar del lienzo (se puede volver a mostrar desde el menú)", false);
            ib(32, u.pinned ? IC_PIN : IC_UNPIN, L"bx:pin:" + key, [key] { A.boxes[key].pinned = !A.boxes[key].pinned; }, u.pinned ? L"Desfijar" : L"Fijar posición", u.pinned);
            ib(10, u.collapsed ? IC_DOWN : IC_UP, L"bx:col:" + key, [key] { A.boxes[key].collapsed = !A.boxes[key].collapsed; }, u.collapsed ? L"Expandir" : L"Colapsar", false);
            auto shr = SR(RW(u.x, u.y, kBoxW, 40));
            std::wstring tip = b.title + L"\n" + b.subtitle;
            if (b.obj) { auto s = df::GetSchema(b.obj->schema); if (s) tip += L"\n\n" + s->doc; }
            tip += L"\n\nArrastra para mover · doble clic: colapsar";
            Hit& h = HitAt(RC(shr.left, shr.top, shr.right - 64 * z, shr.bottom), L"bx:hdr:" + key, [addr] { A.selObj = addr; A.selField = -1; }, tip, 2);
            h.drag = [key, addr](float dx, float dy) { auto& uu = A.boxes[key]; uu.x += dx / A.zoom; uu.y += dy / A.zoom; uu.pinned = true; A.selObj = addr; };
            h.dbl = [key] { A.boxes[key].collapsed = !A.boxes[key].collapsed; };
            h.rclick = [key, addr] {
                A.selObj = addr; A.ctx.clear();
                A.ctx.push_back({ L"Centrar", IC_FIT, [addr] { FocusObj(addr); } });
                A.ctx.push_back({ L"Mostrar todos los campos", IC_LIST, [key] { A.boxes[key].showAll = !A.boxes[key].showAll; } });
                A.ctx.push_back({ L"Ver código que lo tocó", IC_CODE, [key] { A.boxes[key].codeOpen = true; } });
                A.ctx.push_back({ L"Copiar como texto", IC_COPY, [key] { auto it = g_index.find(key); if (it == g_index.end()) return; auto& bb = g_boxes[it->second]; std::wstring s = bb.title + L"  " + bb.subtitle + L"\n"; for (auto& f : bb.fields) s += L"  +" + df::hexw(f.f.off, 3, false) + L" " + f.f.name + L" = " + f.f.value + L"\n"; CopyText(s); ToastMsg(L"Copiado"); } });
                A.ctx.push_back({ L"Ocultar", IC_CLOSE, [key] { A.boxes[key].hidden = true; } });
                A.modal = Modal::Context;
            };
        }
        if (u.collapsed) continue;
        float ry = u.y + 46;
        if (!b.note.empty()) {
            u32 nc = b.note[0] == L'✓' ? T.ok : b.note[0] == L'✗' ? T.danger : T.warn;
            G.fill(RW(u.x + 1, ry - 2, kBoxW - 2, kRow), nc, 0.14f); G.icon(IC_INFO, RW(u.x + 6, ry - 2, 16, kRow), nc, 1, F_ICON_S);
            G.text(b.note, RC(u.x + 26, ry - 2, u.x + kBoxW - 8, ry + kRow - 2), F_SANS_S, nc);
            if (interactive) HitAt(SR(RW(u.x, ry - 2, kBoxW, kRow)), L"bx:note:" + b.key, nullptr, b.note, 0);
            ry += kRow;
        }
        float nameW = kBoxW * 0.42f; bool hasMore = false;
        for (int i = 0; i < (int)b.fields.size(); i++) {
            auto& vf = b.fields[i]; auto& f = vf.f;
            if (!vf.visible && !u.showAll) { hasMore = true; continue; }
            if (ry > vw.bottom + 30 || ry + kRow < vw.top - 30) { ry += kRow; continue; }
            auto rr = RW(u.x + 1, ry, kBoxW - 2, kRow);
            std::wstring id = L"bx:f:" + b.key + L":" + std::to_wstring(i);
            bool hv = interactive && Hovered(id), fsel = interactive && A.selObj == b.addr && A.selField == i;
            if (fsel) G.fill(rr, fc, 0.16f); else if (hv) G.fill(rr, T.raised, 0.9f); else if (i % 2) G.fill(rr, T.panel2, 0.6f);
            if (f.edited) G.fill(RW(u.x + 1, ry, 3, kRow), f.good ? T.danger : T.link);
            G.text(f.name, RC(u.x + 10, ry, u.x + nameW, ry + kRow), F_SANS_S, T.dim, alpha);
            u32 vc = f.edited ? (f.good ? T.danger : T.link) : f.warn ? T.danger : f.ptr && f.target ? T.link : T.text;
            int tb = f.ptr ? boxForAddr(f.target) : -1;
            G.text(f.value, RC(u.x + nameW + 6, ry, u.x + kBoxW - (tb >= 0 ? 22 : 10), ry + kRow), F_MONO, vc, alpha);
            if (tb >= 0) G.icon(IC_RIGHT, RW(u.x + kBoxW - 20, ry, 14, kRow), vc, hv ? 1.f : 0.6f, F_ICON_S);
            if (interactive) {
                std::wstring tip = f.name + L"  (+" + df::hexw(f.off) + L", " + f.type + L")\n" + f.value + (f.tip.empty() ? L"" : L"\n\n" + f.tip);
                if (!f.bits.empty()) tip += L"\n\n" + df::joinw(f.bits, L"\n");
                if (f.editable && !b.dead) tip += L"\n\nDoble clic para editar el valor (queda registrado en la pestaña de código).";
                if (f.edited) for (auto& e : b.edits) if (e.field == f.name) tip += L"\n\nModificado: " + e.before + L" → " + e.after + (e.isFix ? L" (corrección)" : L"");
                u64 target = tb >= 0 ? f.target : 0; u64 addr = b.addr; std::wstring key = b.key;
                Hit& h = HitAt(SR(rr), id, [addr, i, target] { A.selObj = addr; A.selField = i; if (target) FocusObj(target); }, tip, target ? 1 : 0);
                if (f.editable && !b.dead) h.dbl = [key, i] { auto it = g_index.find(key); if (it != g_index.end()) openFieldEditor(g_boxes[it->second], i); };
                h.rclick = [key, i, target] {
                    auto it = g_index.find(key); if (it == g_index.end()) return; auto f2 = g_boxes[it->second].fields[i].f;
                    A.ctx.clear();
                    A.ctx.push_back({ L"Copiar valor", IC_COPY, [f2] { CopyText(f2.value); } });
                    if (f2.editable) A.ctx.push_back({ L"Editar valor…", IC_EDIT, [key, i] { auto it2 = g_index.find(key); if (it2 != g_index.end()) openFieldEditor(g_boxes[it2->second], i); } });
                    if (target) A.ctx.push_back({ L"Seguir el puntero", IC_LINK, [target] { FocusObj(target); } });
                    A.modal = Modal::Context;
                };
            }
            ry += kRow;
        }
        if (hasMore || u.showAll) {
            int extra = 0; for (auto& f : b.fields) if (!f.visible) extra++;
            auto rr = RW(u.x + 1, ry, kBoxW - 2, kRow); std::wstring id = L"bx:more:" + b.key;
            G.text(u.showAll ? L"▴ Mostrar solo los campos principales" : L"▾ " + std::to_wstring(extra) + L" campos más (estructura completa)", RC(u.x + 10, ry, u.x + kBoxW - 10, ry + kRow), F_SANS_S, Hovered(id) ? T.accent : T.dim);
            if (interactive) { std::wstring key = b.key; HitAt(SR(rr), id, [key] { A.boxes[key].showAll = !A.boxes[key].showAll; }); }
            ry += kRow;
        }
        ry += 4;
        // pestañita de código
        {
            int nc = (int)b.code.size(), ne = (int)b.edits.size(); bool fix = false; for (auto& e : b.edits) if (e.isFix) fix = true;
            auto tr = RW(u.x + 10, ry, 210, 20); std::wstring id = L"bx:code:" + b.key;
            u32 tc = ne ? (fix ? T.danger : T.link) : T.dim;
            G.rfill(tr, 6, ne ? tc : T.raised, ne ? 0.14f : (Hovered(id) ? 1.f : 0.7f)); G.rstroke(tr, 6, tc, 0.4f);
            G.icon(u.codeOpen ? IC_DOWN : IC_RIGHT, RW(tr.left + 4, tr.top, 14, 20), tc, 1, F_ICON_S);
            std::wstring lbl = L"</> código (" + std::to_wstring(nc + (b.created.line ? 1 : 0)) + L")" + (ne ? L" · " + std::to_wstring(ne) + (ne == 1 ? L" cambio" : L" cambios") : L"");
            G.text(lbl, RC(tr.left + 20, tr.top, tr.right - 4, tr.bottom), F_SANS_S, tc);
            if (interactive) { std::wstring key = b.key; HitAt(SR(tr), id, [key] { A.boxes[key].codeOpen = !A.boxes[key].codeOpen; }, L"Líneas de código que crearon o modificaron este objeto y cambios hechos a mano en el lienzo"); }
            ry += 24;
            if (u.codeOpen) {
                auto row = [&](const std::wstring& lineTxt, const std::wstring& code, u32 c, const std::wstring& doc, int line, const std::wstring& tip) {
                    auto r2 = RW(u.x + 10, ry, kBoxW - 20, 19); std::wstring id2 = L"bx:cl:" + b.key + L":" + std::to_wstring((int)ry);
                    if (Hovered(id2)) G.fill(r2, T.raised);
                    G.text(lineTxt, RC(r2.left + 4, r2.top, r2.left + 56, r2.bottom), F_MONO_S, c);
                    G.text(code, RC(r2.left + 58, r2.top, r2.right - 4, r2.bottom), F_MONO_S, c == T.dim ? T.text : c);
                    if (interactive) { std::wstring dd = doc; HitAt(SR(r2), id2, line ? std::function<void()>([dd, line] { std::wstring di; for (size_t k = 0; k < A.sc.drivers.size(); k++) if (L"drv:" + A.sc.drivers[k].name == dd) di = L"drv:" + std::to_wstring(k); for (size_t k = 0; k < A.sc.procs.size(); k++) if (L"proc:" + A.sc.procs[k].name == dd) di = L"proc:" + std::to_wstring(k); if (!di.empty()) EditorGotoLine(di, line); }) : nullptr, tip, line ? 1 : 0); }
                    ry += 19;
                };
                if (b.created.line) row(L"L" + std::to_wstring(b.created.line), L"creado: " + b.created.code, T.accent, b.created.doc, b.created.line, L"Línea que creó el objeto (clic: ir al código)");
                for (auto& c : b.code) row(L"L" + std::to_wstring(c.line), c.code, T.dim, c.doc, c.line, L"Línea que tocó este objeto (clic: ir al código)");
                for (auto& e : b.edits) row(e.isFix ? L"✎ fix" : L"✎", e.field + L" modificado: " + e.after + L" · original " + e.before, e.isFix ? T.danger : T.link, L"", 0,
                    std::wstring(e.isFix ? L"Cambio que CORRIGE el error de la última operación (rojo)." : L"Cambio manual que no corrige un error (azul).") + L"\nAntes: " + e.before + L"\nAhora: " + e.after + L"\n" + e.when);
            }
        }
    }
}

// ---------------------------------------------------------------- vista del Object Manager (estilo WinObj)
static void drawNamespace(const D2D1_RECT_F& r) {
    G.fill(r, T.panel);
    float treeW = std::min(300.f, RWd(r) * 0.36f);
    auto tr = RC(r.left, r.top, r.left + treeW, r.bottom), lr = RC(r.left + treeW + 1, r.top, r.right, r.bottom);
    G.fill(tr, T.bg2); G.line(tr.right, tr.top, tr.right, tr.bottom, T.border);
    // árbol de directorios
    float y = tr.top + 8 - A.nsScroll;
    std::function<void(std::shared_ptr<df::NsNode>, int)> walk = [&](std::shared_ptr<df::NsNode> n, int depth) {
        std::wstring path = n->path();
        bool sel = ieq(path, A.nsPath);
        auto rr = RW(tr.left + 4, y, treeW - 8, 22); std::wstring id = L"ns:t:" + path;
        if (y > tr.top - 22 && y < tr.bottom) {
            if (sel) G.rfill(rr, 5, T.sel); else if (Hovered(id)) G.rfill(rr, 5, T.raised);
            int created = 0; std::function<void(std::shared_ptr<df::NsNode>)> cnt = [&](std::shared_ptr<df::NsNode> k) { for (auto& kv : k->kids) { if (!kv.second->system) created++; cnt(kv.second); } }; cnt(n);
            G.icon(IC_FOLDER, RW(rr.left + 6 + depth * 14, y, 18, 22), sel ? T.accent : 0xE8B44A, 1, F_ICON_S);
            G.text(n == A.w.root ? L"\\" : n->name, RC(rr.left + 28 + depth * 14, y, rr.right - 30, y + 22), F_SANS_S, sel ? T.textHi : T.text);
            if (created) Pill(RW(rr.right - 28, y + 4, 24, 14), std::to_wstring(created), T.accent);
            HitAt(rr, id, [path] { A.nsPath = path; A.nsSel.clear(); });
        }
        y += 22;
        if (n == A.w.root || df::startsw(A.nsPath, path) || depth < 1) {
            std::vector<std::shared_ptr<df::NsNode>> dirs; for (auto& kv : n->kids) if (kv.second->type == L"Directory") dirs.push_back(kv.second);
            std::sort(dirs.begin(), dirs.end(), [](auto& a, auto& b) { return lowerw(a->name) < lowerw(b->name); });
            for (auto& d : dirs) walk(d, depth + 1);
        }
    };
    auto lowerw = [](std::wstring s) { return df::lowerw(s); }; (void)lowerw;
    G.push(tr); walk(A.w.root, 0); G.pop();
    { Hit& h = HitAt(tr, L"ns:tree", nullptr, L"", 0); h.wheel = [](float d) { A.nsScroll = std::max(0.f, A.nsScroll - d * 60); }; }
    // lista del directorio
    auto dir = A.w.nsDir(A.nsPath); if (!dir) { A.nsPath = L"\\"; dir = A.w.root; }
    auto hdr = RC(lr.left, lr.top, lr.right, lr.top + 34);
    G.fill(hdr, T.bg2); G.icon(IC_FOLDER, RW(hdr.left + 8, hdr.top, 20, 34), 0xE8B44A);
    G.text(A.nsPath, RC(hdr.left + 32, hdr.top, hdr.right - 10, hdr.bottom), F_MONO_B, T.textHi);
    float cy = hdr.bottom; float c1 = lr.left + 12, c2 = lr.left + std::max(200.f, RWd(lr) * 0.36f), c3 = c2 + 130;
    G.fill(RC(lr.left, cy, lr.right, cy + 24), T.panel2);
    G.text(L"Nombre", RW(c1, cy, 200, 24), F_SANS_B, T.dim); G.text(L"Tipo", RW(c2, cy, 120, 24), F_SANS_B, T.dim); G.text(L"Destino del enlace / objeto", RC(c3, cy, lr.right - 8, cy + 24), F_SANS_B, T.dim);
    cy += 26;
    std::vector<std::shared_ptr<df::NsNode>> items; for (auto& kv : dir->kids) items.push_back(kv.second);
    std::sort(items.begin(), items.end(), [](auto& a, auto& b) { if ((a->type == L"Directory") != (b->type == L"Directory")) return a->type == L"Directory"; return df::lowerw(a->name) < df::lowerw(b->name); });
    if (items.empty()) G.text(L"(directorio vacío: aquí aparecerán los objetos que creen los drivers)", RC(c1, cy + 10, lr.right - 10, cy + 40), F_SANS, T.faint);
    G.push(RC(lr.left, cy, lr.right, lr.bottom));
    for (auto& n : items) {
        if (cy > lr.bottom) break;
        auto rr = RC(lr.left + 4, cy, lr.right - 4, cy + 24); std::wstring id = L"ns:i:" + n->path();
        bool created = !n->system;
        if (ieq(A.nsSel, n->path())) G.rfill(rr, 5, T.sel); else if (Hovered(id)) G.rfill(rr, 5, T.raised); else if (created) G.rfill(rr, 5, T.accent, 0.07f);
        wchar_t ic = n->type == L"Directory" ? IC_FOLDER : n->type == L"SymbolicLink" ? IC_LINK : n->type == L"Device" ? IC_CHIP : n->type == L"Driver" ? IC_DRIVER : n->type == L"Type" ? (wchar_t)0xE8EC : IC_PAGE;
        G.icon(ic, RW(c1, cy, 18, 24), n->type == L"Directory" ? 0xE8B44A : n->type == L"SymbolicLink" ? 0x38BDF8 : n->type == L"Device" ? 0x4DA3FF : n->type == L"Driver" ? 0xFF4D6D : T.dim, 1, F_ICON_S);
        G.text(n->name, RC(c1 + 24, cy, c2 - 8, cy + 24), F_MONO, created ? T.textHi : T.text);
        G.text(n->type, RC(c2, cy, c3 - 8, cy + 24), F_SANS_S, T.dim);
        std::wstring tgt = n->type == L"SymbolicLink" ? (n->target.empty() ? L"(raíz: \\)" : n->target) : n->obj ? df::addrw(n->obj) : L"";
        if (created) tgt += L"   · creado por " + n->createdBy;
        G.text(tgt, RC(c3, cy, rr.right - 8, cy + 24), F_MONO_S, created ? T.accent : T.faint);
        std::wstring path = n->path(), type = n->type; u64 obj = n->obj;
        Hit& h = HitAt(rr, id, [path, obj] { A.nsSel = path; if (obj) FocusObj(obj); }, n->type == L"SymbolicLink" ? L"Enlace simbólico: al abrir esta ruta el Object Manager la reescribe con el destino y vuelve a empezar el análisis." : n->type == L"Device" ? L"Objeto Device: su procedimiento de análisis (IopParseDevice) crea el FILE_OBJECT y envía IRP_MJ_CREATE." : L"", 1);
        if (type == L"Directory") h.dbl = [path] { A.nsPath = path; A.nsSel.clear(); };
        cy += 25;
    }
    G.pop();
    G.text(L"Vista del Object Manager (como WinObj). Los directorios del sistema existen desde el arranque; lo que crean tus drivers aparece resaltado.", RC(lr.left + 12, lr.bottom - 26, lr.right - 12, lr.bottom - 4), F_SANS_S, T.faint);
}

void DrawCanvas(const D2D1_RECT_F& r) {
    G.fill(r, T.bg);
    auto bar = RC(r.left, r.top, r.right, r.top + 40);
    G.fill(bar, T.bg2); G.line(bar.left, bar.bottom - 0.5f, bar.right, bar.bottom - 0.5f, T.border);
    Tabs(RC(bar.left + 8, bar.top, bar.left + 400, bar.bottom), L"cvtab", { L"Objetos del kernel", L"Object Manager" }, A.canvasTab);
    float rx = bar.right - 8;
    auto tb = [&](wchar_t ic, const std::wstring& id, std::function<void()> f, const std::wstring& tip, bool act = false) { rx -= 30; IconButton(RW(rx, bar.top + 6, 28, 28), id, ic, f, tip, act); };
    if (A.canvasTab == 0) {
        tb(IC_FIT, L"cv:fit", [] { FitCanvas(); }, L"Ajustar a la vista (Ctrl+0)");
        tb(IC_LAYOUT, L"cv:layout", [] { for (auto& b : A.boxes) if (!b.second.pinned) b.second.placed = false; for (auto& b : A.boxes) b.second.placed = false; FitCanvas(); }, L"Recolocar todas las cajas por columnas (proceso → handle → FILE_OBJECT → IRP → DEVICE_OBJECT → DRIVER_OBJECT)");
        tb(IC_EYE, L"cv:show", [] { for (auto& b : A.boxes) b.second.hidden = false; }, L"Volver a mostrar las cajas ocultas");
        tb(IC_FILTER, L"cv:filter", [] {
            A.ctx.clear(); A.ctxX = A.mx - 200; A.ctxY = A.my + 16;
            A.ctx.push_back({ (A.st.showHeaders ? L"✓ " : L"   ") + std::wstring(L"Cabeceras OBJECT_HEADER"), 0, [] { A.st.showHeaders = !A.st.showHeaders; A.st.save(); } });
            A.ctx.push_back({ (A.st.showDriverExt ? L"✓ " : L"   ") + std::wstring(L"DRIVER_EXTENSION / KLDR / DEVOBJ_EXTENSION"), 0, [] { A.st.showDriverExt = !A.st.showDriverExt; A.st.save(); } });
            A.ctx.push_back({ (A.st.showDead ? L"✓ " : L"   ") + std::wstring(L"Objetos ya liberados (atenuados)"), 0, [] { A.st.showDead = !A.st.showDead; A.st.save(); } });
            A.ctx.push_back({ (A.st.showSystem ? L"✓ " : L"   ") + std::wstring(L"Proceso System (PID 4)"), 0, [] { A.st.showSystem = !A.st.showSystem; A.st.save(); } });
            A.modal = Modal::Context;
        }, L"Qué estructuras se muestran");
        tb(IC_ZOUT, L"cv:zout", [] { A.tZoom = std::max(0.15f, A.zoom / 1.25f); A.tCamX = A.camX; A.tCamY = A.camY; A.camAnim = true; }, L"Alejar");
        tb(IC_ZIN, L"cv:zin", [] { A.tZoom = std::min(2.5f, A.zoom * 1.25f); A.tCamX = A.camX; A.tCamY = A.camY; A.camAnim = true; }, L"Acercar");
    }
    auto c = RC(r.left, bar.bottom, r.right, r.bottom); g_canvas = c;
    if (A.canvasTab == 1) { drawNamespace(c); return; }
    G.push(c);
    float step = 28 * A.zoom; while (step < 14) step *= 2;
    float ox = fmodf(-A.camX * A.zoom, step), oy = fmodf(-A.camY * A.zoom, step); if (ox < 0) ox += step; if (oy < 0) oy += step;
    for (float gx = c.left + ox; gx < c.right; gx += step) for (float gy = c.top + oy; gy < c.bottom; gy += step) G.fill(RW(gx, gy, 1.4f, 1.4f), T.grid);
    {
        Hit& h = HitAt(c, L"canvas:bg", [] { A.selObj = 0; A.selField = -1; }, L"", 0);
        h.drag = [](float dx, float dy) { A.camX -= dx / A.zoom; A.camY -= dy / A.zoom; A.tCamX = A.camX; A.tCamY = A.camY; A.camAnim = false; };
        h.wheel = [](float d) {
            float wx = A.camX + (A.mx - g_canvas.left) / A.zoom, wy = A.camY + (A.my - g_canvas.top) / A.zoom;
            float nz = clampv(A.zoom * powf(1.15f, d), 0.12f, 2.5f);
            A.camX = wx - (A.mx - g_canvas.left) / nz; A.camY = wy - (A.my - g_canvas.top) / nz; A.zoom = nz; A.tCamX = A.camX; A.tCamY = A.camY; A.tZoom = nz; A.camAnim = false;
        };
    }
    buildBoxes();
    if (g_wantFit) { g_wantFit = false; FitCanvas(); }
    int visible = 0; for (auto& b : g_boxes) if (!A.boxes[b.key].hidden) visible++;
    if (!visible) {
        EmptyState(c, IC_GRAPH, L"El kernel está vacío", L"Pulsa «sc start» para cargar el driver: aparecerán su DRIVER_OBJECT, los DEVICE_OBJECT que cree y su descriptor de seguridad.\nDespués ejecuta el proceso con ▶ y verás el EPROCESS, el token, la tabla de handles, cada FILE_OBJECT y cada IRP con sus IO_STACK_LOCATION.\n\nRueda: zoom · arrastrar el fondo: desplazar · doble clic en un campo: editarlo");
    } else {
        D2D1_MATRIX_3X2_F m = D2D1::Matrix3x2F::Scale(A.zoom, A.zoom) * D2D1::Matrix3x2F::Translation(c.left - A.camX * A.zoom, c.top - A.camY * A.zoom);
        G.setXform(m);
        auto vw = RC(A.camX, A.camY, A.camX + RWd(c) / A.zoom, A.camY + RHt(c) / A.zoom);
        size_t h0 = A.hits.size();
        DrawGraphWorld(true, vw, c.left, c.top);
        for (size_t k = h0; k < A.hits.size();) {
            auto& hr = A.hits[k].r;
            hr.left = std::max(hr.left, c.left); hr.top = std::max(hr.top, c.top); hr.right = std::min(hr.right, c.right); hr.bottom = std::min(hr.bottom, c.bottom);
            if (hr.right <= hr.left || hr.bottom <= hr.top) A.hits.erase(A.hits.begin() + k); else k++;
        }
        G.resetXform();
        // minimapa
        float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
        for (auto& b : g_boxes) { auto& u = A.boxes[b.key]; if (u.hidden) continue; minx = std::min(minx, u.x); miny = std::min(miny, u.y); maxx = std::max(maxx, u.x + kBoxW); maxy = std::max(maxy, u.y + u.h); }
        minx = std::min(minx, vw.left); miny = std::min(miny, vw.top); maxx = std::max(maxx, vw.right); maxy = std::max(maxy, vw.bottom);
        auto mm = RW(c.right - 194, c.bottom - 124, 180, 110);
        G.rfill(mm, 8, T.bg2, 0.92f); G.rstroke(mm, 8, T.border);
        float s = std::min((RWd(mm) - 12) / (maxx - minx), (RHt(mm) - 12) / (maxy - miny));
        auto M = [&](float x, float y) { return D2D1::Point2F(mm.left + 6 + (x - minx) * s, mm.top + 6 + (y - miny) * s); };
        for (auto& b : g_boxes) { auto& u = A.boxes[b.key]; if (u.hidden) continue; auto p = M(u.x, u.y); G.fill(RW(p.x, p.y, std::max(2.f, kBoxW * s), std::max(2.f, std::min(u.h, 900.f) * s)), fam(b.family).color, A.selObj == b.addr ? 1.f : b.dead ? 0.25f : 0.6f); }
        auto v1 = M(vw.left, vw.top), v2 = M(vw.right, vw.bottom);
        G.stroke(RC(v1.x, v1.y, v2.x, v2.y), T.accent, 0.9f, 1.2f);
        Hit& h = HitAt(mm, L"minimap", nullptr, L"Minimapa: clic o arrastrar para moverte", 1);
        auto jump = [minx, miny, s, mm] { float wx = minx + (A.mx - mm.left - 6) / s, wy = miny + (A.my - mm.top - 6) / s; A.tCamX = wx - RWd(g_canvas) / 2 / A.zoom; A.tCamY = wy - RHt(g_canvas) / 2 / A.zoom; A.tZoom = A.zoom; A.camAnim = true; };
        h.click = jump; h.drag = [jump](float, float) { jump(); };
        G.text(fmt(L"%d%% · %d objetos", (int)(A.zoom * 100), visible), RW(mm.left, mm.top - 18, 180, 16), F_SANS_S, T.faint, 1, AL_RIGHT);
        // leyenda de colores de las ediciones
        auto lg = RW(c.left + 10, c.bottom - 30, 420, 22);
        G.rfill(lg, 11, T.bg2, 0.85f);
        G.fill(RW(lg.left + 10, lg.top + 6, 10, 10), T.danger); G.text(L"cambio que corrige un error", RW(lg.left + 26, lg.top, 170, 22), F_SANS_S, T.dim);
        G.fill(RW(lg.left + 206, lg.top + 6, 10, 10), T.link); G.text(L"cambio manual · doble clic en un campo para editar", RW(lg.left + 222, lg.top, 200, 22), F_SANS_S, T.dim);
    }
    G.pop();
}
