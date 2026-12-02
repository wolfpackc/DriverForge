// DriverForge — intérprete del subconjunto de C
#include "interp.h"
namespace df {

// ======================================================================= utilidades
u64 ExecCtx::rip() const {
    if (drv) {
        u64 base = drv->imageBase + 0x1000;
        if (!frames.empty()) { auto it = drv->funcAddr.find(frames.back().func); if (it != drv->funcAddr.end()) base = it->second; }
        int fl = frames.empty() ? line : frames.back().funcLine;
        return base + (u64)std::max(0, line - fl) * 0x13 + 0x4;
    }
    if (proc) return proc->imageBase + 0x1000 + (u64)line * 0x11;
    return 0;
}
std::wstring LineText(ExecCtx& c, int line) {
    if (!c.unit || line <= 0) return L"";
    if (c.unit->lines.empty()) { c.unit->lines = splitw(c.unit->source, L'\n'); }
    return line <= (int)c.unit->lines.size() ? trimw(c.unit->lines[line - 1]) : L"";
}
static std::wstring owner(ExecCtx& c) { return c.drv ? c.drv->name : (c.proc ? c.proc->name : L"?"); }

void Err(ExecCtx& c, const std::wstring& msg, const std::wstring& fix) { RtError e; e.msg = msg; e.fix = fix; e.line = c.line; throw e; }
void RaiseSeh(ExecCtx& c, u32 st, const std::wstring& msg) { SehRaise r; r.status = st; r.msg = msg; r.line = c.line; throw r; }
void Warn(ExecCtx& c, const std::wstring& msg, const std::wstring& fix) {
    auto& s = c.w.step(2, c.kernel ? L"Driver" : L"Usuario", msg, LineText(c, c.line)); s.doc = c.doc; s.line = c.line; s.fixText = fix;
    if (c.drv) { Diag d; d.line = c.line; d.sev = 1; d.msg = msg; d.fix = fix; bool dup = false; for (auto& x : c.drv->runtimeDiags) if (x.line == d.line && x.msg == d.msg) dup = true; if (!dup) c.drv->runtimeDiags.push_back(d); }
}
void Bug(ExecCtx& c, u32 code, u64 p1, u64 p2, u64 p3, u64 p4, const std::wstring& expl, const std::wstring& fix) {
    c.w.bugcheck(code, p1, p2, p3, p4, expl, fix, c.drv ? c.drv->name : L"", c.doc, c.line);
    throw BugCheckThrow();
}
std::wstring FieldNameAt(World& w, Obj& o, u32 off) {
    auto s = GetSchema(o.schema); if (!s) return hexw(off);
    const SField* best = nullptr;
    for (auto& f : s->fields) if (off >= f.off && off < f.off + std::max<u32>(1, f.size)) { if (!best || f.size < best->size) best = &f; }
    if (!best) return L"+" + hexw(off);
    if ((best->kind == FK::ArrPtr || best->kind == FK::ArrInt) && best->count) {
        u32 el = best->size / best->count; u32 i = (off - best->off) / el;
        std::wstring idx = std::to_wstring(i);
        if (best->path == L"MajorFunction") { auto n = ConstName(L"IRP_MJ_", i); if (!n.empty()) idx = n; }
        return best->path + L"[" + idx + L"]";
    }
    if (best->kind == FK::UStr && off > best->off) return best->path + (off - best->off < 2 ? L".Length" : off - best->off < 8 ? L".MaximumLength" : L".Buffer");
    return best->path;
}
void NoteCode(ExecCtx& c, u64 objAddr) {
    Obj* o = c.w.obj(objAddr); if (!o || c.line <= 0) return;
    for (auto& r : o->code) if (r.line == c.line && r.doc == c.doc) return;
    o->code.push_back({ c.doc, c.line, LineText(c, c.line) });
}

// ======================================================================= memoria comprobada
static bool probedRange(ExecCtx& c, u64 a, u64 n) { for (auto& p : c.probed) if (a >= p.first && a + n <= p.first + p.second) return true; return false; }
static Region* access(ExecCtx& c, u64 a, u64 n, bool wr) {
    World& w = c.w;
    Region* r = w.find(a, n);
    if (!r) {
        if (a < 0x10000) Fault(c, a, wr, 5);
        // ¿justo después de una asignación de pool? → desbordamiento
        auto it = w.mem.upper_bound(a);
        if (it != w.mem.begin()) { --it; Region& p = it->second; if (!p.user && p.kind.find(L"pool") != std::wstring::npos && a >= p.base && a < p.base + p.size + 0x40) Fault(c, a, wr, 2); }
        if (it != w.mem.end() && a < it->second.base + it->second.size && a + n > it->second.base + it->second.size) Fault(c, a, wr, 2);
        Fault(c, a, wr, 0);
    }
    if (r->freed) Fault(c, a, wr, 1);
    if (r->user) {
        if (!c.proc || r->pid != c.proc->pid) Fault(c, a, wr, 0);
        if (c.kernel && c.tryDepth == 0 && !probedRange(c, a, n) && !c.warnedUser.count(r->base)) {
            c.warnedUser.insert(r->base);
            Warn(c, L"El driver accede directamente a memoria de USUARIO (" + addrw(a) + L") sin __try/__except ni ProbeForRead/ProbeForWrite",
                 L"Envuelve el acceso en __try { ProbeForRead(p, len, 1); … } __except (EXCEPTION_EXECUTE_HANDLER) { status = GetExceptionCode(); } o usa METHOD_BUFFERED.");
        }
    } else {
        if (!c.kernel) Fault(c, a, wr, 4);
        if (wr && (r->kind == L".rdata" || r->kind == L".text")) Fault(c, a, wr, 6);
        if (r->paged && c.irql >= 2) Warn(c, L"Acceso a pool PAGINADO con IRQL " + std::to_wstring(c.irql) + L" (DISPATCH_LEVEL o superior)", L"A IRQL ≥ DISPATCH_LEVEL solo se puede tocar memoria no paginada (NonPagedPoolNx / POOL_FLAG_NON_PAGED).");
    }
    return r;
}
void MemRead(ExecCtx& c, u64 a, void* out, u64 n) { if (!n) return; Region* r = access(c, a, n, false); memcpy(out, r->ptr(a), n); }
void MemWrite(ExecCtx& c, u64 a, const void* in, u64 n) {
    if (!n) return;
    Region* r = access(c, a, n, true); memcpy(r->ptr(a), in, n);
    if (c.w.trackBase && a < c.w.trackBase + c.w.trackMask.size() && a + n > c.w.trackBase)
        for (u64 i = 0; i < n; i++) { u64 q = a + i; if (q >= c.w.trackBase && q < c.w.trackBase + c.w.trackMask.size()) c.w.trackMask[q - c.w.trackBase] = 1; }
    if (c.kernel) { u32 off = 0; if (Obj* o = c.w.objContaining(a, &off)) { o->changedAt = c.w.clock; NoteCode(c, o->addr); } }
}
u64 ReadU(ExecCtx& c, u64 a, int size) { u64 v = 0; MemRead(c, a, &v, size); return v; }
void WriteU(ExecCtx& c, u64 a, u64 v, int size) { MemWrite(c, a, &v, size); }
std::wstring ReadWStrChecked(ExecCtx& c, u64 a, u64 maxChars) { std::wstring s; for (u64 i = 0; i < maxChars; i++) { u16 ch = (u16)ReadU(c, a + i * 2, 2); if (!ch) break; s += (wchar_t)ch; } return s; }
std::string ReadAStrChecked(ExecCtx& c, u64 a, u64 maxChars) { std::string s; for (u64 i = 0; i < maxChars; i++) { char ch = (char)ReadU(c, a + i, 1); if (!ch) break; s += ch; } return s; }
std::wstring ReadUStrChecked(ExecCtx& c, u64 us) {
    u16 len = (u16)ReadU(c, us, 2); u64 buf = ReadU(c, us + 8, 8);
    std::wstring s; for (u32 i = 0; i < len / 2u; i++) s += (wchar_t)ReadU(c, buf + i * 2, 2);
    return s;
}
u64 StackAlloc(ExecCtx& c, u64 size) {
    u64 sz = (size + 15) & ~15ull; if (!sz) sz = 16;
    if (c.sp - sz < c.stackLow + 0x80) {
        if (c.kernel) Bug(c, 0x7F, 8, 0, 0, 0, L"Desbordamiento de la pila de KERNEL: la pila de un hilo del kernel es muy pequeña (24 KB en x64). Recursión o variables locales enormes (arrays grandes en la pila) la agotan → doble fallo (trap 8).",
                          L"Evita la recursión profunda y no declares búferes grandes como variables locales: usa ExAllocatePool2.");
        ProcCrash pc; pc.status = 0xC00000FD; pc.msg = L"STATUS_STACK_OVERFLOW: la pila del hilo se agotó (recursión infinita o arrays locales gigantes)"; pc.line = c.line; throw pc;
    }
    c.sp -= sz; return c.sp;
}
u64 UserAlloc(ExecCtx& c, u64 size, const std::wstring& note) {
    Proc* p = c.proc; if (!p) return 0;
    u64 a = (p->heapNext + 15) & ~15ull; a += 0x10;
    c.w.alloc(size ? size : 1, L"heap", p->name, true, p->pid, 0, a);
    if (Region* r = c.w.find(a)) r->note = note;
    p->heapNext = a + ((size + 15) & ~15ull) + 0x10;
    return a;
}

void Fault(ExecCtx& c, u64 a, bool wr, int kind) {
    World& w = c.w;
    std::wstring what = std::wstring(wr ? L"escribir en " : L"leer de ") + addrw(a);
    std::wstring desc = w.describeAddr(a);
    if (!c.kernel) {
        if (c.tryDepth > 0) RaiseSeh(c, 0xC0000005, L"Violación de acceso al " + what);
        ProcCrash pc; pc.status = 0xC0000005; pc.line = c.line;
        pc.msg = L"Violación de acceso (0xC0000005) al " + what + L" — " + desc + (kind == 4 ? L". Un proceso de usuario NO puede tocar direcciones del kernel: esa memoria solo es accesible en modo kernel." : L".");
        throw pc;
    }
    u64 rip = c.rip();
    std::wstring ctx = c.systemThread ? L"hilo del sistema (DriverEntry/DriverUnload)" : L"llamada al sistema de " + (c.proc ? c.proc->name : std::wstring(L"?"));
    switch (kind) {
    case 6: Bug(c, 0xBE, a, 0x8A00000000000121ull, rip, 0x0A, L"El driver intentó " + what + L", que es memoria de SOLO LECTURA (" + desc + L"). Típico: modificar un literal de cadena (L\"...\") que vive en .rdata.",
                L"Copia la cadena a un búfer propio (WCHAR buf[64]; RtlStringCbCopyW…) antes de modificarla.");
    case 2: Bug(c, 0x19, 0x20, a & ~0xFull, (a & ~0xFull) + 0x10, 0x4B0B0000, L"Desbordamiento de búfer en el POOL al " + what + L": se ha escrito más allá del final de una asignación (" + desc + L") y se ha corrompido la cabecera POOL_HEADER del bloque vecino. En un sistema real el pantallazo suele llegar más tarde, al liberar o asignar memoria cercana (BAD_POOL_HEADER), lo que hace este fallo muy difícil de depurar.",
                L"Comprueba los tamaños antes de copiar: if (len > sizeof(buf)) return STATUS_BUFFER_TOO_SMALL; y activa Driver Verifier (special pool) para detectarlo en el acto.");
    case 1: Bug(c, 0xD5, a, wr ? 1 : 0, rip, 0, L"Uso de memoria YA LIBERADA (use-after-free) al " + what + L" — " + desc + L". Con Driver Verifier (special pool) se detecta al instante con este código; sin Verifier se corrompe memoria en silencio.",
                L"Pon el puntero a NULL tras ExFreePoolWithTag y no lo uses después; revisa el orden de liberación en DriverUnload/IRP_MJ_CLOSE.");
    default: break;
    }
    bool userRange = a < 0x0000800000000000ull;
    if (!userRange) Bug(c, 0x50, a, wr ? 2 : 0, rip, 2, L"Fallo de página en una dirección de KERNEL no válida al " + what + L" (" + desc + L"). __try/__except NO protege frente a direcciones de kernel inválidas.",
                         L"Comprueba que el puntero apunta a memoria válida; inicializa los punteros y no uses DeviceExtension/objetos tras liberarlos.");
    // dirección de usuario: excepción SEH capturable
    if (c.tryDepth > 0) RaiseSeh(c, 0xC0000005, L"STATUS_ACCESS_VIOLATION al " + what);
    std::wstring expl = (kind == 5 ? L"Desreferencia de puntero NULL al " : L"Acceso a dirección de usuario no válida al ") + what + L" (" + desc + L") en " + ctx + L", fuera de __try/__except: la excepción no se maneja.";
    std::wstring fix = kind == 5 ? L"Comprueba el puntero antes de usarlo (if (p == NULL) return STATUS_INVALID_PARAMETER;)." : L"Valida punteros de usuario con ProbeForRead/ProbeForWrite dentro de __try/__except, o usa METHOD_BUFFERED.";
    if (c.systemThread) Bug(c, 0x7E, 0xC0000005, rip, 0xFFFFF60D0C2E6A18ull, 0xFFFFF60D0C2E6260ull, expl, fix);
    Bug(c, 0x3B, 0xC0000005, rip, 0xFFFFF60D0C2E5F40ull, 0, expl, fix);
}

// ======================================================================= tipos
static TypeP tInt() { static TypeP t = TInt(4, true); return t; }
static TypeP tU64() { static TypeP t = TInt(8, false); return t; }
static TypeP tVoidP() { static TypeP t = TPtr(TVoid()); return t; }
static bool isPtr(const TypeP& t) { return t && (t->k == Type::Ptr || t->k == Type::Array); }
static bool isAgg(const TypeP& t) { return t && (t->k == Type::Struct || t->k == Type::KObj); }
static std::wstring partialSchema(const TypeP& t, std::wstring* prefix) {
    size_t bar = t->name.find(L'|'); if (bar == std::wstring::npos) { if (prefix) prefix->clear(); return t->name; }
    if (prefix) *prefix = t->name.substr(bar + 1); return t->name.substr(0, bar);
}
TypeP FieldType(const SField* f) {
    if (!f) return tInt();
    switch (f->kind) {
    case FK::Ptr: { if (f->type == L"PVOID" || f->type == L"QUAD") return tVoidP(); auto t = BuiltinType(f->type); return t && t->k == Type::Ptr ? t : tVoidP(); }
    case FK::UStr: return TKObj(L"UNICODE_STRING");
    case FK::Bool: return BuiltinType(L"BOOLEAN");
    case FK::ArrPtr: { auto e = BuiltinType(f->type.substr(0, f->type.find(L'['))); if (!e) e = tVoidP(); return TArray(e, f->count); }
    case FK::ArrInt: return TArray(TInt(f->size / std::max(1, f->count), false), f->count);
    case FK::Str16: return TArray(TChar(), (int)f->size);
    case FK::Time: case FK::Embedded: case FK::Int: {
        if (f->type == L"_LARGE_INTEGER") return BuiltinType(L"LARGE_INTEGER");
        if (f->type == L"_KEVENT") return TKObj(L"KEVENT");
        auto t = BuiltinType(f->type); if (t && t->k == Type::Int) return t;
        if (f->size <= 8 && (f->size == 1 || f->size == 2 || f->size == 4 || f->size == 8)) return TInt(f->size, false);
        return TArray(TInt(1, false), (int)f->size);
    }
    }
    return tInt();
}
static TypeP prefixType(const std::wstring& schema, const std::wstring& pre) {
    if (schema == L"IRP" && pre == L"IoStatus") return TKObj(L"IO_STATUS_BLOCK");
    auto t = std::make_shared<Type>(); t->k = Type::KObj; t->name = schema + L"|" + pre; t->size = 8; return t;
}

Value Convert(const Value& v, const TypeP& t) {
    if (!t) return v;
    Value r = v; r.t = t;
    if (t->k == Type::Int) {
        u64 x = v.v;
        if (t->size == 1 && !t->sign && t->name == L"BOOLEAN") {}
        if (t->size < 8) { u64 m = (1ull << (t->size * 8)) - 1; x &= m; if (t->sign && (x >> (t->size * 8 - 1)) & 1) x |= ~m; }
        r.v = x; r.agg.reset();
    } else if (t->k == Type::Ptr) { r.agg.reset(); }
    return r;
}
bool Truthy(const Value& v) { return v.v != 0; }
static TypeP promote(const TypeP& t) { if (!t || t->k != Type::Int) return t; if (t->size < 4) return tInt(); return t; }
static TypeP common(const TypeP& a0, const TypeP& b0) {
    TypeP a = promote(a0), b = promote(b0);
    if (!a || a->k != Type::Int) return b && b->k == Type::Int ? b : tInt();
    if (!b || b->k != Type::Int) return a;
    if (a->size != b->size) return a->size > b->size ? a : b;
    if (!a->sign) return a; if (!b->sign) return b; return a;
}
static i64 sx(const Value& v) { return (i64)v.v; }

// ======================================================================= literales y funciones
u64 StringLiteral(ExecCtx& c, const Expr* e) {
    auto& lit = c.drv ? c.drv->literals : c.proc->literals;
    auto it = lit.find(e); if (it != lit.end()) return it->second;
    u64 bytes = e->wide ? (e->str.size() + 1) * 2 : e->str.size() + 1;
    u64& cur = c.drv ? c.drv->rdataNext : c.proc->rdataNext;
    u64 a = (cur + 7) & ~7ull;
    Region* r = c.w.find(a, bytes);
    if (!r) { Err(c, L"Sin espacio para literales en .rdata", L""); }
    if (e->wide) for (size_t i = 0; i < e->str.size(); i++) { u16 ch = (u16)e->str[i]; c.w.write(a + i * 2, &ch, 2); }
    else { for (size_t i = 0; i < e->str.size(); i++) { u8 ch = (u8)e->str[i]; c.w.write(a + i, &ch, 1); } }
    cur = a + bytes; lit[e] = a;
    return a;
}
u64 FuncAddr(ExecCtx& c, const std::wstring& name) {
    if (c.drv) { auto it = c.drv->funcAddr.find(name); return it == c.drv->funcAddr.end() ? 0 : it->second; }
    if (c.proc && c.unit) { int i = 0; for (auto& f : c.unit->funcs) { if (f->name == name) return c.proc->imageBase + 0x1000 + i * 0x120; i++; } }
    return 0;
}
const FuncDef* FuncAt(ExecCtx& c, u64 a) {
    if (c.drv) { for (auto& f : c.drv->funcAddr) if (f.second == a) return c.unit->func(f.first).get(); return nullptr; }
    if (c.proc && c.unit) { int i = 0; for (auto& f : c.unit->funcs) { if (c.proc->imageBase + 0x1000 + i * 0x120 == a) return f.get(); i++; } }
    return nullptr;
}

// ======================================================================= variables
static Var* lookupVar(ExecCtx& c, const std::wstring& n) {
    if (!c.frames.empty()) { auto& sc = c.frames.back().scopes; for (auto it = sc.rbegin(); it != sc.rend(); ++it) { auto v = it->vars.find(n); if (v != it->vars.end()) return &v->second; } }
    if (c.globals) { auto v = c.globals->vars.find(n); if (v != c.globals->vars.end()) return &v->second; }
    return nullptr;
}
static void zeroFill(ExecCtx& c, u64 a, u64 n) { std::vector<u8> z(n, 0); MemWrite(c, a, z.data(), n); }
static void initObject(ExecCtx& c, u64 addr, const TypeP& t, const Expr* init) {
    if (!init) return;
    if (init->k == EK::InitList) {
        zeroFill(c, addr, TypeSize(t));
        if (t->k == Type::Array) {
            int es = TypeSize(t->base); int i = 0;
            for (auto& el : init->a) { if (i >= t->count) { Warn(c, L"Demasiados elementos en la lista de inicialización"); break; } initObject(c, addr + (u64)i * es, t->base, el.get()); i++; }
        } else if (t->k == Type::Struct && t->sd) {
            size_t i = 0;
            for (auto& el : init->a) {
                if (el->k == EK::Assign && el->op == L".") { auto f = t->sd->find(el->name); if (!f) Err(c, L"El campo '" + el->name + L"' no existe en " + t->str()); initObject(c, addr + f->off, f->t, el->a[0].get()); continue; }
                if (i >= t->sd->fields.size()) break;
                auto& f = t->sd->fields[i++]; initObject(c, addr + f.off, f.t, el.get());
            }
        } else if (t->k == Type::KObj) {
            auto s = GetSchema(t->name); size_t i = 0;
            for (auto& el : init->a) {
                const SField* f = nullptr;
                if (el->k == EK::Assign && el->op == L".") f = s ? s->find(el->name) : nullptr;
                else if (s && i < s->fields.size()) f = &s->fields[i++];
                if (!f) continue;
                initObject(c, addr + f->off, FieldType(f), el->k == EK::Assign && el->op == L"." ? el->a[0].get() : el.get());
            }
        } else if (!init->a.empty()) initObject(c, addr, t, init->a[0].get());
        return;
    }
    if (t->k == Type::Array && init->k == EK::Str) {
        int es = TypeSize(t->base); size_t n = init->str.size();
        zeroFill(c, addr, TypeSize(t));
        if ((int)n + 1 > t->count && (int)n > t->count) Warn(c, L"La cadena inicial no cabe en el array (" + std::to_wstring(n) + L" caracteres en " + std::to_wstring(t->count) + L")");
        for (size_t i = 0; i < n && (int)i < t->count; i++) WriteU(c, addr + i * es, (u64)init->str[i], es);
        return;
    }
    Value v = Eval(c, init);
    LVal l; l.addr = addr; l.t = t; l.ok = true; Store(c, l, v, init);
}
void DeclareVar(ExecCtx& c, const Decl& d, Scope& sc, bool global) {
    TypeP t = d.t;
    if (t->k == Type::Func) return;
    u64 sz = std::max(1, TypeSize(t));
    u64 a;
    if (global || d.isStatic) {
        if (c.drv) {
            std::wstring key = d.name + L"@" + std::to_wstring(d.line);
            auto it = c.drv->statics.find(key);
            if (it != c.drv->statics.end()) { sc.vars[d.name] = { t, it->second }; return; }
            a = (c.drv->dataNext + 7) & ~7ull; c.drv->dataNext = a + sz; c.drv->statics[key] = a;
            if (!c.w.find(a, sz)) Err(c, L"La sección .data del driver se ha llenado (" + d.name + L")");
            sc.vars[d.name] = { t, a };
            if (d.init) initObject(c, a, t, d.init.get());
            return;
        }
        a = StackAlloc(c, sz);
    } else a = StackAlloc(c, sz);
    sc.vars[d.name] = { t, a };
    if (d.init) initObject(c, a, t, d.init.get());
}
void InitGlobals(ExecCtx& c) {
    if (!c.unit || !c.globals) return;
    for (auto& d : c.unit->globals) { if (d.t->k == Type::Func) continue; DeclareVar(c, d, *c.globals, true); }
}

// ======================================================================= lvalues
static LVal memberL(ExecCtx& c, const Expr* e) {
    TypeP bt; u64 base;
    if (e->arrow) {
        Value p = Eval(c, e->a[0].get());
        if (!p.t || p.t->k != Type::Ptr) Err(c, L"'->' necesita un puntero a estructura y '" + ExprText(e->a[0].get()) + L"' es " + (p.t ? p.t->str() : L"?"), L"Usa '.' si es una estructura (no un puntero).");
        bt = p.t->base; base = p.v;
        if (base < 0x10000) Fault(c, base, false, 5);
    } else {
        LVal l = EvalL(c, e->a[0].get());
        bt = l.t; base = l.addr;
        if (bt && bt->k == Type::Ptr) Err(c, L"'" + ExprText(e->a[0].get()) + L"' es un puntero: usa '->' en lugar de '.'", ExprText(e->a[0].get()) + L"->" + e->name);
    }
    if (!bt) Err(c, L"Tipo desconocido en el acceso a '" + e->name + L"'");
    if (bt->k == Type::Struct) {
        if (!bt->sd || !bt->sd->complete) Err(c, L"Estructura incompleta: " + bt->str());
        auto f = bt->sd->find(e->name);
        if (!f) Err(c, L"La estructura " + bt->str() + L" no tiene el campo '" + e->name + L"'");
        return { base + f->off, f->t, true };
    }
    if (bt->k == Type::KObj) {
        std::wstring pre; std::wstring sch = partialSchema(bt, &pre);
        auto s = GetSchema(sch);
        if (!s) Err(c, L"Estructura sin esquema: " + sch);
        std::wstring path = pre.empty() ? e->name : pre + L"." + e->name;
        if (auto f = s->find(path)) return { base + f->off, FieldType(f), true };
        {
            u32 mn = 0xFFFFFFFF;
            for (auto& f : s->fields) if (f.path.compare(0, path.size() + 1, path + L".") == 0) mn = std::min(mn, f.off);
            if (mn != 0xFFFFFFFF) { TypeP pt = prefixType(sch, path); return { pt->name.find(L'|') == std::wstring::npos ? base + mn : base, pt, true }; }
        }
        // sugerencia
        std::wstring sug; for (auto& f : s->fields) { std::wstring leaf = f.path.substr(f.path.find_last_of(L'.') == std::wstring::npos ? 0 : f.path.find_last_of(L'.') + 1); if (ieqw(leaf, e->name)) sug = f.path; }
        Err(c, L"El campo '" + path + L"' no existe en " + sch, sug.empty() ? L"Consulta los campos de " + sch + L" en el panel de objetos." : L"¿Quisiste decir '" + sug + L"'?");
    }
    Err(c, L"'" + ExprText(e->a[0].get()) + L"' no es una estructura (es " + bt->str() + L")");
}
LVal EvalL(ExecCtx& c, const Expr* e) {
    c.line = e->line ? e->line : c.line;
    switch (e->k) {
    case EK::Ident: {
        if (Var* v = lookupVar(c, e->name)) return { v->addr, v->t, true };
        Err(c, L"'" + e->name + L"' no está declarado", L"Declara la variable antes de usarla (p. ej. ULONG " + e->name + L" = 0;).");
    }
    case EK::Deref: {
        Value p = Eval(c, e->a[0].get());
        if (!isPtr(p.t)) Err(c, L"No se puede desreferenciar '" + ExprText(e->a[0].get()) + L"': no es un puntero");
        if (p.t->base && p.t->base->k == Type::Void) Err(c, L"Desreferencia de void*: haz un cast al tipo correcto primero", L"*(PULONG)" + ExprText(e->a[0].get()));
        return { p.v, p.t->base, true };
    }
    case EK::Index: {
        Value b = Eval(c, e->a[0].get()); Value i = Eval(c, e->a[1].get());
        if (!isPtr(b.t) && isPtr(i.t)) std::swap(b, i);
        if (!isPtr(b.t)) Err(c, L"'" + ExprText(e->a[0].get()) + L"' no es un array ni un puntero");
        TypeP et = b.t->base; if (!et || et->k == Type::Void) Err(c, L"Indexar un void* no es válido; haz un cast (PUCHAR) primero");
        return { b.v + (u64)(sx(i) * TypeSize(et)), et, true };
    }
    case EK::Member: return memberL(c, e);
    case EK::Cast: { LVal l = EvalL(c, e->a[0].get()); l.t = e->type; return l; }
    case EK::Str: { u64 a = StringLiteral(c, e); return { a, TArray(e->wide ? TWChar() : TChar(), (int)e->str.size() + 1), true }; }
    case EK::Comma: { Eval(c, e->a[0].get()); return EvalL(c, e->a[1].get()); }
    default: break;
    }
    Err(c, L"La expresión '" + ExprText(e) + L"' no es asignable (no es un lvalue)");
}
Value Load(ExecCtx& c, const LVal& l) {
    TypeP t = l.t;
    if (!t) return Value::I(0);
    switch (t->k) {
    case Type::Array: { Value v; v.t = TPtr(t->base); v.v = l.addr; return v; }
    case Type::Struct: case Type::KObj: { Value v; v.t = t; v.v = l.addr; access(c, l.addr, std::max(1, std::min(TypeSize(t), 8)), false); return v; }
    case Type::Func: { Value v; v.t = TPtr(t); v.v = l.addr; return v; }
    case Type::Void: Err(c, L"Lectura de un valor void");
    default: {
        int sz = t->k == Type::Ptr ? 8 : t->size;
        Value v; v.t = t; v.v = ReadU(c, l.addr, sz); return Convert(v, t);
    }
    }
}
static void noteKernelWrite(ExecCtx& c, u64 a, const Value& v) {
    if (!c.kernel) return;
    u32 off = 0; Obj* o = c.w.objContaining(a, &off); if (!o) return;
    std::wstring fn = FieldNameAt(c.w, *o, off);
    std::wstring val = v.t && v.t->k == Type::Ptr ? (c.w.symbolize(v.v).empty() ? addrw(v.v) : c.w.symbolize(v.v)) : hexw(v.v);
    auto& s = c.w.step(1, L"Driver", o->schema + L"." + fn + L" = " + val, LineText(c, c.line), 0, o->addr);
    s.doc = c.doc; s.line = c.line;
}
void Store(ExecCtx& c, const LVal& l, const Value& v, const Expr* src) {
    TypeP t = l.t;
    if (!t) return;
    if (t->k == Type::Array) Err(c, L"No se puede asignar a un array completo; copia con RtlCopyMemory/memcpy");
    if (isAgg(t)) {
        int sz = TypeSize(t);
        if (v.agg) {
            zeroFill(c, l.addr, sz);
            size_t i = 0;
            for (auto& kv : *v.agg) {
                LVal f; f.ok = true;
                if (t->k == Type::Struct && t->sd) {
                    const Field* fd = kv.first.empty() ? (i < t->sd->fields.size() ? &t->sd->fields[i] : nullptr) : t->sd->find(kv.first); i++;
                    if (!fd) continue; f.addr = l.addr + fd->off; f.t = fd->t;
                } else {
                    auto s = GetSchema(partialSchema(t, nullptr)); const SField* sf = s ? (kv.first.empty() ? (i < s->fields.size() ? &s->fields[i] : nullptr) : s->find(kv.first)) : nullptr; i++;
                    if (!sf) continue; f.addr = l.addr + sf->off; f.t = FieldType(sf);
                }
                Store(c, f, kv.second);
            }
            return;
        }
        if (v.t && (v.t->k == Type::Int || v.t->k == Type::Ptr) && !isAgg(v.t)) Err(c, L"No se puede asignar un " + v.t->str() + L" a una estructura " + t->str());
        std::vector<u8> buf(sz); MemRead(c, v.v, buf.data(), sz); MemWrite(c, l.addr, buf.data(), sz);
        return;
    }
    Value cv = Convert(v, t);
    if (t->k == Type::Ptr && v.t && v.t->k == Type::Int && v.v != 0 && src && src->k == EK::Num)
        Warn(c, L"Se asigna un entero (" + hexw(v.v) + L") a un puntero", L"Usa un cast explícito si es intencionado.");
    int sz = t->k == Type::Ptr ? 8 : t->size;
    WriteU(c, l.addr, cv.v, sz);
    noteKernelWrite(c, l.addr, cv);
}

// ======================================================================= expresiones
static Value binop(ExecCtx& c, const std::wstring& op, Value a, Value b, const Expr* e) {
    bool pa = isPtr(a.t), pb = isPtr(b.t);
    if (pa || pb) {
        if (op == L"+" || op == L"-") {
            if (pa && pb && op == L"-") { int es = std::max(1, TypeSize(a.t->base)); if (a.t->base && a.t->base->k == Type::Void) es = 1; Value r = Value::I((u64)(((i64)a.v - (i64)b.v) / es), TInt(8, true)); return r; }
            if (pb && op == L"+") std::swap(a, b);
            if (!isPtr(a.t)) Err(c, L"Operación de punteros no válida");
            int es = a.t->base && a.t->base->k != Type::Void ? std::max(1, TypeSize(a.t->base)) : 1;
            Value r = a; r.t = a.t->k == Type::Array ? TPtr(a.t->base) : a.t;
            r.v = op == L"+" ? a.v + (u64)(sx(b) * es) : a.v - (u64)(sx(b) * es); return r;
        }
        auto cmp = [&](bool x) { return Value::I(x ? 1 : 0, tInt()); };
        if (op == L"==") return cmp(a.v == b.v); if (op == L"!=") return cmp(a.v != b.v);
        if (op == L"<") return cmp(a.v < b.v); if (op == L">") return cmp(a.v > b.v); if (op == L"<=") return cmp(a.v <= b.v); if (op == L">=") return cmp(a.v >= b.v);
        if (op == L"&&") return cmp(a.v && b.v); if (op == L"||") return cmp(a.v || b.v);
        if (op == L"&" || op == L"|" || op == L"^") { u64 r = op == L"&" ? a.v & b.v : op == L"|" ? a.v | b.v : a.v ^ b.v; return Value::I(r, tU64()); }
        Err(c, L"Operador '" + op + L"' no válido con punteros");
    }
    if (isAgg(a.t) || isAgg(b.t)) Err(c, L"Operador '" + op + L"' aplicado a una estructura completa", L"Accede a un campo concreto (p. ej. .QuadPart o .Length).");
    TypeP t = common(a.t, b.t);
    a = Convert(a, t); b = Convert(b, t);
    bool sg = t->sign; u64 x = a.v, y = b.v; i64 sx_ = (i64)x, sy = (i64)y;
    auto cmp = [&](bool r) { return Value::I(r ? 1 : 0, tInt()); };
    if (op == L"+") return Convert(Value::I(x + y), t); if (op == L"-") return Convert(Value::I(x - y), t); if (op == L"*") return Convert(Value::I(x * y), t);
    if (op == L"/" || op == L"%") {
        if (y == 0) {
            if (c.kernel || c.tryDepth > 0) {
                if (c.tryDepth > 0) RaiseSeh(c, 0xC0000094, L"División entera por cero");
                Bug(c, c.systemThread ? 0x7E : 0x3B, 0xC0000094, c.rip(), 0xFFFFF60D0C2E5F40ull, 0, L"División entera por cero (STATUS_INTEGER_DIVIDE_BY_ZERO) en «" + ExprText(e) + L"» fuera de __try/__except.", L"Comprueba que el divisor no es 0 antes de dividir (por ejemplo, longitudes recibidas del usuario).");
            }
            ProcCrash pc; pc.status = 0xC0000094; pc.msg = L"División entera por cero en «" + ExprText(e) + L"»"; pc.line = c.line; throw pc;
        }
        u64 r = op == L"/" ? (sg ? (u64)(sx_ / sy) : x / y) : (sg ? (u64)(sx_ % sy) : x % y); return Convert(Value::I(r), t);
    }
    if (op == L"<<") return Convert(Value::I(y >= 64 ? 0 : x << y), t);
    if (op == L">>") return Convert(Value::I(sg ? (u64)(sx_ >> std::min<u64>(y, 63)) : (y >= 64 ? 0 : x >> y)), t);
    if (op == L"&") return Convert(Value::I(x & y), t); if (op == L"|") return Convert(Value::I(x | y), t); if (op == L"^") return Convert(Value::I(x ^ y), t);
    if (op == L"==") return cmp(x == y); if (op == L"!=") return cmp(x != y);
    if (op == L"<") return cmp(sg ? sx_ < sy : x < y); if (op == L">") return cmp(sg ? sx_ > sy : x > y);
    if (op == L"<=") return cmp(sg ? sx_ <= sy : x <= y); if (op == L">=") return cmp(sg ? sx_ >= sy : x >= y);
    Err(c, L"Operador desconocido '" + op + L"'");
}
static Value incdec(ExecCtx& c, const Expr* e, bool inc, bool post) {
    LVal l = EvalL(c, e->a[0].get()); Value old = Load(c, l);
    Value one = Value::I(1, tInt());
    Value nv = binop(c, inc ? L"+" : L"-", old, one, e);
    Store(c, l, nv);
    return post ? old : Convert(nv, l.t);
}
static Value callExpr(ExecCtx& c, const Expr* e);

Value Eval(ExecCtx& c, const Expr* e) {
    if (!e) return Value::I(0);
    c.line = e->line ? e->line : c.line;
    if (++c.steps > 400000) {
        if (c.kernel && c.irql >= 2) Bug(c, 0x133, 1, 0x1E00, 0xFFFFF8061EEFB320ull, 0, L"El driver lleva demasiado tiempo ejecutando a IRQL ≥ DISPATCH_LEVEL (bucle infinito con un spinlock tomado o en una DPC): el watchdog de DPC dispara el pantallazo.", L"Revisa la condición de salida del bucle y no mantengas spinlocks durante operaciones largas.");
        HangThrow h; h.msg = L"Bucle infinito o demasiado largo (más de 400.000 pasos) en la línea " + std::to_wstring(c.line) + L": el hilo queda ocupado al 100% y la llamada nunca vuelve."; throw h;
    }
    switch (e->k) {
    case EK::Num: { TypeP t = e->isLong64 ? TInt(8, !e->isUnsigned) : (e->num > 0x7FFFFFFF ? (e->num > 0xFFFFFFFFull ? TInt(8, !e->isUnsigned) : TInt(4, false)) : TInt(4, !e->isUnsigned)); return Convert(Value::I(e->num), t); }
    case EK::Str: { Value v; v.t = TPtr(e->wide ? TWChar() : TChar()); v.v = StringLiteral(c, e); return v; }
    case EK::Ident: {
        if (Var* v = lookupVar(c, e->name)) return Load(c, { v->addr, v->t, true });
        if (c.unit) { auto it = c.unit->enums.find(e->name); if (it != c.unit->enums.end()) return Value::I((u64)it->second, tInt()); }
        if (c.unit && c.unit->func(e->name)) { Value v; v.t = TPtr(BuiltinType(L"DRIVER_DISPATCH")); v.v = FuncAddr(c, e->name); return v; }
        i64 k; if (BuiltinConstant(e->name, k)) {
            TypeP t = (k < 0 || k > 0x7FFFFFFF) ? ((u64)k > 0xFFFFFFFFull && k > 0 ? TInt(8, false) : TInt(4, k < 0 ? true : false)) : tInt();
            if (e->name == L"INVALID_HANDLE_VALUE") t = tVoidP();
            if (e->name == L"NULL") t = tVoidP();
            return Convert(Value::I((u64)k), t);
        }
        if (e->name == L"TRUE") return Value::I(1, tInt()); if (e->name == L"FALSE") return Value::I(0, tInt());
        if (ApiKind(e->name)) { Value v; v.t = tVoidP(); v.v = 0x00007FFC1B000000ull + (std::hash<std::wstring>()(e->name) & 0xFFFFF0); return v; }
        Err(c, L"'" + e->name + L"' no está declarado", L"Comprueba la ortografía; si es una constante de tu driver, defínela con #define o en la cabecera compartida.");
    }
    case EK::Unary: {
        Value a = Eval(c, e->a[0].get());
        if (e->op == L"!") return Value::I(a.v == 0 ? 1 : 0, tInt());
        if (isAgg(a.t)) Err(c, L"Operador unario sobre una estructura");
        TypeP t = promote(a.t ? a.t : tInt()); a = Convert(a, t);
        if (e->op == L"-") return Convert(Value::I(0 - a.v), t);
        if (e->op == L"~") return Convert(Value::I(~a.v), t);
        return a;
    }
    case EK::Binary: {
        if (e->op == L"&&") { Value a = Eval(c, e->a[0].get()); if (!Truthy(a)) return Value::I(0, tInt()); return Value::I(Truthy(Eval(c, e->a[1].get())) ? 1 : 0, tInt()); }
        if (e->op == L"||") { Value a = Eval(c, e->a[0].get()); if (Truthy(a)) return Value::I(1, tInt()); return Value::I(Truthy(Eval(c, e->a[1].get())) ? 1 : 0, tInt()); }
        Value a = Eval(c, e->a[0].get()); Value b = Eval(c, e->a[1].get());
        return binop(c, e->op, a, b, e);
    }
    case EK::Assign: {
        if (e->op == L".") Err(c, L"Inicializador designado fuera de una lista {…}");
        LVal l = EvalL(c, e->a[0].get());
        if (l.t && l.t->isConst) Warn(c, L"Asignación a un objeto const");
        Value r;
        if (e->a[1]->k == EK::InitList) { initObject(c, l.addr, l.t, e->a[1].get()); return Load(c, l); }
        if (e->op == L"=") r = Eval(c, e->a[1].get());
        else { Value old = Load(c, l); Value rhs = Eval(c, e->a[1].get()); r = binop(c, e->op.substr(0, e->op.size() - 1), old, rhs, e); }
        Store(c, l, r, e->a[1].get());
        return isAgg(l.t) ? Load(c, l) : Convert(r, l.t);
    }
    case EK::Cond: return Truthy(Eval(c, e->a[0].get())) ? Eval(c, e->a[1].get()) : Eval(c, e->a[2].get());
    case EK::Comma: Eval(c, e->a[0].get()); return Eval(c, e->a[1].get());
    case EK::Call: return callExpr(c, e);
    case EK::Member: case EK::Index: case EK::Deref: return Load(c, EvalL(c, e));
    case EK::AddrOf: {
        const Expr* x = e->a[0].get();
        if (x->k == EK::Ident && !lookupVar(c, x->name) && c.unit && c.unit->func(x->name)) { Value v; v.t = TPtr(BuiltinType(L"DRIVER_DISPATCH")); v.v = FuncAddr(c, x->name); return v; }
        LVal l = EvalL(c, x);
        Value v; v.v = l.addr;
        if (l.t && l.t->k == Type::KObj && l.t->name.find(L'|') != std::wstring::npos) {
            std::wstring pre; auto s = GetSchema(partialSchema(l.t, &pre)); u32 mn = 0xFFFFFFFF;
            if (s) for (auto& f : s->fields) if (f.path.compare(0, pre.size() + 1, pre + L".") == 0) mn = std::min(mn, f.off);
            v.v = l.addr + (mn == 0xFFFFFFFF ? 0 : mn); v.t = tVoidP(); return v;
        }
        v.t = TPtr(l.t); return v;
    }
    case EK::Cast: {
        if (!e->a.empty() && e->a[0]->k == EK::InitList) { u64 a = StackAlloc(c, TypeSize(e->type)); initObject(c, a, e->type, e->a[0].get()); Value v; v.t = e->type; v.v = a; return v; }
        Value v = Eval(c, e->a[0].get());
        if (e->type->k == Type::Void) return Value::I(0, TVoid());
        if (isAgg(e->type)) { if (isAgg(v.t)) { v.t = e->type; return v; } Err(c, L"Cast de un escalar a estructura no válido"); }
        if (isAgg(v.t)) Err(c, L"Cast de una estructura completa a " + e->type->str() + L" no válido", L"¿Querías tomar su dirección? (&variable)");
        return Convert(v, e->type);
    }
    case EK::SizeofT: return Value::I((u64)TypeSize(e->type), TInt(8, false));
    case EK::SizeofE: {
        const Expr* x = e->a[0].get(); TypeP t;
        if (x->k == EK::Str) return Value::I((u64)((x->str.size() + 1) * (x->wide ? 2 : 1)), TInt(8, false));
        if (x->k == EK::Ident) { if (Var* v = lookupVar(c, x->name)) t = v->t; }
        if (!t) { long save = c.steps; LVal l; try { l = EvalL(c, x); t = l.t; } catch (RtError&) { Value v = Eval(c, x); t = v.t; } c.steps = save; }
        return Value::I((u64)TypeSize(t), TInt(8, false));
    }
    case EK::PreInc: return incdec(c, e, true, false);
    case EK::PreDec: return incdec(c, e, false, false);
    case EK::PostInc: return incdec(c, e, true, true);
    case EK::PostDec: return incdec(c, e, false, true);
    case EK::InitList: {
        Value v; v.t = tInt(); v.agg = std::make_shared<Agg>();
        for (auto& el : e->a) {
            if (el->k == EK::Assign && el->op == L".") v.agg->push_back({ el->name, Eval(c, el->a[0].get()) });
            else v.agg->push_back({ L"", Eval(c, el.get()) });
        }
        return v;
    }
    }
    Err(c, L"Expresión no soportada");
}

static Value callExpr(ExecCtx& c, const Expr* e) {
    const Expr* fe = e->a[0].get();
    std::wstring name = fe->k == EK::Ident ? fe->name : L"";
    std::vector<Value> args;
    // función definida por el usuario (directa)
    if (!name.empty() && !lookupVar(c, name) && c.unit) {
        if (auto f = c.unit->func(name)) {
            for (size_t i = 1; i < e->a.size(); i++) args.push_back(Eval(c, e->a[i].get()));
            return CallFunc(c, *f, args);
        }
    }
    // puntero a función
    if (name.empty() || lookupVar(c, name)) {
        Value fp = Eval(c, fe);
        for (size_t i = 1; i < e->a.size(); i++) args.push_back(Eval(c, e->a[i].get()));
        if (const FuncDef* f = FuncAt(c, fp.v)) return CallFunc(c, *f, args);
        if (fp.v == 0) Fault(c, 0, false, 5);
        if (c.kernel) Bug(c, 0x50, fp.v, 0x10, fp.v, 2, L"Llamada a través de un puntero a función inválido (" + c.w.describeAddr(fp.v) + L").", L"Inicializa el puntero a función con una rutina válida del driver.");
        ProcCrash pc; pc.status = 0xC0000005; pc.msg = L"Llamada a un puntero a función inválido " + addrw(fp.v); pc.line = c.line; throw pc;
    }
    for (size_t i = 1; i < e->a.size(); i++) {
        // argumentos de tipo cadena se pasan como puntero
        args.push_back(Eval(c, e->a[i].get()));
    }
    Value out = Value::I(0, tInt());
    if (CallBuiltin(c, name, e, args, out)) return out;
    int k = ApiKind(name);
    if (k == 1 && !c.kernel) Err(c, name + L" es una función del KERNEL: un programa de usuario no puede llamarla", L"Comunícate con el driver mediante CreateFile + DeviceIoControl/ReadFile/WriteFile.");
    if (k == 2 && c.kernel) Err(c, name + L" es una API de modo USUARIO (Win32): no existe en el kernel", L"En el kernel usa las rutinas Zw*/Io*/Rtl*/Ex* equivalentes.");
    if (k) {
        auto& s = c.w.step(2, c.kernel ? L"Driver" : L"Usuario", name + L"(): no simulado", L"La llamada compila de verdad, pero la simulación no la modela: se supone que devuelve 0 (STATUS_SUCCESS/FALSE).");
        s.doc = c.doc; s.line = c.line;
        return Value::I(0, tInt());
    }
    Err(c, L"La función '" + name + L"' no está declarada", L"Comprueba el nombre o defínela antes de usarla.");
}

Value CallFunc(ExecCtx& c, const FuncDef& f, std::vector<Value> args) {
    if (++c.depth > 160) {
        if (c.kernel) Bug(c, 0x7F, 8, 0, 0, 0, L"Recursión sin fin en " + f.name + L": la pila del kernel (24 KB) se agota → doble fallo.", L"Añade un caso base a la recursión o conviértela en un bucle.");
        ProcCrash pc; pc.status = 0xC00000FD; pc.msg = L"Desbordamiento de pila por recursión en " + f.name; pc.line = c.line; throw pc;
    }
    if (args.size() != f.params.size() && !(f.params.size() == 1 && f.params[0].second && f.params[0].second->k == Type::Void))
        Err(c, f.name + L" espera " + std::to_wstring(f.params.size()) + L" argumentos y recibe " + std::to_wstring(args.size()));
    int savedLine = c.line; u64 savedSp = c.sp; auto savedProbe = c.probed.size();
    Frame fr; fr.func = f.name; fr.spSave = c.sp; fr.funcLine = f.line; fr.scopes.emplace_back();
    c.frames.push_back(fr);
    StackAlloc(c, 0x28 + 0x10 * (1 + (u64)f.params.size()));   // dirección de retorno, home space, registros salvados
    for (size_t i = 0; i < f.params.size() && i < args.size(); i++) {
        TypeP pt = f.params[i].second; if (!pt || pt->k == Type::Void) continue;
        u64 a = StackAlloc(c, std::max(8, TypeSize(pt)));
        c.frames.back().scopes.back().vars[f.params[i].first] = { pt, a };
        LVal l; l.addr = a; l.t = pt; l.ok = true;
        if (isAgg(pt)) Store(c, l, args[i]); else { Value cv = Convert(args[i], pt); WriteU(c, a, cv.v, pt->k == Type::Ptr ? 8 : pt->size); }
    }
    Value ret = Value::I(0, f.ret);
    struct Restore { ExecCtx& c; u64 sp; int line; size_t pr; ~Restore() { c.frames.pop_back(); c.sp = sp; c.line = line; c.depth--; c.probed.resize(std::min(c.probed.size(), pr)); } } rs{ c, savedSp, savedLine, savedProbe };
    try { if (f.body) Exec(c, f.body.get()); }
    catch (ReturnEx& r) { ret = f.ret && f.ret->k != Type::Void ? (isAgg(f.ret) ? r.v : Convert(r.v, f.ret)) : Value::I(0, TVoid()); }
    catch (BreakEx&) { Err(c, L"'break' fuera de un bucle o switch"); }
    catch (ContinueEx&) { Err(c, L"'continue' fuera de un bucle"); }
    return ret;
}

// ======================================================================= sentencias
static void execBlock(ExecCtx& c, const Stmt* s) {
    if (c.frames.empty()) { for (auto& x : s->body) Exec(c, x.get()); return; }
    c.frames.back().scopes.emplace_back();
    struct Pop { ExecCtx& c; size_t n; ~Pop() { if (!c.frames.empty() && c.frames.back().scopes.size() > n) c.frames.back().scopes.resize(n); } } pop{ c, c.frames.back().scopes.size() - 1 };
    for (auto& x : s->body) Exec(c, x.get());
}
void Exec(ExecCtx& c, const Stmt* s) {
    if (!s) return;
    if (c.w.bsod.active) throw BugCheckThrow();
    c.line = s->line;
    switch (s->k) {
    case SK::Empty: case SK::Case: case SK::Default: return;
    case SK::Expr: Eval(c, s->e.get()); return;
    case SK::Decl: {
        Scope& sc = c.frames.empty() ? *c.globals : c.frames.back().scopes.back();
        for (auto& d : s->decls) { c.line = d.line; DeclareVar(c, d, sc, c.frames.empty() && !c.kernel ? false : false); }
        return;
    }
    case SK::Block: execBlock(c, s); return;
    case SK::If: if (Truthy(Eval(c, s->e.get()))) Exec(c, s->s1.get()); else if (s->s2) Exec(c, s->s2.get()); return;
    case SK::While:
        while (Truthy(Eval(c, s->e.get()))) { try { Exec(c, s->s1.get()); } catch (BreakEx&) { break; } catch (ContinueEx&) {} c.line = s->line; }
        return;
    case SK::DoWhile:
        do { try { Exec(c, s->s1.get()); } catch (BreakEx&) { break; } catch (ContinueEx&) {} } while (Truthy(Eval(c, s->e.get())));
        return;
    case SK::For: {
        if (!c.frames.empty()) c.frames.back().scopes.emplace_back();
        size_t n = c.frames.empty() ? 0 : c.frames.back().scopes.size() - 1;
        struct Pop { ExecCtx& c; size_t n; ~Pop() { if (!c.frames.empty() && c.frames.back().scopes.size() > n) c.frames.back().scopes.resize(n); } } pop{ c, n };
        if (s->s2) Exec(c, s->s2.get()); else if (s->e) Eval(c, s->e.get());
        for (;;) {
            if (s->e2 && !Truthy(Eval(c, s->e2.get()))) break;
            try { Exec(c, s->s1.get()); } catch (BreakEx&) { break; } catch (ContinueEx&) {}
            if (s->e3) Eval(c, s->e3.get());
        }
        return;
    }
    case SK::Switch: {
        Value v = Eval(c, s->e.get());
        const Stmt* body = s->s1.get();
        if (!body || body->k != SK::Block) { Exec(c, body); return; }
        int start = -1, def = -1;
        for (size_t i = 0; i < body->body.size(); i++) {
            auto& st = body->body[i];
            if (st->k == SK::Case) { Value cv = Eval(c, st->caseExpr.get()); if (Convert(cv, promote(v.t ? v.t : tInt())).v == Convert(v, promote(v.t ? v.t : tInt())).v) { start = (int)i; break; } }
            else if (st->k == SK::Default) def = (int)i;
        }
        if (start < 0) start = def;
        if (start < 0) return;
        if (!c.frames.empty()) c.frames.back().scopes.emplace_back();
        size_t n = c.frames.empty() ? 0 : c.frames.back().scopes.size() - 1;
        struct Pop { ExecCtx& c; size_t n; ~Pop() { if (!c.frames.empty() && c.frames.back().scopes.size() > n) c.frames.back().scopes.resize(n); } } pop{ c, n };
        try { for (size_t i = start; i < body->body.size(); i++) Exec(c, body->body[i].get()); } catch (BreakEx&) {}
        return;
    }
    case SK::Break: throw BreakEx();
    case SK::Continue: throw ContinueEx();
    case SK::Leave: throw LeaveEx();
    case SK::Return: {
        ReturnEx r; r.v = s->e ? Eval(c, s->e.get()) : Value::I(0, TVoid());
        if (c.frames.empty()) { /* return en el nivel superior del script: termina el script */ }
        throw r;
    }
    case SK::Try: {
        if (s->isFinally) {
            try { c.tryDepth++; try { Exec(c, s->s1.get()); } catch (LeaveEx&) {} c.tryDepth--; }
            catch (BugCheckThrow&) { throw; }
            catch (...) { c.tryDepth--; Exec(c, s->s2.get()); throw; }
            Exec(c, s->s2.get());
            return;
        }
        int depth = c.tryDepth; u64 sp = c.sp; size_t fr = c.frames.size(); size_t sc = fr ? c.frames.back().scopes.size() : 0; int dep = c.depth;
        c.tryDepth++;
        try { Exec(c, s->s1.get()); c.tryDepth = depth; }
        catch (LeaveEx&) { c.tryDepth = depth; }
        catch (SehRaise& r) {
            c.tryDepth = depth;
            while (c.frames.size() > fr) c.frames.pop_back();
            if (fr && c.frames.back().scopes.size() > sc) c.frames.back().scopes.resize(sc);
            c.sp = sp; c.depth = dep;
            c.excCode = r.status;
            auto& st = c.w.step(2, c.kernel ? L"Driver" : L"Usuario", L"Excepción " + NtStatusText(r.status) + L" capturada por __except", r.msg); st.doc = c.doc; st.line = r.line;
            c.line = s->line;
            Value fv = Eval(c, s->exceptFilter.get());
            i64 f = (i64)(i32)fv.v;
            if (f == 1) { Exec(c, s->s2.get()); return; }
            if (f == -1) { Warn(c, L"EXCEPTION_CONTINUE_EXECUTION: se reanuda tras la instrucción que falló (la simulación continúa tras el bloque __try)"); return; }
            throw;
        }
        catch (...) { c.tryDepth = depth; throw; }
        return;
    }
    }
}

// ======================================================================= formato printf/DbgPrint
std::wstring FormatC(ExecCtx& c, const std::wstring& fmt, const std::vector<Value>& args, size_t ai) {
    std::wstring out;
    for (size_t i = 0; i < fmt.size(); i++) {
        wchar_t ch = fmt[i];
        if (ch != L'%') { out += ch; continue; }
        if (i + 1 < fmt.size() && fmt[i + 1] == L'%') { out += L'%'; i++; continue; }
        size_t j = i + 1; std::wstring flags; while (j < fmt.size() && wcschr(L"-+ #0", fmt[j])) flags += fmt[j++];
        int width = 0; if (j < fmt.size() && fmt[j] == L'*') { width = ai < args.size() ? (int)args[ai++].v : 0; j++; } else while (j < fmt.size() && iswdigit(fmt[j])) width = width * 10 + (fmt[j++] - L'0');
        int prec = -1; if (j < fmt.size() && fmt[j] == L'.') { j++; prec = 0; if (j < fmt.size() && fmt[j] == L'*') { prec = ai < args.size() ? (int)args[ai++].v : 0; j++; } else while (j < fmt.size() && iswdigit(fmt[j])) prec = prec * 10 + (fmt[j++] - L'0'); }
        std::wstring len; while (j < fmt.size() && wcschr(L"hlLqjztIw", fmt[j])) { len += fmt[j]; if (fmt[j] == L'I' && j + 2 < fmt.size() && (fmt.compare(j + 1, 2, L"64") == 0 || fmt.compare(j + 1, 2, L"32") == 0)) { len += fmt.substr(j + 1, 2); j += 2; } j++; }
        if (j >= fmt.size()) { out += fmt.substr(i); break; }
        wchar_t conv = fmt[j]; i = j;
        Value a = ai < args.size() ? args[ai] : Value::I(0); bool missing = ai >= args.size(); ai++;
        if (missing && conv != L'%') { Warn(c, L"Faltan argumentos para el formato «" + fmt + L"»"); }
        std::wstring s;
        bool is64 = len == L"ll" || len == L"I64" || len == L"I" || len == L"z" || len == L"j" || len == L"q";
        u64 x = is64 ? a.v : (u64)(u32)a.v;
        switch (conv) {
        case L'd': case L'i': { i64 v = is64 ? (i64)a.v : (i64)(i32)a.v; if (len == L"h") v = (i16)v; s = std::to_wstring(v); if (flags.find(L'+') != std::wstring::npos && v >= 0) s = L"+" + s; break; }
        case L'u': s = std::to_wstring(len == L"h" ? (u16)x : x); break;
        case L'x': case L'X': { s = hexw(len == L"h" ? (u16)x : x, 0, false); if (conv == L'x') s = lowerw(s); if (flags.find(L'#') != std::wstring::npos) s = (conv == L'x' ? L"0x" : L"0X") + s; break; }
        case L'o': { u64 v = x; do { s.insert(s.begin(), (wchar_t)(L'0' + (v & 7))); v >>= 3; } while (v); break; }
        case L'p': s = hexw(a.v, 16, false); break;
        case L'c': case L'C': s = std::wstring(1, (wchar_t)(conv == L'C' || len == L"l" || len == L"w" ? (u16)a.v : (u8)a.v)); break;
        case L's': case L'S': {
            bool wide = (conv == L'S') || len == L"l" || len == L"w" || len == L"ws";
            if (a.v == 0) { s = L"(null)"; break; }
            if (wide) s = ReadWStrChecked(c, a.v, prec >= 0 ? prec : 4096); else { std::string n = ReadAStrChecked(c, a.v, prec >= 0 ? prec : 4096); s.assign(n.begin(), n.end()); }
            break;
        }
        case L'Z': case L'z': {
            if (a.v == 0) { s = L"(null)"; break; }
            if (len == L"w") s = ReadUStrChecked(c, a.v);
            else { u16 l = (u16)ReadU(c, a.v, 2); u64 b = ReadU(c, a.v + 8, 8); for (u32 k = 0; k < l; k++) s += (wchar_t)(u8)ReadU(c, b + k, 1); }
            break;
        }
        case L'f': case L'g': case L'e': s = L"0.0"; break;
        case L'n': Warn(c, L"%n en una cadena de formato: escribe en memoria (vector clásico de ataque)"); s = L""; break;
        default: s = std::wstring(L"%") + conv;
        }
        if (prec > 0 && wcschr(L"diuxXo", conv) && (int)s.size() < prec) s = std::wstring(prec - s.size(), L'0') + s;
        if ((int)s.size() < width) { bool left = flags.find(L'-') != std::wstring::npos; wchar_t pad = flags.find(L'0') != std::wstring::npos && !left && conv != L's' ? L'0' : L' '; if (left) s += std::wstring(width - s.size(), L' '); else s = std::wstring(width - s.size(), pad) + s; }
        out += s;
    }
    return out;
}
}
