// DriverForge — mundo simulado: memoria, objetos, namespace del Object Manager, procesos y tokens
#include "sim.h"
namespace df {

std::wstring NsNode::path() const {
    auto p = parent.lock();
    if (!p) return L"\\";
    std::wstring pp = p->path();
    return (pp == L"\\" ? L"" : pp) + L"\\" + name;
}

World::World() { Reset(false); }

// ------------------------------------------------------------------ memoria
Region* World::find(u64 a, u64 len) {
    auto it = mem.upper_bound(a);
    if (it == mem.begin()) return nullptr;
    --it;
    Region& r = it->second;
    if (a >= r.base && a + len <= r.base + r.size && a + len >= a) return &r;
    return nullptr;
}
u64 World::alloc(u64 size, const std::wstring& kind, const std::wstring& owner, bool user, u32 pid, u32 tag, u64 fixedBase) {
    if (size == 0) size = 1;
    Region r; r.base = fixedBase; r.size = size; r.kind = kind; r.owner = owner; r.user = user; r.pid = pid; r.tag = tag;
    r.bytes = std::make_shared<std::vector<u8>>(size, 0);
    if (!r.base) r.base = poolAlloc(size, tag, owner); // no debería ocurrir
    mem[r.base] = r;
    return r.base;
}
u64 World::poolAlloc(u64 size, u32 tag, const std::wstring& owner, bool paged) {
    if (size == 0) size = 1;
    u64 hdr = (poolNext + 15) & ~15ull;
    u64 base = hdr + 0x10;                         // POOL_HEADER (16 bytes) delante
    Region r; r.base = base; r.size = size; r.kind = paged ? L"pool paginado" : L"pool no paginado"; r.owner = owner; r.tag = tag; r.paged = paged;
    r.bytes = std::make_shared<std::vector<u8>>(size, 0);
    mem[base] = r;
    poolNext = ((base + size + 15) & ~15ull) + 0x10 * (1 + (rnd() % 3));
    return base;
}
bool World::read(u64 a, void* out, u64 n) { Region* r = find(a, n); if (!r) return false; memcpy(out, r->ptr(a), n); return true; }
bool World::write(u64 a, const void* in, u64 n) { Region* r = find(a, n); if (!r) return false; memcpy(r->ptr(a), in, n); return true; }
std::wstring World::readWStr(u64 a, u64 maxChars) { std::wstring s; for (u64 i = 0; i < maxChars; i++) { u16 c; if (!read(a + i * 2, &c, 2) || !c) break; s += (wchar_t)c; } return s; }
std::string World::readAStr(u64 a, u64 maxChars) { std::string s; for (u64 i = 0; i < maxChars; i++) { char c; if (!read(a + i, &c, 1) || !c) break; s += c; } return s; }
std::wstring World::readUStr(u64 us) {
    u16 len = 0; u64 buf = 0;
    if (!read(us, &len, 2) || !read(us + 8, &buf, 8)) return L"";
    std::wstring s; for (u32 i = 0; i < len / 2u; i++) { u16 c = 0; if (!read(buf + i * 2, &c, 2)) return s + L"…(búfer inválido)"; s += (wchar_t)c; }
    return s;
}
void World::freeRegion(u64 base, const std::wstring& why) {
    auto it = mem.find(base); if (it == mem.end()) return;
    it->second.freed = true; it->second.note = why;
    for (auto& o : objs) if (o.first >= base && o.first < base + it->second.size) { if (!o.second.dead) o.second.deadClock = clock + 0.5; o.second.dead = true; }
}

// ------------------------------------------------------------------ objetos
Obj& World::newObj(const std::wstring& schema, u64 addr, const std::wstring& label) {
    Obj& o = objs[addr]; o = Obj(); o.addr = addr; o.schema = schema; o.label = label; o.changedAt = clock; o.bornClock = clock + 0.5;
    auto s = GetSchema(schema);
    if (s) {
        if (!find(addr, s->size)) { /* el llamante debe asignar memoria antes */ }
        for (auto& f : s->fields) {
            if (f.type == L"_LIST_ENTRY" || f.type == L"_KEVENT" || f.type == L"_KDEVICE_QUEUE") {
                u64 le = addr + f.off + (f.type == L"_LIST_ENTRY" ? 0 : (f.type == L"_KEVENT" ? 8 : 8));
                write(le, &le, 8); write(le + 8, &le, 8);   // lista vacía: Flink = Blink = &cabeza
            }
        }
        if (s->ioType) { u16 t = s->ioType, sz = (u16)s->size; write(addr, &t, 2); write(addr + 2, &sz, 2); }
    }
    return o;
}
Obj* World::objContaining(u64 a, u32* off) {
    auto it = objs.upper_bound(a);
    while (it != objs.begin()) {
        --it; auto s = GetSchema(it->second.schema); u64 sz = s ? s->size : 8;
        if (a >= it->first && a < it->first + sz) { if (off) *off = (u32)(a - it->first); return &it->second; }
        if (a - it->first > 0x1000) break;
    }
    return nullptr;
}
u64 World::faddr(u64 o, const std::wstring& path) {
    Obj* ob = obj(o); if (!ob) return 0; auto s = GetSchema(ob->schema); if (!s) return 0;
    auto f = s->find(path); return f ? o + f->off : 0;
}
u64 World::fget(u64 o, const std::wstring& path) {
    Obj* ob = obj(o); if (!ob) return 0; auto s = GetSchema(ob->schema); if (!s) return 0;
    auto f = s->find(path); if (!f) return 0;
    u64 v = 0; read(o + f->off, &v, std::min<u32>(8, f->size)); return v;
}
void World::fset(u64 o, const std::wstring& path, u64 v) {
    Obj* ob = obj(o); if (!ob) return; auto s = GetSchema(ob->schema); if (!s) return;
    auto f = s->find(path); if (!f) return;
    write(o + f->off, &v, std::min<u32>(8, f->size)); ob->changedAt = clock;
}
void World::writeUStrAt(u64 us, const std::wstring& s, const std::wstring& owner, u32 tag) {
    u64 buf = poolAlloc(s.size() * 2 + 2, tag, owner, true);
    for (size_t i = 0; i < s.size(); i++) { u16 c = (u16)s[i]; write(buf + i * 2, &c, 2); }
    u16 len = (u16)(s.size() * 2), mx = (u16)(s.size() * 2 + 2);
    write(us, &len, 2); write(us + 2, &mx, 2); write(us + 8, &buf, 8);
    if (Region* r = find(buf)) r->note = L"Búfer de cadena «" + s + L"»";
}
u64 World::makeUStr(Obj& o, const std::wstring& path, const std::wstring& s, const std::wstring& owner) {
    u64 us = faddr(o.addr, path); if (!us) return 0; writeUStrAt(us, s, owner); u64 b = 0; read(us + 8, &b, 8); return b;
}
u64 World::newSd(const SecDesc& sd, const std::wstring& owner) {
    u64 sz = 0x14 + 0x1C * 2 + 8 + sd.dacl.size() * 0x18 + sd.sacl.size() * 0x14 + 8;
    u64 a = poolAlloc(sz, 0x63655353 /*SSec*/, owner, true);
    newObj(L"SECURITY_DESCRIPTOR", a, L"SD");
    u8 rev = 1; write(a, &rev, 1); u16 c = sd.control(); write(a + 2, &c, 2);
    u32 ownerOff = 0x14, groupOff = 0x14 + 0x1C, daclOff = sd.daclPresent ? 0x14 + 0x38 : 0, saclOff = sd.saclPresent ? (u32)(0x14 + 0x38 + 8 + sd.dacl.size() * 0x18) : 0;
    write(a + 4, &ownerOff, 4); write(a + 8, &groupOff, 4); write(a + 0xC, &saclOff, 4); write(a + 0x10, &daclOff, 4);
    sds[a] = sd;
    return a;
}
u64 World::newKernelObject(const std::wstring& schema, const std::wstring& typeName, const std::wstring& name, u32 tag, const std::wstring& owner, u64 sd, u64 extra) {
    auto s = GetSchema(schema); u64 bodySize = (s ? s->size : 0x40) + extra;
    u64 nameInfo = name.empty() ? 0 : 0x20;
    u64 base = poolAlloc(nameInfo + 0x30 + bodySize, tag, owner);
    u64 hdr = base + nameInfo, body = hdr + 0x30;
    if (nameInfo) {
        newObj(L"OBJECT_HEADER_NAME_INFO", base, name);
        std::wstring leaf = name.substr(name.find_last_of(L'\\') + 1);
        writeUStrAt(base + 8, leaf, owner);
        u32 rc = 1; write(base + 0x18, &rc, 4);
        auto dirp = name.substr(0, name.find_last_of(L'\\')); auto d = nsDir(dirp.empty() ? L"\\" : dirp);
        if (d) { u64 dirObj = d->obj; write(base, &dirObj, 8); }
    }
    Obj& h = newObj(L"OBJECT_HEADER", hdr, typeName + L" " + name);
    u64 one = 1; write(hdr, &one, 8);
    u8 ti = typeIndex.count(typeName) ? (u8)typeIndex[typeName] : 0; write(hdr + 0x18, &ti, 1);
    u8 im = nameInfo ? 0x2 : 0; if (sd) im |= 0; write(hdr + 0x1A, &im, 1);
    u8 fl = name.empty() ? 0 : 0x2; write(hdr + 0x1B, &fl, 1);
    u64 sdRef = sd ? (sd | 0x7) : 0; write(hdr + 0x28, &sdRef, 8);
    h.ownerDriver = owner;
    Obj& b = newObj(schema, body, name);
    b.header = hdr; b.ownerDriver = owner;
    if (Region* r = find(base)) r->note = L"Objeto " + typeName + (name.empty() ? L"" : L" " + name);
    return body;
}
bool World::editField(u64 o, const std::wstring& path, u64 v, std::wstring* err) {
    Obj* ob = obj(o); if (!ob) { if (err) *err = L"Objeto inexistente"; return false; }
    auto s = GetSchema(ob->schema); auto f = s ? s->find(path) : nullptr;
    if (!f) { if (err) *err = L"Campo desconocido"; return false; }
    u64 before = fget(o, path);
    if (before == v) return true;
    FieldEdit e; e.field = path; e.before = hexw(before); e.after = hexw(v);
    // ¿arregla algo? si la última operación falló implicando a este objeto, se marca como corrección (rojo)
    if (!ops.empty() && ops.back().failed) for (auto& st : ops.back().steps) if (st.kind >= 3 && (st.to == o || st.from == o)) e.isFix = true;
    e.when = L"t=" + std::to_wstring((int)clock);
    ob->edits.push_back(e);
    fset(o, path, v);
    if (ob->schema == L"SECURITY_DESCRIPTOR") {}
    if (onChange) onChange();
    return true;
}

// ------------------------------------------------------------------ namespace
std::shared_ptr<NsNode> World::nsChild(const std::shared_ptr<NsNode>& dir, const std::wstring& name) {
    if (!dir) return nullptr; auto it = dir->kids.find(lowerw(name)); return it == dir->kids.end() ? nullptr : it->second;
}
std::shared_ptr<NsNode> World::nsDir(const std::wstring& path) {
    if (path.empty() || path == L"\\") return root;
    auto parts = splitw(path, L'\\'); auto cur = root;
    for (auto& p : parts) { if (p.empty()) continue; cur = nsChild(cur, p); if (!cur) return nullptr; }
    return cur;
}
std::wstring World::dosDevicesFor(const Proc& p) {
    u64 luid = p.tok.authId;
    return L"\\Sessions\\0\\DosDevices\\" + hexw(luid >> 32, 8, false) + L"-" + hexw(luid & 0xFFFFFFFF, 8, false);
}
std::shared_ptr<NsNode> World::nsLookup(const std::wstring& path, std::wstring* remaining, int depthLimit) {
    std::wstring cur = path;
    for (int guard = 0; guard < depthLimit; guard++) {
        auto parts = splitw(cur, L'\\'); auto node = root; size_t i = 0;
        for (; i < parts.size(); i++) {
            if (parts[i].empty()) continue;
            std::wstring nm = parts[i];
            if (nm == L"??" && node == root) nm = L"GLOBAL??";
            auto k = nsChild(node, nm);
            if (!k) { if (node->type == L"Directory" || node == root) return nullptr; break; }
            node = k;
            if (node->type == L"SymbolicLink") {
                std::wstring rest; for (size_t j = i + 1; j < parts.size(); j++) rest += L"\\" + parts[j];
                cur = node->target + rest; goto again;
            }
            if (node->type != L"Directory") { i++; break; }
        }
        if (remaining) { std::wstring rest; for (; i < parts.size(); i++) rest += L"\\" + parts[i]; *remaining = rest; }
        return node;
    again:;
    }
    return nullptr;
}
std::shared_ptr<NsNode> World::nsInsert(const std::wstring& path, const std::wstring& type, u64 o, u32& status, const std::wstring& createdBy) {
    size_t sl = path.find_last_of(L'\\');
    std::wstring dirp = sl == 0 ? L"\\" : path.substr(0, sl), leaf = path.substr(sl + 1);
    std::shared_ptr<NsNode> dir;
    if (startsw(dirp, L"\\??")) dir = nsDir(L"\\GLOBAL??" + dirp.substr(3));
    else if (ieqw(dirp, L"\\DosDevices")) dir = nsDir(L"\\GLOBAL??");
    else dir = nsDir(dirp);
    if (!dir || dir->type != L"Directory") { status = 0xC000003A; return nullptr; }
    if (leaf.empty()) { status = 0xC0000033; return nullptr; }
    if (nsChild(dir, leaf)) { status = 0xC0000035; return nullptr; }
    auto n = std::make_shared<NsNode>(); n->name = leaf; n->type = type; n->obj = o; n->parent = dir; n->createdBy = createdBy; n->createdAt = clock;
    dir->kids[lowerw(leaf)] = n; status = 0;
    return n;
}
bool World::nsRemove(const std::wstring& path) {
    std::wstring p = path; if (startsw(p, L"\\??\\")) p = L"\\GLOBAL??" + p.substr(3); else if (startsw(p, L"\\DosDevices\\")) p = L"\\GLOBAL??" + p.substr(11);
    size_t sl = p.find_last_of(L'\\'); auto dir = nsDir(sl == 0 ? L"\\" : p.substr(0, sl));
    if (!dir) return false; return dir->kids.erase(lowerw(p.substr(sl + 1))) > 0;
}

// ------------------------------------------------------------------ flujo
Operation& World::beginOp(const std::wstring& title, const std::wstring& doc, int line) {
    ops.push_back(Operation()); Operation& o = ops.back(); o.title = title; o.doc = doc; o.line = line; curOp = &o; return o;
}
FlowStep& World::step(int kind, const std::wstring& layer, const std::wstring& title, const std::wstring& detail, u64 from, u64 to) {
    if (!curOp) beginOp(L"Aviso durante la ejecución", L"", 0);
    FlowStep s; s.kind = kind; s.layer = layer; s.title = title; s.detail = detail; s.from = from; s.to = to;
    clock += 1; s.clock = clock; curOp->steps.push_back(s);
    if (kind >= 3) curOp->failed = true;
    return curOp->steps.back();
}
void World::endOp(u32 status, const std::wstring& result, bool failed) {
    if (!curOp) return; curOp->status = status; curOp->result = result; curOp->failed = curOp->failed || failed; curOp = nullptr;
    if (onChange) onChange();
}
std::wstring World::bugName(u32 c) {
    switch (c) {
    case 0x0A: return L"IRQL_NOT_LESS_OR_EQUAL"; case 0x19: return L"BAD_POOL_HEADER"; case 0x1E: return L"KMODE_EXCEPTION_NOT_HANDLED";
    case 0x3B: return L"SYSTEM_SERVICE_EXCEPTION"; case 0x44: return L"MULTIPLE_IRP_COMPLETE_REQUESTS"; case 0x50: return L"PAGE_FAULT_IN_NONPAGED_AREA";
    case 0x7E: return L"SYSTEM_THREAD_EXCEPTION_NOT_HANDLED"; case 0x7F: return L"UNEXPECTED_KERNEL_MODE_TRAP"; case 0xC2: return L"BAD_POOL_CALLER";
    case 0xC4: return L"DRIVER_VERIFIER_DETECTED_VIOLATION"; case 0xCE: return L"DRIVER_UNLOADED_WITHOUT_CANCELLING_PENDING_OPERATIONS";
    case 0xD1: return L"DRIVER_IRQL_NOT_LESS_OR_EQUAL"; case 0xD5: return L"DRIVER_PAGE_FAULT_IN_FREED_SPECIAL_POOL"; case 0xE2: return L"MANUALLY_INITIATED_CRASH";
    case 0x139: return L"KERNEL_SECURITY_CHECK_FAILURE"; case 0xF7: return L"DRIVER_OVERRAN_STACK_BUFFER"; case 0x133: return L"DPC_WATCHDOG_VIOLATION";
    case 0x1C7: return L"STORE_DATA_STRUCTURE_CORRUPTION"; case 0x4E: return L"PFN_LIST_CORRUPT"; case 0xBE: return L"ATTEMPTED_WRITE_TO_READONLY_MEMORY";
    }
    return L"BUGCHECK_" + hexw(c);
}
void World::bugcheck(u32 code, u64 p1, u64 p2, u64 p3, u64 p4, const std::wstring& expl, const std::wstring& fix, const std::wstring& drvName, const std::wstring& doc, int line) {
    if (bsod.active) return;
    bsod.active = true; bsod.code = code; bsod.p[0] = p1; bsod.p[1] = p2; bsod.p[2] = p3; bsod.p[3] = p4;
    bsod.name = bugName(code); bsod.explanation = expl; bsod.fix = fix; bsod.driver = drvName; bsod.doc = doc; bsod.line = line;
    auto& s = step(4, L"Kernel", L"KeBugCheckEx(" + hexw(code) + L") — " + bsod.name, expl);
    s.doc = doc; s.line = line; s.fixText = fix;
    log.push_back(L"*** STOP: " + hexw(code, 8) + L" (" + addrw(p1) + L", " + addrw(p2) + L", " + addrw(p3) + L", " + addrw(p4) + L") " + bsod.name);
}

// ------------------------------------------------------------------ símbolos
std::wstring World::symbolize(u64 a) const {
    if (a == 0) return L"NULL";
    if (a == ntBase + 0x2C4B70) return L"nt!IopInvalidDeviceRequest";
    for (auto& d : drvs) {
        if (!d->imageBase || a < d->imageBase || a >= d->imageBase + d->imageSize) continue;
        for (auto& f : d->funcAddr) if (f.second == a) return d->name + L"!" + f.first;
        u64 best = 0; std::wstring bn;
        for (auto& f : d->funcAddr) if (f.second <= a && f.second > best) { best = f.second; bn = f.first; }
        if (best) return d->name + L"!" + bn + L"+" + hexw(a - best);
        return d->name + L"+" + hexw(a - d->imageBase);
    }
    if (a >= ntBase && a < ntBase + 0x1047000) return L"nt+" + hexw(a - ntBase);
    return L"";
}
std::wstring World::describeAddr(u64 a) {
    if (a == 0) return L"NULL";
    std::wstring sym = symbolize(a); if (!sym.empty()) return sym;
    u32 off = 0;
    if (Obj* o = objContaining(a, &off)) return (off ? L"+" + hexw(off) + L" dentro de " : L"") + o->schema + (o->label.empty() ? L"" : L" «" + o->label + L"»") + (o->dead ? L" (LIBERADO)" : L"");
    Region* r = nullptr;
    { auto it = mem.upper_bound(a); if (it != mem.begin()) { --it; if (a < it->second.base + it->second.size) r = &it->second; } }
    if (r) {
        std::wstring s = r->kind; if (r->tag) { std::wstring t; for (int i = 0; i < 4; i++) { wchar_t c = (wchar_t)((r->tag >> (i * 8)) & 0xFF); t += iswprint(c) ? c : L'.'; } s += L" '" + t + L"'"; }
        if (!r->owner.empty()) s += L" de " + r->owner;
        if (a != r->base) s += L" (+" + hexw(a - r->base) + L")";
        if (r->freed) s += L" — LIBERADA";
        if (!r->note.empty()) s += L" · " + r->note;
        return s;
    }
    if (a < 0x10000) return L"página nula (no mapeada)";
    if (a < 0x00007FFFFFFF0000ull) return L"dirección de usuario no mapeada";
    return L"dirección de kernel no mapeada";
}
void World::setNote(u64 o, const std::wstring& n) { Obj* ob = obj(o); if (!ob) return; ob->note = n; ob->noteHist.push_back({ clock + 0.5, n }); }
void World::touch(u64 a) { if (Obj* o = obj(a)) o->changedAt = clock; }

// ------------------------------------------------------------------ procesos
std::shared_ptr<Proc> World::proc(u32 pid) { for (auto& p : procs) if (p->pid == pid) return p; return nullptr; }
std::shared_ptr<Proc> World::system() { return proc(4); }

void World::applyTokenPreset(Proc& p, const std::wstring& preset) {
    TokenInfo& t = p.tok; std::wstring keepUser = t.user, keepSid = t.userSid;
    t = TokenInfo(); t.preset = preset;
    if (!luidUser) { luidUser = 0x3E7ull + 0x30000 + rnd() % 0x80000; luidElevated = luidUser + 0x1F + rnd() % 0x40; }
    t.authId = preset == L"admin" ? luidElevated : luidUser;
    t.tokenId = 0x100000 + rnd() % 0x400000; t.modifiedId = t.tokenId + 0x1C;
    std::wstring dom = L"S-1-5-21-3623811015-3361044348-30300820";
    if (preset == L"system") {
        t.user = L"NT AUTHORITY\\SYSTEM"; t.userSid = L"S-1-5-18"; t.integrity = 0x4000; t.session = 0; t.authId = 0x3E7;
        t.groups = { { L"S-1-5-32-544", 0xE }, { L"S-1-1-0", 7 }, { L"S-1-5-11", 7 }, { L"S-1-16-16384", 0x60 } };
        for (int i = 2; i <= 36; i++) t.present.insert(i);
        for (int i : { 3, 4, 5, 7, 9, 10, 11, 13, 14, 15, 16, 19, 20, 21, 23, 29, 30, 33, 34, 35 }) t.enabled.insert(i);
        p.session = 0;
    } else {
        t.user = keepUser.empty() ? L"DESKTOP-7Q2M4KD\\alumno" : keepUser; t.userSid = keepSid.empty() ? dom + L"-1001" : keepSid;
        t.logonSid = L"S-1-5-5-0-" + std::to_wstring(200000 + rnd() % 900000);
        bool admin = preset == L"admin" || preset == L"filtered";
        t.groups = { { dom + L"-513", 7 }, { L"S-1-1-0", 7 }, { L"S-1-5-114", admin ? (preset == L"admin" ? 7u : 0x10u) : 0x10u },
                     { L"S-1-5-32-544", admin ? (preset == L"admin" ? 0xFu : 0x10u) : 0x10u }, { L"S-1-5-32-545", 7 }, { L"S-1-5-4", 7 }, { L"S-1-2-1", 7 },
                     { L"S-1-5-11", 7 }, { L"S-1-5-15", 7 }, { L"S-1-5-113", 7 }, { t.logonSid, 0xC0000007 }, { L"S-1-2-0", 7 }, { L"S-1-5-64-10", 7 } };
        if (!admin) { t.groups.erase(t.groups.begin() + 2); t.groups.erase(t.groups.begin() + 2); }
        if (preset == L"admin") {
            t.integrity = 0x3000; t.elevated = true;
            for (int i : { 5, 8, 9, 10, 11, 12, 13, 14, 15, 17, 18, 19, 20, 22, 23, 25, 28, 29, 30, 33, 34, 35, 36 }) t.present.insert(i);
            for (int i : { 23, 29, 30 }) t.enabled.insert(i);
        } else {
            t.integrity = preset == L"low" ? 0x1000 : 0x2000; t.filteredAdmin = preset == L"filtered";
            for (int i : { 19, 23, 25, 33, 34 }) t.present.insert(i);
            t.enabled.insert(23);
        }
        t.groups.push_back({ L"S-1-16-" + std::to_wstring(t.integrity), 0x60 });
    }
    if (p.token) {
        fset(p.token, L"IntegrityLevelIndex", (u64)t.groups.size() - 1);
        u64 pres = 0, en = 0; for (int i : t.present) pres |= 1ull << i; for (int i : t.enabled) en |= 1ull << i;
        fset(p.token, L"Privileges.Present", pres); fset(p.token, L"Privileges.Enabled", en); fset(p.token, L"Privileges.EnabledByDefault", en);
        fset(p.token, L"UserAndGroupCount", t.groups.size() + 1); fset(p.token, L"SessionId", t.session);
        fset(p.token, L"TokenFlags", t.elevated ? 0x2A00 : (t.filteredAdmin ? 0x2800 : 0x2000));
        fset(p.token, L"MandatoryPolicy", 3);
        if (Obj* o = obj(p.token)) o->label = L"Token de " + p.name + L" (" + IntegrityName(t.integrity) + L")";
    }
}

std::shared_ptr<Proc> World::createProcess(const std::wstring& name, const std::wstring& preset) {
    auto p = std::make_shared<Proc>();
    bool isSys = preset == L"system" && procs.empty();
    p->pid = isSys ? 4 : (nextPid += 4 * (1 + rnd() % 60));
    p->ppid = isSys ? 0 : 7412; p->name = name; p->session = isSys ? 0 : 1;
    p->path = isSys ? L"" : L"C:\\Users\\alumno\\Desktop\\" + name; p->cmdline = isSys ? L"" : L"\"" + p->path + L"\"";
    static const wchar_t* colors[] = { L"#4F8EF7", L"#E2A03F", L"#3FB98F", L"#C0607E", L"#8C6FE0", L"#4DB6C4" };
    p->color = colors[procs.size() % 6];
    std::wstring owner = isSys ? L"System" : name;
    p->eprocess = newKernelObject(L"EPROCESS", L"Process", L"", 0x636F7250 /*Proc*/, owner);
    p->token = newKernelObject(L"TOKEN", L"Token", L"", 0x6B6F6F54 /*Toke*/, owner);
    p->ethread = newKernelObject(L"ETHREAD", L"Thread", L"", 0x65726854 /*Thre*/, owner);
    p->handleTable = poolAlloc(0x80, 0x6274624F /*Obtb*/, owner); newObj(L"HANDLE_TABLE", p->handleTable, L"Tabla de handles de " + name);
    applyTokenPreset(*p, preset);
    obj(p->eprocess)->label = name + L" (PID " + std::to_wstring(p->pid) + L")";
    obj(p->ethread)->label = L"Hilo principal de " + name;
    p->tid = p->pid + 4 + 4 * (rnd() % 8);
    u64 e = p->eprocess;
    fset(e, L"UniqueProcessId", p->pid); fset(e, L"InheritedFromUniqueProcessId", p->ppid);
    fset(e, L"Pcb.Header.Type", 3); fset(e, L"Pcb.DirectoryTableBase", (0x100000000ull + (u64)(rnd() % 0x3FFFF) * 0x1000) & ~0xFFFull);
    fset(e, L"Token", p->token | ((7 + rnd() % 8) & 0xF)); fset(e, L"ObjectTable", p->handleTable);
    fset(e, L"CreateTime", 0x01DB5A3C00000000ull + (u64)rnd() * 1000); fset(e, L"ActiveThreads", 1); fset(e, L"ExitStatus", 0x103);
    fset(e, L"Cookie", rnd() * 977u); fset(e, L"SequenceNumber", 100 + procs.size()); fset(e, L"Pcb.BasePriority", 8);
    fset(e, L"ImagePathHash", rnd() * 31337u); fset(e, L"VadCount", isSys ? 0 : 24 + rnd() % 20);
    fset(e, L"CommitCharge", isSys ? 0x2C : 0x1A0 + rnd() % 0x200); fset(e, L"VirtualSize", isSys ? 0x3D7000 : 0x201E1000ull + (u64)(rnd() % 0x400) * 0x1000);
    fset(e, L"MitigationFlags", isSys ? 0 : 0x20); fset(e, L"SignatureLevel", isSys ? 0x1E : 0); fset(e, L"SectionSignatureLevel", isSys ? 0x1C : 0);
    fset(e, L"Protection", isSys ? 0x72 : 0);
    { std::string n = N(isSys ? L"System" : name); u8 buf[15] = {}; memcpy(buf, n.c_str(), std::min<size_t>(14, n.size())); write(faddr(e, L"ImageFileName"), buf, 15); }
    fset(p->handleTable, L"QuotaProcess", e); fset(p->handleTable, L"UniqueProcessId", p->pid); fset(p->handleTable, L"NextHandleNeedingPool", 0x400);
    fset(p->handleTable, L"TableCode", poolAlloc(0x1000, 0x6274624F, owner) | 0);
    u64 t = p->token; Obj* to = obj(t);
    { u8 src[8] = { 'U','s','e','r','3','2',' ',' ' }; if (isSys) memcpy(src, "*SYSTEM*", 8); write(faddr(t, L"TokenSource.SourceName"), src, 8); }
    fset(t, L"TokenId", p->tok.tokenId); fset(t, L"AuthenticationId", p->tok.authId); fset(t, L"ModifiedId", p->tok.modifiedId); fset(t, L"TokenType", 1);
    fset(t, L"ImpersonationLevel", 0); fset(t, L"UserAndGroups", t + 0x4A0 - 0x1F0); fset(t, L"ExpirationTime", 0x7FFFFFFFFFFFFFFFull);
    fset(t, L"DynamicCharged", 0x1000); fset(t, L"DynamicAvailable", 0xE14); fset(t, L"VariableLength", 0x2A8);
    (void)to;
    applyTokenPreset(*p, preset);
    u64 th = p->ethread;
    fset(th, L"Tcb.Header.Type", 6); fset(th, L"Cid.UniqueProcess", p->pid); fset(th, L"Cid.UniqueThread", p->tid); fset(th, L"Tcb.Process", e);
    fset(th, L"Tcb.State", 2); fset(th, L"Tcb.Priority", isSys ? 13 : 9); fset(th, L"Tcb.BasePriority", 8); fset(th, L"Tcb.PreviousMode", isSys ? 0 : 1);
    fset(th, L"CreateTime", fget(e, L"CreateTime") + 1200);
    // pila de kernel del hilo
    p->kstackBase = 0xFFFFF60D00000000ull + (u64)(rnd() % 0x8000) * 0x10000;
    alloc(0x6000, L"pila de kernel", L"Hilo " + std::to_wstring(p->tid), false, p->pid, 0, p->kstackBase);
    p->kstackTop = p->kstackBase + 0x6000;
    fset(th, L"Tcb.InitialStack", p->kstackTop - 0x1D0); fset(th, L"Tcb.StackBase", p->kstackTop); fset(th, L"Tcb.StackLimit", p->kstackBase); fset(th, L"Tcb.KernelStack", p->kstackTop - 0x7A0);
    if (!isSys) {
        u64 hi = 0x000000A500000000ull + (u64)(procs.size() * 0x40 + rnd() % 0x30) * 0x1000000ull;
        p->stackBase = hi; alloc(0x10000, L"pila de usuario", name, true, p->pid, 0, hi); p->stackTop = hi + 0x10000;
        p->heapNext = 0x0000020D00000000ull + (u64)(procs.size() * 0x100 + rnd() % 0x80) * 0x100000ull;
        p->imageBase = 0x00007FF600000000ull + (u64)(procs.size() * 0x100 + rnd() % 0xFF) * 0x10000ull;
        alloc(0x6000, L"imagen (.rdata/.data)", name, true, p->pid, 0, p->imageBase + 0x2000); p->dataNext = p->imageBase + 0x2000;
        p->peb = 0x000000A400000000ull + (u64)(procs.size() * 0x40 + rnd() % 0x30) * 0x1000000ull + 0x1000;
        alloc(0x1000, L"PEB", name, true, p->pid, 0, p->peb);
        p->teb = p->peb + 0x1000; alloc(0x2000, L"TEB", name, true, p->pid, 0, p->teb);
        fset(e, L"Peb", p->peb); fset(e, L"SectionBaseAddress", p->imageBase); fset(th, L"Tcb.Teb", p->teb);
        fset(th, L"StartAddress", 0x00007FFC1B9A0000ull + 0x2B840); fset(th, L"Win32StartAddress", p->imageBase + 0x14A0);
        p->deviceMap = poolAlloc(0x48, 0x6D447645 /*EvDm*/, name); fset(e, L"DeviceMap", p->deviceMap);
        if (Region* r = find(p->deviceMap)) r->note = L"DEVICE_MAP → " + dosDevicesFor(*p) + L" (y \\GLOBAL?? como respaldo)";
        // directorio DosDevices de la sesión de logon
        auto sd = nsDir(L"\\Sessions\\0\\DosDevices");
        std::wstring leaf = dosDevicesFor(*p).substr(25);
        if (sd && !nsChild(sd, leaf)) { u32 st; nsInsert(L"\\Sessions\\0\\DosDevices\\" + leaf, L"Directory", 0, st, L"Sistema (logon)"); }
    } else {
        fset(th, L"StartAddress", ntBase + 0x6A2E40); sysThread = th;
    }
    procs.push_back(p);
    if (onChange) onChange();
    return p;
}
void World::destroyProcess(Proc& p) {
    if (p.pid == 4) return;
    fset(p.eprocess, L"ExitStatus", 0); fset(p.eprocess, L"ActiveThreads", 0);
    for (auto& r : mem) if (r.second.user && r.second.pid == p.pid) r.second.freed = true;
    procs.erase(std::remove_if(procs.begin(), procs.end(), [&](const std::shared_ptr<Proc>& x) { return x.get() == &p; }), procs.end());
}

std::shared_ptr<Drv> World::drv(const std::wstring& name) { for (auto& d : drvs) if (ieqw(d->name, name)) return d; return nullptr; }
std::shared_ptr<Drv> World::addDriver(const std::wstring& name, const std::wstring& source) {
    auto d = std::make_shared<Drv>(); d->name = name; d->fileName = name + L".sys"; d->source = source;
    drvs.push_back(d); return d;
}
void World::rebuildShared() {
    shared = sharedHeader.empty() ? nullptr : ParseUnit(sharedHeader, false, nullptr, true);
}

// ------------------------------------------------------------------ reinicio
void World::Reset(bool keepSources) {
    std::vector<std::pair<std::wstring, std::wstring>> keepDrv;
    if (keepSources) for (auto& d : drvs) keepDrv.push_back({ d->name, d->source });
    mem.clear(); objs.clear(); sds.clear(); procs.clear(); drvs.clear(); ops.clear(); curOp = nullptr; bsod = BugCheckInfo(); dbgOut.clear(); log.clear();
    lastIrp = lastStack = 0; clock = 0; ticks = 0; seed = 0x5EED; nextPid = 0x1A00; luidUser = luidElevated = 0;
    poolNext = 0xFFFFC30589400000ull + (u64)(rnd() % 0x400) * 0x1000;
    typeIndex.clear();
    static const wchar_t* types[] = { L"Type", L"Directory", L"SymbolicLink", L"Token", L"Job", L"Process", L"Thread", L"Partition", L"UserApcReserve", L"IoCompletionReserve",
        L"ActivityReference", L"PsSiloContextPaged", L"PsSiloContextNonPaged", L"DebugObject", L"Event", L"Mutant", L"Callback", L"Semaphore", L"Timer", L"IRTimer", L"Profile",
        L"KeyedEvent", L"WindowStation", L"Desktop", L"Composition", L"RawInputManager", L"CoreMessaging", L"ActivationObject", L"TpWorkerFactory", L"Adapter", L"Controller",
        L"Device", L"Driver", L"IoCompletion", L"WaitCompletionPacket", L"File", L"TmTm", L"TmTx", L"TmRm", L"TmEn", L"Section", L"Session", L"Key", L"RegistryTransaction",
        L"ALPC Port", L"EnergyTracker", L"PowerRequest", L"WmiGuid", L"EtwRegistration", L"EtwSessionDemuxEntry", L"EtwConsumer", L"CoverageSampler", L"DmaTransaction",
        L"DmaDomain", L"PcwObject", L"FilterConnectionPort", L"FilterCommunicationPort", L"NdisCmState", L"DxgkSharedResource", L"DxgkSharedSyncObject", L"VRegConfigurationContext" };
    root = std::make_shared<NsNode>(); root->type = L"Directory"; root->system = true;
    auto mk = [&](const std::wstring& path, const std::wstring& type, const std::wstring& target = L"") {
        u32 st; auto n = nsInsert(path, type, 0, st, L"Sistema"); if (n) { n->system = true; n->target = target; } return n;
    };
    for (auto d : { L"\\ObjectTypes", L"\\Device", L"\\Driver", L"\\FileSystem", L"\\GLOBAL??", L"\\Sessions", L"\\BaseNamedObjects", L"\\KernelObjects", L"\\Callback",
                    L"\\KnownDlls", L"\\KnownDlls32", L"\\NLS", L"\\RPC Control", L"\\Security", L"\\Windows", L"\\ArcName", L"\\UMDFCommunicationPorts", L"\\Silo", L"\\Container",
                    L"\\Sessions\\0", L"\\Sessions\\0\\DosDevices", L"\\Sessions\\1", L"\\Sessions\\1\\BaseNamedObjects", L"\\Sessions\\BNOLINKS" })
        mk(d, L"Directory");
    for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); i++) { typeIndex[types[i]] = (u16)(i + 2); mk(std::wstring(L"\\ObjectTypes\\") + types[i], L"Type"); }
    mk(L"\\DosDevices", L"SymbolicLink", L"\\??");
    mk(L"\\GLOBAL??\\GLOBALROOT", L"SymbolicLink", L"");
    mk(L"\\GLOBAL??\\Global", L"SymbolicLink", L"\\GLOBAL??");
    mk(L"\\SystemRoot", L"SymbolicLink", L"\\Device\\BootDevice\\Windows");
    // objetos de directorio con dirección (para OBJECT_HEADER_NAME_INFO.Directory)
    for (auto d : { L"\\Device", L"\\Driver", L"\\GLOBAL??" }) {
        u64 a = poolAlloc(0x158, 0x65726944 /*Dire*/, L"Sistema"); newObj(L"OBJECT_DIRECTORY", a, d); nsDir(d)->obj = a;
    }
    { u64 a = poolAlloc(0x158, 0x65726944, L"Sistema"); newObj(L"OBJECT_DIRECTORY", a, L"\\"); root->obj = a; }
    createProcess(L"System", L"system");
    if (keepSources) for (auto& k : keepDrv) addDriver(k.first, k.second);
    if (onChange) onChange();
}
}
