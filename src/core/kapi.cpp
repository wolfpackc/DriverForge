// DriverForge — API del kernel simulada, carga y descarga de drivers
#include "io.h"
namespace df {

const wchar_t* kDefaultDeviceSddl = L"D:P(A;;GA;;;SY)(A;;GRGWGX;;;BA)(A;;GRGWGX;;;WD)(A;;GRGX;;;RC)";
static TypeP tI() { return TInt(4, true); }
static Value st(u32 s) { return Value::I((u64)(i64)(i32)s, BuiltinType(L"NTSTATUS")); }
static Value vp(u64 a) { Value v; v.t = TPtr(TVoid()); v.v = a; return v; }
static std::wstring tagText(u32 tag) { std::wstring t; for (int i = 0; i < 4; i++) { wchar_t ch = (wchar_t)((tag >> (i * 8)) & 0xFF); t += iswprint(ch) ? ch : L'.'; } return t; }
static void need(ExecCtx& c, const std::wstring& fn, std::vector<Value>& a, size_t n) {
    if (a.size() < n) Err(c, fn + L" necesita " + std::to_wstring(n) + L" argumentos (recibe " + std::to_wstring(a.size()) + L")");
}
[[noreturn]] static void raiseK(ExecCtx& c, u32 status, const std::wstring& msg, const std::wstring& fix) {
    if (c.tryDepth > 0) RaiseSeh(c, status, msg);
    Bug(c, c.systemThread ? 0x7E : 0x3B, status, c.rip(), 0xFFFFF60D0C2E5F40ull, 0, msg + L" — la excepción se lanza FUERA de __try/__except y nadie la maneja.", fix);
}
static FlowStep& kstep(ExecCtx& c, int kind, const std::wstring& title, const std::wstring& detail = L"", u64 from = 0, u64 to = 0) {
    auto& s = c.w.step(kind, L"Driver", title, detail, from, to); s.doc = c.doc; s.line = c.line; return s;
}
static Drv* curDrv(ExecCtx& c) { return c.drv; }
static bool isObj(World& w, u64 a, const wchar_t* schema) { Obj* o = w.obj(a); return o && o->schema == schema; }
static void checkObjArg(ExecCtx& c, u64 a, const wchar_t* schema, const std::wstring& fn) {
    if (a == 0) Fault(c, 0, false, 5);
    Obj* o = c.w.obj(a);
    if (!o || o->schema != schema) {
        if (o && o->dead) Fault(c, a, false, 1);
        Bug(c, 0x50, a, 0, c.rip(), 2, fn + L" recibió " + addrw(a) + L" (" + c.w.describeAddr(a) + L") en lugar de un " + schema + L" válido.", L"Pasa el puntero correcto (revisa casts y variables sin inicializar).");
    }
    if (o->dead) Fault(c, a, false, 1);
}
static u64 devExtOf(World& w, u64 dev) { return w.fget(dev, L"DeviceExtension"); }

// ------------------------------------------------------------------ pool
static Value poolAllocate(ExecCtx& c, const std::wstring& fn, u64 size, u32 tag, bool paged, bool zero, bool nx, u64 type) {
    if (size == 0) Warn(c, fn + L" con tamaño 0", L"Comprueba el tamaño antes de reservar.");
    if (size >= 0x40000000ull) {
        kstep(c, 2, fn + L"(" + hexw(size) + L" bytes) → NULL", L"No hay memoria para una asignación tan grande: la rutina devuelve NULL. Si el código no lo comprueba, la siguiente escritura desreferencia NULL.");
        return vp(0);
    }
    if (tag == 0 || tag == 0x656E6F4E) Warn(c, L"Etiqueta de pool vacía o 'None'", L"Usa una etiqueta propia de 4 caracteres, p. ej. 'olleH' (se lee al revés en memoria: 'Hell').");
    if (!paged && !nx && type == 0) Warn(c, fn + L"(NonPagedPool): ese pool es EJECUTABLE", L"Usa NonPagedPoolNx (o ExAllocatePool2 con POOL_FLAG_NON_PAGED), que no es ejecutable.");
    if (paged && c.irql >= 2) Warn(c, L"Reserva de pool paginado a IRQL ≥ DISPATCH_LEVEL", L"A DISPATCH_LEVEL solo se puede usar pool no paginado.");
    std::wstring own = c.drv ? c.drv->name : L"?";
    u64 a = c.w.poolAlloc(size, tag, own, paged);
    Region* r = c.w.find(a);
    if (!zero) { for (u64 i = 0; i < size; i++) (*r->bytes)[i] = (u8)(0xA0 + ((a + i * 7) & 0x3F)); r->note = L"contenido NO inicializado (basura de usos anteriores)"; }
    r->allocLine = c.line; r->allocDoc = c.doc;
    if (c.drv) c.drv->pool.push_back(a);
    kstep(c, 1, fn + L" → " + addrw(a), std::to_wstring(size) + L" bytes de pool " + (paged ? L"paginado" : L"no paginado") + L", etiqueta '" + tagText(tag) + L"'" + (zero ? L", inicializado a cero" : L", SIN inicializar"));
    return vp(a);
}
static void poolFree(ExecCtx& c, const std::wstring& fn, u64 a, u32 tag, bool checkTag) {
    if (a == 0) Bug(c, 0xC2, 0x46, 0, 0, 0, fn + L"(NULL): se intentó liberar la dirección NULL.", L"Comprueba el puntero antes de liberarlo (if (p) ExFreePoolWithTag(p, TAG);).");
    auto it = c.w.mem.find(a);
    if (it == c.w.mem.end() || it->second.user || it->second.kind.find(L"pool") == std::wstring::npos)
        Bug(c, 0xC2, 0x46, a, 0, 0, fn + L"(" + addrw(a) + L"): esa dirección no es el inicio de una asignación de pool (" + c.w.describeAddr(a) + L").", L"Libera exactamente el puntero devuelto por ExAllocatePool2/ExAllocatePoolWithTag, nunca un puntero desplazado, de pila o de usuario.");
    Region& r = it->second;
    if (r.freed) Bug(c, 0xC2, 0x07, 0x1200, a, a - 0x10, L"DOBLE LIBERACIÓN: " + addrw(a) + L" ya se había liberado antes.", L"Pon el puntero a NULL tras liberarlo y revisa que no se libere en dos rutas (p. ej. CLOSE y Unload).");
    if (checkTag && tag != r.tag) Warn(c, fn + L": la etiqueta '" + tagText(tag) + L"' no coincide con la de la asignación ('" + tagText(r.tag) + L"')", L"Usa la misma etiqueta al reservar y al liberar.");
    c.w.freeRegion(a, L"liberado por " + fn + L" (línea " + std::to_wstring(c.line) + L")");
    if (c.drv) c.drv->pool.erase(std::remove(c.drv->pool.begin(), c.drv->pool.end(), a), c.drv->pool.end());
    kstep(c, 1, fn + L"(" + addrw(a) + L")", std::to_wstring(r.size) + L" bytes devueltos al pool");
}

// ------------------------------------------------------------------ dispositivos
static Value createDevice(ExecCtx& c, std::vector<Value>& a, bool secure, const std::wstring& fn) {
    need(c, fn, a, secure ? 9 : 7);
    World& w = c.w; Drv* d = curDrv(c);
    u64 drvObj = a[0].v; checkObjArg(c, drvObj, L"DRIVER_OBJECT", fn);
    u64 extSize = (u32)a[1].v, nameUs = a[2].v; u32 type = (u32)a[3].v, chars = (u32)a[4].v; bool excl = a[5].v != 0;
    u64 outPtr = secure ? a[8].v : a[6].v;
    std::wstring name;
    if (nameUs) {
        u64 buf = ReadU(c, nameUs + 8, 8); u16 len = (u16)ReadU(c, nameUs, 2);
        if (!buf || !len) { kstep(c, 3, fn + L" → STATUS_OBJECT_NAME_INVALID", L"El UNICODE_STRING del nombre está vacío (¿olvidaste RtlInitUnicodeString?)."); return st(0xC0000033); }
        name = ReadUStrChecked(c, nameUs);
    }
    if (c.irql > 0) Warn(c, fn + L" llamado a IRQL " + std::to_wstring(c.irql), L"IoCreateDevice requiere PASSIVE_LEVEL.");
    SecDesc sd; std::wstring err;
    if (secure) {
        std::wstring sddl = a[6].v ? ReadUStrChecked(c, a[6].v) : L"";
        if (!ParseSddl(sddl, sd, err)) { kstep(c, 3, fn + L" → STATUS_INVALID_PARAMETER", L"SDDL no válido: " + err).fixText = L"Ejemplo válido: SDDL_DEVOBJ_SYS_ALL_ADM_ALL = L\"D:P(A;;GA;;;SY)(A;;GA;;;BA)\""; return st(0xC000000D); }
        sd.owner = L"S-1-5-32-544"; sd.group = L"S-1-5-18";
    } else ParseSddl(kDefaultDeviceSddl, sd, err);
    if (!name.empty()) {
        std::wstring rem; auto ex = w.nsLookup(name, &rem);
        if (ex && rem.empty() && ex->type != L"Directory") { kstep(c, 3, fn + L" → STATUS_OBJECT_NAME_COLLISION", L"Ya existe un objeto llamado " + name + L" (¿el driver se cargó dos veces o no borró el dispositivo al descargarse?)."); return st(0xC0000035); }
        size_t sl = name.find_last_of(L'\\'); std::wstring dir = sl == 0 ? L"\\" : name.substr(0, sl);
        auto dn = w.nsDir(dir);
        if (!dn) { kstep(c, 3, fn + L" → STATUS_OBJECT_PATH_NOT_FOUND", L"El directorio «" + dir + L"» no existe en el Object Manager.").fixText = L"Los dispositivos se crean en \\Device\\: L\"\\\\Device\\\\MiDispositivo\""; return st(0xC000003A); }
        if (!startsw(name, L"\\Device\\")) Warn(c, L"El dispositivo se crea fuera de \\Device (" + name + L")", L"Por convención los DEVICE_OBJECT van en \\Device\\Nombre.");
    }
    if (outPtr == 0) Fault(c, 0, true, 5);
    u64 sdA = w.newSd(sd, d ? d->name : L"?");
    u64 extAligned = (extSize + 15) & ~15ull;
    u64 dev = w.newKernelObject(L"DEVICE_OBJECT", L"Device", name, 0x69766544 /*Devi*/, d ? d->name : L"?", sdA, extAligned + 0x70);
    Obj& o = *w.obj(dev); o.ownerDriver = d ? d->name : L""; o.created = { c.doc, c.line, LineText(c, c.line) }; NoteCode(c, dev);
    if (!name.empty()) { u32 s2; auto n = w.nsInsert(name, L"Device", dev, s2, d ? d->name : L""); (void)n; }
    u64 ext = extSize ? dev + 0x150 : 0, doe = dev + 0x150 + extAligned;
    w.newObj(L"DEVOBJ_EXTENSION", doe, L"DEVOBJ_EXTENSION de " + (name.empty() ? std::wstring(L"(sin nombre)") : name));
    u16 t16 = 13, sz = 0x70; w.write(doe, &t16, 2); w.write(doe + 2, &sz, 2); w.write(doe + 8, &dev, 8);
    if (extSize) { if (Region* r = w.find(ext)) { (void)r; } }
    w.fset(dev, L"Size", 0x150 + extSize); w.fset(dev, L"DriverObject", drvObj);
    u64 first = w.fget(drvObj, L"DeviceObject"); w.fset(dev, L"NextDevice", first); w.fset(drvObj, L"DeviceObject", dev);
    u32 flags = 0x80 | (excl ? 0x8 : 0) | (name.empty() ? 0 : 0x40);
    w.fset(dev, L"Flags", flags); w.fset(dev, L"Characteristics", chars); w.fset(dev, L"DeviceType", type); w.fset(dev, L"StackSize", 1);
    w.fset(dev, L"DeviceExtension", ext); w.fset(dev, L"SecurityDescriptor", sdA); w.fset(dev, L"DeviceObjectExtension", doe);
    w.fset(dev, L"AlignmentRequirement", 0); w.fset(dev, L"ActiveThreadCount", 0);
    { u8 one = 1; w.write(w.faddr(dev, L"DeviceLock"), &one, 1); u32 sig = 1; w.write(w.faddr(dev, L"DeviceLock") + 4, &sig, 4); }
    if (d && !d->loaded) d->createdInEntry.push_back(dev);
    WriteU(c, outPtr, dev, 8);
    std::wstring detail = L"DEVICE_OBJECT en " + addrw(dev) + L"; DeviceExtension de " + std::to_wstring(extSize) + L" bytes" + (ext ? L" en " + addrw(ext) : L"") +
        L"; tipo " + (ConstName(L"FILE_DEVICE_", type).empty() ? hexw(type) : ConstName(L"FILE_DEVICE_", type)) + L"; SD: " + sd.sddl() + L". Flags incluye DO_DEVICE_INITIALIZING hasta que termine DriverEntry.";
    kstep(c, 1, fn + L" → " + (name.empty() ? L"(dispositivo sin nombre)" : name), detail, drvObj, dev);
    if (!(chars & 0x100) && !name.empty()) Warn(c, L"El dispositivo " + name + L" se crea SIN FILE_DEVICE_SECURE_OPEN",
        L"Sin esa característica, abrir «" + name + L"\\cualquier\\cosa» se salta el descriptor de seguridad del dispositivo. Pasa FILE_DEVICE_SECURE_OPEN en DeviceCharacteristics.");
    return st(0);
}
static Value deleteDevice(ExecCtx& c, u64 dev) {
    World& w = c.w; checkObjArg(c, dev, L"DEVICE_OBJECT", L"IoDeleteDevice");
    Obj& o = *w.obj(dev);
    u64 drvObj = w.fget(dev, L"DriverObject");
    // desenlazar de la lista del driver
    u64 cur = w.fget(drvObj, L"DeviceObject"), prev = 0;
    while (cur && cur != dev) { prev = cur; cur = w.fget(cur, L"NextDevice"); }
    if (cur == dev) { u64 nx = w.fget(dev, L"NextDevice"); if (prev) w.fset(prev, L"NextDevice", nx); else w.fset(drvObj, L"DeviceObject", nx); }
    std::wstring name = o.label;
    if (!name.empty()) w.nsRemove(name);
    i64 refs = (i32)w.fget(dev, L"ReferenceCount");
    NoteCode(c, dev);
    if (refs > 0) {
        kstep(c, 2, L"IoDeleteDevice(" + (name.empty() ? addrw(dev) : name) + L"): borrado diferido", L"Todavía hay " + std::to_wstring(refs) + L" apertura(s) (FILE_OBJECT) contra el dispositivo: el nombre desaparece del namespace pero el objeto vive hasta que se cierren.", 0, dev);
        o.note = L"Borrado pendiente (DOE_DELETE_PENDING)";
        return Value::I(0, TVoid());
    }
    u64 hdr = o.header; Region* r = w.find(hdr ? hdr : dev);
    if (r) w.freeRegion(r->base, L"IoDeleteDevice");
    kstep(c, 1, L"IoDeleteDevice(" + (name.empty() ? addrw(dev) : name) + L")", L"El DEVICE_OBJECT se elimina del namespace y se libera (su DeviceExtension también: no la uses después).", drvObj, dev);
    return Value::I(0, TVoid());
}
static Value createSymlink(ExecCtx& c, u64 linkUs, u64 targetUs) {
    World& w = c.w; Drv* d = curDrv(c);
    std::wstring link = ReadUStrChecked(c, linkUs), target = ReadUStrChecked(c, targetUs);
    if (link.empty()) { kstep(c, 3, L"IoCreateSymbolicLink → STATUS_OBJECT_NAME_INVALID", L"El nombre del enlace está vacío."); return st(0xC0000033); }
    std::wstring full = link;
    if (startsw(link, L"\\??\\")) {
        if (!c.systemThread && c.proc && c.proc->pid != 4) {
            full = w.dosDevicesFor(*c.proc) + link.substr(3);
            Warn(c, L"IoCreateSymbolicLink con \\??\\ fuera de DriverEntry: se crea en el DosDevices de la SESIÓN del proceso llamante (" + w.dosDevicesFor(*c.proc) + L")",
                 L"Para que todos los procesos lo vean usa \\GLOBAL??\\Nombre o \\DosDevices\\Global\\Nombre.");
        } else full = L"\\GLOBAL??" + link.substr(3);
    } else if (startsw(link, L"\\DosDevices\\Global\\")) full = L"\\GLOBAL??\\" + link.substr(19);
    else if (startsw(link, L"\\DosDevices\\")) full = L"\\GLOBAL??\\" + link.substr(12);
    else if (!startsw(link, L"\\GLOBAL??\\")) Warn(c, L"Enlace simbólico fuera de \\??\\ / \\GLOBAL?? (" + link + L"): CreateFile(\"\\\\.\\…\") no lo encontrará", L"Usa L\"\\\\??\\\\Nombre\".");
    std::wstring rem; auto ex = w.nsLookup(full, &rem);
    { size_t sl = full.find_last_of(L'\\'); auto dir = w.nsDir(full.substr(0, sl)); if (dir && w.nsChild(dir, full.substr(sl + 1))) ex = w.nsChild(dir, full.substr(sl + 1)); else ex = nullptr; }
    if (ex) { auto& s = kstep(c, 3, L"IoCreateSymbolicLink → STATUS_OBJECT_NAME_COLLISION", L"Ya existe «" + full + L"» (→ " + ex->target + L"). Típico al recargar un driver que no llamó a IoDeleteSymbolicLink en su DriverUnload."); s.fixText = L"En DriverUnload: IoDeleteSymbolicLink(&symLink);"; return st(0xC0000035); }
    u64 so = w.newKernelObject(L"OBJECT_SYMBOLIC_LINK", L"SymbolicLink", full, 0x626D7953 /*SymL*/, d ? d->name : L"?");
    w.fset(so, L"CreationTime", 0x01DB5A3C00000000ull + (u64)(w.clock * 10000000)); w.writeUStrAt(w.faddr(so, L"LinkTarget"), target, d ? d->name : L"?");
    w.fset(so, L"AccessMask", 0xF0001); w.fset(so, L"IntegrityLevel", 0x2000);
    Obj& o = *w.obj(so); o.ownerDriver = d ? d->name : L""; o.created = { c.doc, c.line, LineText(c, c.line) }; NoteCode(c, so);
    u32 s2; auto n = w.nsInsert(full, L"SymbolicLink", so, s2, d ? d->name : L"");
    if (!n) { kstep(c, 3, L"IoCreateSymbolicLink → " + NtStatusText(s2), L"No se pudo insertar «" + full + L"» en el namespace."); return st(s2); }
    n->target = target;
    std::wstring rem2; auto tgt = w.nsLookup(target, &rem2);
    u64 toObj = tgt ? tgt->obj : 0;
    kstep(c, 1, L"IoCreateSymbolicLink: " + full + L" → " + target, (tgt ? L"El destino existe (" + tgt->type + L")." : L"Atención: el destino «" + target + L"» todavía NO existe; el enlace queda colgando hasta que se cree.") + L" Desde modo usuario se abrirá como \\\\.\\" + full.substr(full.find_last_of(L'\\') + 1), so, toObj);
    if (!tgt) Warn(c, L"El enlace " + full + L" apunta a «" + target + L"», que no existe", L"Comprueba que el nombre coincide EXACTAMENTE con el de IoCreateDevice.");
    return st(0);
}
static Value deleteSymlink(ExecCtx& c, u64 linkUs) {
    World& w = c.w; std::wstring link = ReadUStrChecked(c, linkUs);
    std::wstring full = link;
    if (startsw(link, L"\\??\\")) full = L"\\GLOBAL??" + link.substr(3); else if (startsw(link, L"\\DosDevices\\")) full = L"\\GLOBAL??\\" + link.substr(12);
    size_t sl = full.find_last_of(L'\\'); auto dir = w.nsDir(full.substr(0, sl)); auto n = dir ? w.nsChild(dir, full.substr(sl + 1)) : nullptr;
    if (!n || n->type != L"SymbolicLink") { kstep(c, 2, L"IoDeleteSymbolicLink(" + link + L") → STATUS_OBJECT_NAME_NOT_FOUND", L"No existe ese enlace (¿nombre distinto al usado en IoCreateSymbolicLink?)."); return st(0xC0000034); }
    u64 so = n->obj; w.nsRemove(full);
    if (Obj* o = w.obj(so)) { NoteCode(c, so); if (Region* r = w.find(o->header ? o->header - 0x20 : so)) w.freeRegion(r->base, L"IoDeleteSymbolicLink"); }
    kstep(c, 1, L"IoDeleteSymbolicLink(" + link + L")", L"El enlace desaparece de " + full.substr(0, sl), so, 0);
    return st(0);
}
static Value completeRequest(ExecCtx& c, u64 irp, u64 boost) {
    World& w = c.w;
    if (irp == 0) Fault(c, 0, false, 5);
    Obj* o = w.obj(irp);
    if (!o || o->schema != L"IRP") Bug(c, 0x44, irp, 0x1376, 0, 0, L"IoCompleteRequest recibió algo que no es un IRP (" + w.describeAddr(irp) + L").", L"Pasa el PIRP que recibió la rutina de despacho.");
    if (o->dead || o->note == L"completado" || df::startsw(o->note, L"✓ Completado")) {
        Bug(c, 0x44, irp, 0x1376, 0, 0, L"IoCompleteRequest se llamó DOS VECES sobre el mismo IRP (" + addrw(irp) + L"). Tras la primera llamada el IRP pertenece de nuevo al I/O manager, que puede haberlo liberado y reutilizado.",
            L"Completa cada IRP exactamente una vez. Patrón típico: 'IoCompleteRequest(Irp, …); return status;' en cada rama, sin volver a completarlo al final.");
    }
    if (c.drv && c.irql > 2) Warn(c, L"IoCompleteRequest a IRQL > DISPATCH_LEVEL");
    u32 status = (u32)w.fget(irp, L"IoStatus.Status"); u64 info = w.fget(irp, L"IoStatus.Information");
    if (status == 0x103) Warn(c, L"IoCompleteRequest con IoStatus.Status = STATUS_PENDING", L"Al completar, IoStatus.Status debe contener el resultado final.");
    w.setNote(irp, L"completado"); c.completions++;
    NoteCode(c, irp);
    kstep(c, 1, L"IoCompleteRequest(Irp, " + (boost ? std::to_wstring(boost) : std::wstring(L"IO_NO_INCREMENT")) + L")", L"IoStatus.Status = " + NtStatusText(status) + L", IoStatus.Information = " + udecw(info) + L". El IRP vuelve al I/O manager.", irp, w.fget(irp, L"Tail.Overlay.Thread"));
    return Value::I(0, TVoid());
}

// ------------------------------------------------------------------ cadenas
static u64 wlen(ExecCtx& c, u64 p) { u64 n = 0; while (ReadU(c, p + n * 2, 2)) { n++; if (n > 0x7FFF) break; } return n; }
static Value initUnicode(ExecCtx& c, u64 us, u64 src) {
    if (us == 0) Fault(c, 0, true, 5);
    u64 n = src ? wlen(c, src) : 0;
    if (n * 2 > 0xFFFC) n = 0x7FFE;
    WriteU(c, us, n * 2, 2); WriteU(c, us + 2, src ? n * 2 + 2 : 0, 2); WriteU(c, us + 8, src, 8);
    return Value::I(0, TVoid());
}

// ------------------------------------------------------------------ built-ins de kernel
bool KernelBuiltin(ExecCtx& c, const std::wstring& n, const Expr* call, std::vector<Value>& a, Value& out) {
    World& w = c.w;
    auto A = [&](size_t i) -> u64 { if (i >= a.size()) Err(c, n + L": faltan argumentos"); return a[i].v; };
    if (n == L"DbgPrint" || n == L"DbgPrintEx" || n == L"KdPrintEx" || n == L"vDbgPrintEx") {
        size_t fi = (n == L"DbgPrint") ? 0 : 2;
        if (a.size() <= fi) Err(c, n + L": falta la cadena de formato");
        std::string f8 = ReadAStrChecked(c, a[fi].v); std::wstring f(f8.begin(), f8.end());
        std::wstring s = FormatC(c, f, a, fi + 1);
        bool shown = true;
        if (n != L"DbgPrint") { u32 lvl = (u32)a[1].v; if (lvl > 3 && lvl < 32) shown = false; }
        w.dbgOut.push_back(std::wstring(L"[") + (c.drv ? c.drv->name : L"?") + L"] " + s);
        kstep(c, 0, n + L": " + trimw(s), shown ? L"Visible en DebugView/WinDbg (Capture Kernel)." : L"Filtrado por defecto: el nivel es mayor que DPFLTR_INFO_LEVEL; actívalo con la máscara Debug Print Filter.");
        if (call && call->a.size() > 1 && c.drv) { size_t pct = 0; for (size_t i = 0; i + 1 < f.size(); i++) if (f[i] == L'%' && f[i + 1] != L'%') pct++; else if (f[i] == L'%') i++; if (pct + fi + 1 < a.size()) Warn(c, n + L": sobran argumentos para el formato"); }
        out = st(0); return true;
    }
    if (n == L"IoCreateDevice") { out = createDevice(c, a, false, n); return true; }
    if (n == L"IoCreateDeviceSecure" || n == L"WdmlibIoCreateDeviceSecure") { out = createDevice(c, a, true, n); return true; }
    if (n == L"IoDeleteDevice") { out = deleteDevice(c, A(0)); return true; }
    if (n == L"IoCreateSymbolicLink" || n == L"IoCreateUnprotectedSymbolicLink") { out = createSymlink(c, A(0), A(1)); return true; }
    if (n == L"IoDeleteSymbolicLink") { out = deleteSymlink(c, A(0)); return true; }
    if (n == L"IoCompleteRequest" || n == L"IofCompleteRequest") { out = completeRequest(c, A(0), a.size() > 1 ? a[1].v : 0); return true; }
    if (n == L"IoGetCurrentIrpStackLocation") {
        u64 irp = A(0); if (irp < 0x10000) Fault(c, irp, false, 5);
        u64 s = ReadU(c, irp + 0xB8, 8); out.t = BuiltinType(L"PIO_STACK_LOCATION"); out.v = s; return true;
    }
    if (n == L"IoMarkIrpPending") {
        u64 irp = A(0); u64 s = ReadU(c, irp + 0xB8, 8); u8 ctl = (u8)ReadU(c, s + 3, 1); WriteU(c, s + 3, ctl | 1, 1);
        c.markedPending = true; kstep(c, 0, L"IoMarkIrpPending(Irp)", L"SL_PENDING_RETURNED en la IO_STACK_LOCATION: el driver promete devolver STATUS_PENDING y completar el IRP más tarde.", 0, irp);
        out = Value::I(0, TVoid()); return true;
    }
    if (n == L"IoGetCurrentProcess" || n == L"PsGetCurrentProcess") { out.t = BuiltinType(L"PEPROCESS"); out.v = c.proc ? c.proc->eprocess : 0; return true; }
    if (n == L"PsGetCurrentThread" || n == L"KeGetCurrentThread") { out.t = BuiltinType(L"PETHREAD"); out.v = c.proc ? c.proc->ethread : 0; return true; }
    if (n == L"PsGetCurrentProcessId") { out = vp(c.proc ? c.proc->pid : 4); return true; }
    if (n == L"PsGetCurrentThreadId") { out = vp(c.proc ? c.proc->tid : 8); return true; }
    if (n == L"PsGetProcessId") { u64 e = A(0); out = vp(w.fget(e, L"UniqueProcessId")); return true; }
    if (n == L"IoGetRequestorProcessId") { u64 irp = A(0); u64 th = ReadU(c, irp + 0x98, 8); out = Value::I(w.fget(th, L"Cid.UniqueProcess"), TInt(4, false)); return true; }
    if (n == L"IoGetRequestorProcess") { u64 irp = A(0); u64 th = ReadU(c, irp + 0x98, 8); out.t = BuiltinType(L"PEPROCESS"); out.v = w.fget(th, L"Tcb.Process"); return true; }
    if (n == L"PsGetProcessImageFileName") { u64 e = A(0); out.t = TPtr(TChar()); out.v = w.faddr(e, L"ImageFileName"); return true; }
    if (n == L"IoIs32bitProcess") { out = Value::I(0, tI()); return true; }
    if (n == L"ExGetPreviousMode" || n == L"KeGetPreviousMode") { out = Value::I(c.systemThread ? 0 : 1, TInt(1, false)); return true; }
    if (n == L"PsLookupProcessByProcessId") {
        u64 pid = A(0), outp = A(1); auto p = w.proc((u32)pid);
        if (!p) { out = st(0xC000000B); return true; }
        WriteU(c, outp, p->eprocess, 8); u64 hdr = p->eprocess - 0x30; u64 pc = 0; w.read(hdr, &pc, 8); pc++; w.write(hdr, &pc, 8);
        kstep(c, 1, L"PsLookupProcessByProcessId(" + std::to_wstring(pid) + L") → " + p->name, L"Se incrementa PointerCount del EPROCESS: hay que llamar a ObDereferenceObject después.", 0, p->eprocess);
        out = st(0); return true;
    }
    if (n == L"ObReferenceObject" || n == L"ObfReferenceObject" || n == L"ObDereferenceObject" || n == L"ObfDereferenceObject") {
        u64 o = A(0); Obj* ob = w.obj(o);
        if (!ob || !ob->header) Bug(c, 0x18, 0, o, 1, 0, n + L" sobre algo que no es un objeto del Object Manager (" + w.describeAddr(o) + L").", L"Pasa el puntero al cuerpo del objeto (EPROCESS, FILE_OBJECT, DEVICE_OBJECT…).");
        i64 pc = 0; w.read(ob->header, &pc, 8); pc += (n.find(L"De") != std::wstring::npos) ? -1 : 1;
        if (pc < 0) Bug(c, 0x18, 0, o, 1, (u64)pc, L"REFERENCE_BY_POINTER: el contador de referencias de " + ob->schema + L" baja de cero (ObDereferenceObject de más).", L"Cada ObDereferenceObject debe emparejarse con una referencia previa.");
        w.write(ob->header, &pc, 8); out = Value::I(0, TVoid()); return true;
    }
    if (n == L"RtlInitUnicodeString") { out = initUnicode(c, A(0), A(1)); return true; }
    if (n == L"RtlInitAnsiString" || n == L"RtlInitString") { u64 s = A(0), p = A(1); u64 l = p ? ReadAStrChecked(c, p).size() : 0; WriteU(c, s, l, 2); WriteU(c, s + 2, p ? l + 1 : 0, 2); WriteU(c, s + 8, p, 8); out = Value::I(0, TVoid()); return true; }
    if (n == L"RtlCopyUnicodeString") {
        u64 d = A(0), s = A(1); u16 max = (u16)ReadU(c, d + 2, 2); u64 db = ReadU(c, d + 8, 8);
        if (!s) { WriteU(c, d, 0, 2); out = Value::I(0, TVoid()); return true; }
        u16 sl = (u16)ReadU(c, s, 2); u64 sb = ReadU(c, s + 8, 8); u16 n2 = std::min(sl, max);
        std::vector<u8> buf(n2); MemRead(c, sb, buf.data(), n2); MemWrite(c, db, buf.data(), n2); if (n2 + 2 <= max) WriteU(c, db + n2, 0, 2);
        WriteU(c, d, n2, 2); if (sl > max) Warn(c, L"RtlCopyUnicodeString trunca la cadena (destino de " + std::to_wstring(max) + L" bytes)");
        out = Value::I(0, TVoid()); return true;
    }
    if (n == L"RtlCompareUnicodeString" || n == L"RtlEqualUnicodeString") {
        std::wstring x = ReadUStrChecked(c, A(0)), y = ReadUStrChecked(c, A(1)); bool ci = a.size() > 2 && a[2].v;
        if (ci) { x = upperw(x); y = upperw(y); }
        if (n == L"RtlEqualUnicodeString") out = Value::I(x == y ? 1 : 0, TInt(1, false)); else out = Value::I((u64)(i64)(x < y ? -1 : x > y ? 1 : 0), tI());
        return true;
    }
    if (n == L"RtlPrefixUnicodeString") { std::wstring x = ReadUStrChecked(c, A(0)), y = ReadUStrChecked(c, A(1)); bool ci = a.size() > 2 && a[2].v; out = Value::I(ci ? startsw(y, x) : y.compare(0, x.size(), x) == 0, TInt(1, false)); return true; }
    if (n == L"RtlAppendUnicodeToString" || n == L"RtlAppendUnicodeStringToString") {
        u64 d = A(0); std::wstring add = n == L"RtlAppendUnicodeToString" ? ReadWStrChecked(c, A(1)) : ReadUStrChecked(c, A(1));
        u16 len = (u16)ReadU(c, d, 2), max = (u16)ReadU(c, d + 2, 2); u64 db = ReadU(c, d + 8, 8);
        if (len + add.size() * 2 > max) { out = st(0xC0000023); return true; }
        for (size_t i = 0; i < add.size(); i++) WriteU(c, db + len + i * 2, add[i], 2);
        len += (u16)(add.size() * 2); WriteU(c, d, len, 2); if (len + 2 <= max) WriteU(c, db + len, 0, 2);
        out = st(0); return true;
    }
    if (n == L"RtlStringCbCopyW" || n == L"RtlStringCchCopyW" || n == L"RtlStringCbCopyA" || n == L"RtlStringCchCopyA" || n == L"RtlStringCbCatW" || n == L"RtlStringCchCatW") {
        bool wide = n.back() == L'W', cb = n.find(L"Cb") != std::wstring::npos, cat = n.find(L"Cat") != std::wstring::npos;
        u64 d = A(0), size = A(1), s = A(2); u64 cap = cb ? size / (wide ? 2 : 1) : size; int cs = wide ? 2 : 1;
        if (cap == 0 || cap > 0x7FFFFFFF) { out = st(0xC000000D); return true; }
        u64 start = 0; if (cat) { while (start < cap && ReadU(c, d + start * cs, cs)) start++; if (start == cap) { out = st(0xC000000D); return true; } }
        u64 i = 0; bool trunc = false;
        for (;; i++) { u64 ch = ReadU(c, s + i * cs, cs); if (!ch) break; if (start + i + 1 >= cap) { trunc = true; break; } WriteU(c, d + (start + i) * cs, ch, cs); }
        WriteU(c, d + (start + i) * cs, 0, cs);
        out = st(trunc ? 0x80000005 : 0);
        if (trunc) kstep(c, 2, n + L" truncó la cadena (STATUS_BUFFER_OVERFLOW)", L"El destino tiene capacidad para " + std::to_wstring(cap) + L" caracteres incluido el terminador. A diferencia de wcscpy, nunca desborda.");
        return true;
    }
    if (n == L"RtlStringCbPrintfW" || n == L"RtlStringCchPrintfW" || n == L"RtlStringCbPrintfA" || n == L"RtlStringCchPrintfA") {
        bool wide = n.back() == L'W', cb = n.find(L"Cb") != std::wstring::npos; int cs = wide ? 2 : 1;
        u64 d = A(0), size = A(1); u64 cap = cb ? size / cs : size;
        std::wstring f; if (wide) f = ReadWStrChecked(c, A(2)); else { auto s8 = ReadAStrChecked(c, A(2)); f.assign(s8.begin(), s8.end()); }
        std::wstring s = FormatC(c, f, a, 3); bool trunc = s.size() + 1 > cap; if (trunc) s = s.substr(0, cap ? cap - 1 : 0);
        for (size_t i = 0; i < s.size(); i++) WriteU(c, d + i * cs, (u16)s[i], cs); if (cap) WriteU(c, d + s.size() * cs, 0, cs);
        out = st(trunc ? 0x80000005 : 0); return true;
    }
    if (n == L"RtlStringCbLengthW" || n == L"RtlStringCchLengthW") {
        u64 s = A(0), max = A(1), outp = a.size() > 2 ? a[2].v : 0; bool cb = n.find(L"Cb") != std::wstring::npos; u64 cap = cb ? max / 2 : max;
        u64 i = 0; while (i < cap && ReadU(c, s + i * 2, 2)) i++;
        if (i == cap) { out = st(0xC000000D); return true; }
        if (outp) WriteU(c, outp, cb ? i * 2 : i, 8); out = st(0); return true;
    }
    if (n == L"ExAllocatePoolWithTag" || n == L"ExAllocatePoolZero" || n == L"ExAllocatePoolUninitialized" || n == L"ExAllocatePool" || n == L"ExAllocatePoolWithQuotaTag") {
        u64 type = A(0), size = A(1); u32 tag = a.size() > 2 ? (u32)a[2].v : 0x20206B44;
        if (n == L"ExAllocatePool") Warn(c, L"ExAllocatePool está obsoleta", L"Usa ExAllocatePool2(POOL_FLAG_NON_PAGED, tamaño, 'etiq').");
        if (n == L"ExAllocatePoolWithTag") Warn(c, L"ExAllocatePoolWithTag está obsoleta desde Windows 10 2004 y no inicializa la memoria", L"Usa ExAllocatePool2, que devuelve memoria a cero.");
        bool paged = (type & 1) != 0; bool nx = (type & 0x200) != 0;
        out = poolAllocate(c, n, size, tag, paged, n == L"ExAllocatePoolZero", nx, type); return true;
    }
    if (n == L"ExAllocatePool2" || n == L"ExAllocatePool3") {
        u64 flags = A(0), size = A(1); u32 tag = (u32)A(2);
        if (!(flags & (0x40 | 0x80 | 0x100))) Warn(c, L"ExAllocatePool2 sin POOL_FLAG_NON_PAGED/PAGED", L"Indica el tipo de pool: POOL_FLAG_NON_PAGED o POOL_FLAG_PAGED.");
        bool paged = (flags & 0x100) != 0;
        out = poolAllocate(c, n, size, tag, paged, !(flags & 0x2), true, 0x200); return true;
    }
    if (n == L"ExFreePoolWithTag") { poolFree(c, n, A(0), (u32)A(1), true); out = Value::I(0, TVoid()); return true; }
    if (n == L"ExFreePool" || n == L"ExFreePool2") { poolFree(c, n, A(0), 0, false); out = Value::I(0, TVoid()); return true; }
    if (n == L"ProbeForRead" || n == L"ProbeForWrite") {
        u64 p = A(0), len = A(1), al = a.size() > 2 ? a[2].v : 1;
        if (len == 0) { out = Value::I(0, TVoid()); return true; }
        if (al && (p & (al - 1))) raiseK(c, 0x80000002, n + L": " + addrw(p) + L" no está alineado a " + std::to_wstring(al) + L" (STATUS_DATATYPE_MISALIGNMENT)", L"Pasa la alineación correcta del tipo (1 para bytes, __alignof(ULONG)…).");
        if (p + len < p || p + len > 0x00007FFFFFFF0000ull) raiseK(c, 0xC0000005, n + L": el rango " + addrw(p) + L"+" + hexw(len) + L" no está entero en el espacio de USUARIO (STATUS_ACCESS_VIOLATION)", L"Un puntero que viene del usuario y apunta al kernel es un ataque clásico: ProbeFor* lo detecta, pero solo dentro de __try.");
        if (n == L"ProbeForWrite") for (u64 q = p; q < p + len; q += 0x1000) { Region* r = w.find(q); if (!r || !r->user || (c.proc && r->pid != c.proc->pid)) raiseK(c, 0xC0000005, L"ProbeForWrite: la página " + addrw(q & ~0xFFFull) + L" no es escribible en el proceso", L"Valida tamaños y usa __try/__except."); }
        if (c.tryDepth == 0) Warn(c, n + L" fuera de __try/__except", L"ProbeForRead/Write LANZAN una excepción si el búfer no es válido: deben ir dentro de __try { … } __except (EXCEPTION_EXECUTE_HANDLER) { … }.");
        c.probed.push_back({ p, len });
        kstep(c, 1, n + L"(" + addrw(p) + L", " + std::to_wstring(len) + L")", n == L"ProbeForRead" ? L"Solo comprueba que el RANGO está en el espacio de usuario; el acceso real aún puede fallar (por eso va dentro de __try)." : L"Comprueba el rango y que las páginas son escribibles.");
        out = Value::I(0, TVoid()); return true;
    }
    if (n == L"MmGetSystemAddressForMdlSafe" || n == L"MmGetSystemAddressForMdl") {
        u64 mdl = A(0); if (!mdl) Fault(c, 0, false, 5);
        if (!isObj(w, mdl, L"MDL")) Bug(c, 0x50, mdl, 0, c.rip(), 2, L"MmGetSystemAddressForMdlSafe recibió algo que no es un MDL (" + w.describeAddr(mdl) + L"). ¿Usaste Irp->MdlAddress con METHOD_BUFFERED o sin DO_DIRECT_IO?", L"Irp->MdlAddress solo es válido con METHOD_IN_DIRECT/METHOD_OUT_DIRECT o DO_DIRECT_IO.");
        u64 va = w.fget(mdl, L"MappedSystemVa"); u16 fl = (u16)w.fget(mdl, L"MdlFlags"); w.fset(mdl, L"MdlFlags", fl | 0x1);
        kstep(c, 1, L"MmGetSystemAddressForMdlSafe → " + addrw(va), L"Dirección de sistema que mapea las MISMAS páginas físicas que el búfer de usuario: escribir aquí escribe directamente en la memoria del proceso.", mdl, 0);
        out = vp(va); return true;
    }
    if (n == L"MmGetMdlByteCount") { out = Value::I(w.fget(A(0), L"ByteCount"), TInt(4, false)); return true; }
    if (n == L"MmGetMdlVirtualAddress") { u64 m = A(0); out = vp(w.fget(m, L"StartVa") + w.fget(m, L"ByteOffset")); return true; }
    if (n == L"MmIsAddressValid") { Region* r = w.find(A(0)); out = Value::I(r && !r->freed && (!r->user || (c.proc && r->pid == c.proc->pid)) ? 1 : 0, TInt(1, false)); return true; }
    if (n == L"KeGetCurrentIrql") { out = Value::I(c.irql, TInt(1, false)); return true; }
    if (n == L"KeRaiseIrql" || n == L"KfRaiseIrql") {
        u8 nw = (u8)A(0); if (nw < c.irql) Bug(c, 0x9, c.irql, nw, 0, 0, L"IRQL_NOT_GREATER_OR_EQUAL: KeRaiseIrql a un IRQL MENOR que el actual.", L"Para bajar el IRQL usa KeLowerIrql.");
        if (a.size() > 1 && a[1].v) WriteU(c, a[1].v, c.irql, 1);
        kstep(c, 0, L"KeRaiseIrql(" + std::to_wstring(nw) + L")", L"IRQL " + std::to_wstring(c.irql) + L" → " + std::to_wstring(nw)); c.irql = nw; out = Value::I(0, TVoid()); return true;
    }
    if (n == L"KeRaiseIrqlToDpcLevel") { out = Value::I(c.irql, TInt(1, false)); c.irql = 2; return true; }
    if (n == L"KeLowerIrql") { u8 nw = (u8)A(0); if (nw > c.irql) Bug(c, 0xA, 0, nw, 0, c.rip(), L"KeLowerIrql a un IRQL MAYOR que el actual.", L"Pasa el IRQL anterior que devolvió KeRaiseIrql."); kstep(c, 0, L"KeLowerIrql(" + std::to_wstring(nw) + L")"); c.irql = nw; out = Value::I(0, TVoid()); return true; }
    if (n == L"KeInitializeSpinLock") { WriteU(c, A(0), 0, 8); out = Value::I(0, TVoid()); return true; }
    if (n == L"KeAcquireSpinLock") {
        u64 l = A(0); if (ReadU(c, l, 8)) { HangThrow h; h.msg = L"Deadlock: el spinlock " + addrw(l) + L" ya está adquirido y se intenta adquirir otra vez en el mismo hilo (gira para siempre a DISPATCH_LEVEL)."; throw h; }
        WriteU(c, l, 1, 8); if (a.size() > 1) WriteU(c, a[1].v, c.irql, 1); c.irql = 2; kstep(c, 0, L"KeAcquireSpinLock", L"IRQL → DISPATCH_LEVEL (2): a partir de aquí no se puede tocar memoria paginada ni esperar."); out = Value::I(0, TVoid()); return true;
    }
    if (n == L"KeReleaseSpinLock") { u64 l = A(0); if (!ReadU(c, l, 8)) Warn(c, L"KeReleaseSpinLock de un spinlock que no estaba adquirido"); WriteU(c, l, 0, 8); c.irql = (u8)(a.size() > 1 ? a[1].v : 0); out = Value::I(0, TVoid()); return true; }
    if (n == L"ExInitializeFastMutex") { u64 m = A(0); WriteU(c, m, 1, 4); out = Value::I(0, TVoid()); return true; }
    if (n == L"ExAcquireFastMutex") { u64 m = A(0); if ((i32)ReadU(c, m, 4) <= 0) { HangThrow h; h.msg = L"Deadlock: el FAST_MUTEX " + addrw(m) + L" ya está adquirido (los FAST_MUTEX no son recursivos)."; throw h; } WriteU(c, m, 0, 4); c.irql = std::max<u8>(c.irql, 1); out = Value::I(0, TVoid()); return true; }
    if (n == L"ExReleaseFastMutex") { u64 m = A(0); WriteU(c, m, 1, 4); c.irql = 0; out = Value::I(0, TVoid()); return true; }
    if (n == L"KeInitializeEvent") { u64 e = A(0); WriteU(c, e, a.size() > 1 ? a[1].v : 0, 1); WriteU(c, e + 4, a.size() > 2 ? a[2].v : 0, 4); WriteU(c, e + 8, e + 8, 8); WriteU(c, e + 16, e + 8, 8); out = Value::I(0, TVoid()); return true; }
    if (n == L"KeSetEvent") { u64 e = A(0); u64 prev = ReadU(c, e + 4, 4); WriteU(c, e + 4, 1, 4); out = Value::I(prev, tI()); return true; }
    if (n == L"KeClearEvent" || n == L"KeResetEvent") { WriteU(c, A(0) + 4, 0, 4); out = Value::I(0, tI()); return true; }
    if (n == L"KeWaitForSingleObject") {
        u64 o = A(0); if (c.irql >= 2) Bug(c, 0xA, o, c.irql, 0, c.rip(), L"Espera (KeWaitForSingleObject) a IRQL ≥ DISPATCH_LEVEL.", L"Solo se puede esperar con timeout distinto de 0 a IRQL ≤ APC_LEVEL.");
        if (!ReadU(c, o + 4, 4) && !(a.size() > 4 && a[4].v)) { HangThrow h; h.msg = L"KeWaitForSingleObject espera un objeto que nadie va a señalizar: el hilo queda bloqueado para siempre."; throw h; }
        out = st(a.size() > 4 && a[4].v && !ReadU(c, o + 4, 4) ? 0x102 : 0); return true;
    }
    if (n == L"KeDelayExecutionThread") { out = st(0); return true; }
    if (n == L"KeStallExecutionProcessor") { out = Value::I(0, TVoid()); return true; }
    if (n == L"KeQuerySystemTime" || n == L"KeQuerySystemTimePrecise") { WriteU(c, A(0), 0x01DB5A3C00000000ull + (u64)(w.clock * 10000000), 8); out = Value::I(0, TVoid()); return true; }
    if (n == L"KeQueryTickCount") { WriteU(c, A(0), 0x3A2F11 + (u64)w.clock, 8); out = Value::I(0, TVoid()); return true; }
    if (n == L"KeQueryInterruptTime") { out = Value::I(0x1A2B3C4D5Eull + (u64)(w.clock * 10000), TInt(8, false)); return true; }
    if (n == L"KeBugCheckEx" || n == L"KeBugCheck") {
        u32 code = (u32)A(0);
        Bug(c, code, a.size() > 1 ? a[1].v : 0, a.size() > 2 ? a[2].v : 0, a.size() > 3 ? a[3].v : 0, a.size() > 4 ? a[4].v : 0, L"El propio driver llamó a " + n + L": pantallazo azul provocado a propósito.", L"Solo se usa ante corrupciones irrecuperables.");
    }
    if (n == L"__debugbreak" || n == L"DbgBreakPoint" || n == L"KdBreakPoint") {
        Bug(c, 0x1E, 0x80000003, c.rip(), 0, 0, L"Punto de ruptura (int 3) en el kernel SIN depurador de kernel conectado: la excepción STATUS_BREAKPOINT no la maneja nadie.", L"Conecta WinDbg (bcdedit /debug on) o quita el __debugbreak/DbgBreakPoint.");
    }
    if (n == L"ExRaiseStatus" || n == L"RtlRaiseStatus") raiseK(c, (u32)A(0), n + L"(" + NtStatusText((u32)A(0)) + L")", L"Captura la excepción con __try/__except.");
    if (n == L"GetExceptionCode" || n == L"_exception_code") { out = Value::I(c.excCode, BuiltinType(L"NTSTATUS")); return true; }
    if (n == L"PAGED_CODE") { if (c.irql > 1) Warn(c, L"PAGED_CODE() a IRQL " + std::to_wstring(c.irql) + L": en una compilación de depuración esto es un ASSERT que falla", L"El código paginable solo puede ejecutarse a IRQL ≤ APC_LEVEL."); out = Value::I(0, TVoid()); return true; }
    if (n == L"SeSinglePrivilegeCheck") {
        u64 luid = A(0); bool ok = c.proc && c.proc->tok.privEnabled((int)(luid & 0xFFFFFFFF));
        kstep(c, ok ? 1 : 2, L"SeSinglePrivilegeCheck(" + PrivName((int)(luid & 0xFFFFFFFF)) + L") → " + (ok ? L"TRUE" : L"FALSE"), L"Se comprueba el token del proceso llamante (" + (c.proc ? c.proc->name : std::wstring(L"?")) + L").");
        out = Value::I(ok ? 1 : 0, TInt(1, false)); return true;
    }
    if (n == L"RtlConvertLongToLuid") { out = Value::I(A(0), TInt(8, false)); return true; }
    if (n == L"IoGetDeviceObjectPointer" || n == L"IoCallDriver" || n == L"IofCallDriver" || n == L"IoAttachDeviceToDeviceStack" || n == L"IoSetCompletionRoutine" || n == L"IoSkipCurrentIrpStackLocation" || n == L"IoCopyCurrentIrpStackLocationToNext") {
        kstep(c, 2, n + L": comunicación entre drivers / pilas", L"Esta parte (drivers apilados, IoCallDriver a otro driver) está prevista para la versión 2 de DriverForge: aquí no se simula.");
        out = st(0xC00000BB); return true;
    }
    return false;
}

// ------------------------------------------------------------------ built-ins comunes (usuario y kernel)
bool CommonBuiltin(ExecCtx& c, const std::wstring& n, const Expr* call, std::vector<Value>& a, Value& out) {
    auto A = [&](size_t i) -> u64 { if (i >= a.size()) Err(c, n + L": faltan argumentos"); return a[i].v; };
    auto copy = [&](u64 d, u64 s, u64 len) {
        if (len > 0x10000000) { if (c.kernel) Bug(c, 0x50, d + len, 1, c.rip(), 2, n + L" con longitud " + hexw(len) + L" (¿un entero negativo convertido a tamaño?) recorre memoria hasta tocar una página no mapeada.", L"Valida la longitud antes de copiar."); }
        std::vector<u8> buf(std::min<u64>(len, 0x1000000)); MemRead(c, s, buf.data(), buf.size()); MemWrite(c, d, buf.data(), buf.size());
    };
    if (n == L"RtlZeroMemory" || n == L"ZeroMemory" || n == L"RtlSecureZeroMemory" || n == L"SecureZeroMemory") { u64 d = A(0), l = A(1); std::vector<u8> z(std::min<u64>(l, 0x1000000), 0); MemWrite(c, d, z.data(), z.size()); out = vp(d); return true; }
    if (n == L"memset" || n == L"RtlFillMemory" || n == L"FillMemory") {
        u64 d = A(0), l, v; if (n == L"memset") { v = A(1); l = A(2); } else { l = A(1); v = A(2); }
        std::vector<u8> z(std::min<u64>(l, 0x1000000), (u8)v); MemWrite(c, d, z.data(), z.size()); out = vp(d); return true;
    }
    if (n == L"memcpy" || n == L"RtlCopyMemory" || n == L"CopyMemory" || n == L"memmove" || n == L"RtlMoveMemory" || n == L"MoveMemory") { copy(A(0), A(1), A(2)); out = vp(A(0)); return true; }
    if (n == L"memcmp" || n == L"RtlCompareMemory" || n == L"RtlEqualMemory") {
        u64 x = A(0), y = A(1), l = A(2); u64 i = 0; int r = 0;
        for (; i < l; i++) { u8 p = (u8)ReadU(c, x + i, 1), q = (u8)ReadU(c, y + i, 1); if (p != q) { r = p < q ? -1 : 1; break; } }
        if (n == L"RtlCompareMemory") out = Value::I(i, TInt(8, false)); else if (n == L"RtlEqualMemory") out = Value::I(r == 0, tI()); else out = Value::I((u64)(i64)r, tI());
        return true;
    }
    if (n == L"strlen" || n == L"lstrlenA") { out = Value::I(ReadAStrChecked(c, A(0), 1 << 20).size(), TInt(8, false)); return true; }
    if (n == L"wcslen" || n == L"lstrlenW") { u64 k = 0; while (ReadU(c, A(0) + k * 2, 2)) k++; out = Value::I(k, TInt(8, false)); return true; }
    if (n == L"strcpy" || n == L"wcscpy" || n == L"lstrcpyA" || n == L"lstrcpyW" || n == L"strcat" || n == L"wcscat") {
        int cs = (n[0] == L'w' || n.back() == L'W') ? 2 : 1; u64 d = A(0), s = A(1);
        if (c.kernel) Warn(c, n + L" en un driver: no comprueba el tamaño del destino", L"Usa RtlStringCbCopyW/RtlStringCbCatW (ntstrsafe.h).");
        u64 start = 0; if (n.find(L"cat") != std::wstring::npos) while (ReadU(c, d + start * cs, cs)) start++;
        u64 i = 0; for (;; i++) { u64 ch = ReadU(c, s + i * cs, cs); WriteU(c, d + (start + i) * cs, ch, cs); if (!ch) break; }
        out = vp(d); return true;
    }
    if (n == L"strncpy" || n == L"wcsncpy") { int cs = n[0] == L'w' ? 2 : 1; u64 d = A(0), s = A(1), l = A(2); bool end = false; for (u64 i = 0; i < l; i++) { u64 ch = end ? 0 : ReadU(c, s + i * cs, cs); if (!ch) end = true; WriteU(c, d + i * cs, ch, cs); } out = vp(d); return true; }
    if (n == L"strcmp" || n == L"wcscmp" || n == L"_stricmp" || n == L"_wcsicmp" || n == L"lstrcmpW" || n == L"lstrcmpiW" || n == L"strncmp" || n == L"wcsncmp") {
        int cs = (n.find(L"wcs") != std::wstring::npos || n.back() == L'W') ? 2 : 1; bool ci = n.find(L"i") != std::wstring::npos && n != L"strncmp" && n != L"wcsncmp"; u64 lim = n.find(L"ncmp") != std::wstring::npos ? A(2) : ~0ull;
        int r = 0; for (u64 i = 0; i < lim; i++) { u64 p = ReadU(c, A(0) + i * cs, cs), q = ReadU(c, A(1) + i * cs, cs); if (ci) { p = towlower((wint_t)p); q = towlower((wint_t)q); } if (p != q) { r = p < q ? -1 : 1; break; } if (!p) break; }
        out = Value::I((u64)(i64)r, tI()); return true;
    }
    if (n == L"NT_SUCCESS") { out = Value::I((i32)A(0) >= 0 ? 1 : 0, tI()); return true; }
    if (n == L"NT_ERROR") { out = Value::I(((u32)A(0) >> 30) == 3 ? 1 : 0, tI()); return true; }
    if (n == L"NT_WARNING") { out = Value::I(((u32)A(0) >> 30) == 2 ? 1 : 0, tI()); return true; }
    if (n == L"NT_INFORMATION") { out = Value::I(((u32)A(0) >> 30) == 1 ? 1 : 0, tI()); return true; }
    if (n == L"CTL_CODE") { out = Value::I((A(0) << 16) | (A(3) << 14) | (A(1) << 2) | A(2), TInt(4, false)); return true; }
    if (n == L"DEVICE_TYPE_FROM_CTL_CODE") { out = Value::I((A(0) >> 16) & 0xFFFF, TInt(4, false)); return true; }
    if (n == L"METHOD_FROM_CTL_CODE") { out = Value::I(A(0) & 3, TInt(4, false)); return true; }
    if (n == L"UNREFERENCED_PARAMETER" || n == L"UNUSED" || n == L"DBG_UNREFERENCED_PARAMETER" || n == L"DBG_UNREFERENCED_LOCAL_VARIABLE") { out = Value::I(0, TVoid()); return true; }
    if (n == L"ASSERT" || n == L"NT_ASSERT" || n == L"assert" || n == L"NT_VERIFY") {
        if (!A(0)) Warn(c, L"ASSERT(" + (call && call->a.size() > 1 ? ExprText(call->a[1].get()) : std::wstring(L"…")) + L") FALLA", L"En una compilación de depuración con depurador conectado se detiene aquí; en release el ASSERT desaparece y el error sigue adelante.");
        out = Value::I(A(0) != 0, tI()); return true;
    }
    if (n == L"RTL_CONSTANT_STRING") {
        const Expr* lit = call && call->a.size() > 1 ? call->a[1].get() : nullptr;
        if (!lit || lit->k != EK::Str) Err(c, L"RTL_CONSTANT_STRING necesita un literal de cadena (L\"...\")");
        u64 bytes = lit->str.size() * (lit->wide ? 2 : 1);
        Value v; v.t = TKObj(L"UNICODE_STRING"); v.agg = std::make_shared<Agg>();
        v.agg->push_back({ L"Length", Value::I(bytes, TInt(2, false)) }); v.agg->push_back({ L"MaximumLength", Value::I(bytes + (lit->wide ? 2 : 1), TInt(2, false)) });
        v.agg->push_back({ L"Buffer", vp(StringLiteral(c, lit)) });
        out = v; return true;
    }
    if (n == L"ARRAYSIZE" || n == L"RTL_NUMBER_OF" || n == L"_countof") {
        const Expr* x = call->a[1].get(); LVal l = EvalL(c, x);
        if (!l.t || l.t->k != Type::Array) Err(c, n + L" necesita un array, no un puntero");
        out = Value::I(l.t->count, TInt(8, false)); return true;
    }
    if (n == L"min" || n == L"max" || n == L"MIN" || n == L"MAX") { i64 x = (i64)A(0), y = (i64)A(1); out = Value::I((u64)((n == L"min" || n == L"MIN") ? std::min(x, y) : std::max(x, y)), a[0].t); return true; }
    if (n == L"InterlockedIncrement" || n == L"InterlockedDecrement" || n == L"InterlockedIncrement64" || n == L"InterlockedDecrement64") {
        int sz = n.find(L"64") != std::wstring::npos ? 8 : 4; u64 p = A(0); u64 v = ReadU(c, p, sz) + (n.find(L"Incr") != std::wstring::npos ? 1 : (u64)-1);
        WriteU(c, p, v, sz); out = Convert(Value::I(v), TInt(sz, true)); return true;
    }
    if (n == L"InterlockedExchange" || n == L"InterlockedExchangePointer") { int sz = n.find(L"Pointer") != std::wstring::npos ? 8 : 4; u64 p = A(0); u64 old = ReadU(c, p, sz); WriteU(c, p, A(1), sz); out = Value::I(old, TInt(sz, true)); return true; }
    if (n == L"InterlockedCompareExchange" || n == L"InterlockedCompareExchangePointer") { int sz = n.find(L"Pointer") != std::wstring::npos ? 8 : 4; u64 p = A(0); u64 old = ReadU(c, p, sz); if (old == (sz == 4 ? (u64)(u32)A(2) : A(2))) WriteU(c, p, A(1), sz); out = Value::I(old, TInt(sz, true)); return true; }
    if (n == L"InterlockedAdd" || n == L"InterlockedExchangeAdd") { u64 p = A(0); u64 old = ReadU(c, p, 4); WriteU(c, p, old + A(1), 4); out = Value::I(n == L"InterlockedAdd" ? old + A(1) : old, tI()); return true; }
    return false;
}

bool CallBuiltin(ExecCtx& c, const std::wstring& n, const Expr* call, std::vector<Value>& a, Value& out) {
    if (CommonBuiltin(c, n, call, a, out)) return true;
    return c.kernel ? KernelBuiltin(c, n, call, a, out) : UserBuiltin(c, n, call, a, out);
}

int ApiKind(const std::wstring& n) {
    static const std::set<std::wstring> user = { L"CreateFileW", L"CreateFileA", L"CreateFile", L"DeviceIoControl", L"ReadFile", L"WriteFile", L"CloseHandle", L"GetLastError", L"SetLastError",
        L"printf", L"wprintf", L"puts", L"_putws", L"_tprintf", L"MessageBoxW", L"MessageBoxA", L"MessageBox", L"Sleep", L"VirtualAlloc", L"VirtualFree", L"VirtualProtect", L"OpenProcess",
        L"LoadLibraryW", L"LoadLibraryA", L"GetProcAddress", L"CreateThread", L"WaitForSingleObject", L"GetCurrentProcessId", L"GetCurrentThreadId", L"GetCurrentProcess", L"ExitProcess",
        L"HeapAlloc", L"HeapFree", L"GetProcessHeap", L"malloc", L"calloc", L"free", L"realloc", L"OpenSCManagerW", L"CreateServiceW", L"StartServiceW", L"ControlService", L"DeleteService",
        L"CloseServiceHandle", L"OpenServiceW", L"FormatMessageW", L"FormatMessageA", L"GetModuleHandleW", L"CreateEventW", L"SetEvent", L"GetOverlappedResult", L"CancelIo", L"QueryDosDeviceW",
        L"DefineDosDeviceW", L"OpenProcessToken", L"GetTokenInformation", L"AdjustTokenPrivileges", L"LookupPrivilegeValueW", L"IsUserAnAdmin", L"sprintf", L"sprintf_s", L"swprintf_s", L"wsprintfW",
        L"scanf", L"getchar", L"system", L"exit", L"fopen", L"fclose", L"fgets", L"NtDeviceIoControlFile", L"NtCreateFile", L"DuplicateHandle", L"GetFileType", L"FlushFileBuffers", L"lstrcpyW" };
    if (user.count(n)) return 2;
    static const wchar_t* kpre[] = { L"Io", L"Ke", L"Ex", L"Ps", L"Ob", L"Mm", L"Zw", L"Se", L"Fs", L"Flt", L"Wdf", L"Dbg", L"Kd", L"Po", L"Cm", L"Wmi", L"Hal", L"Rtl" };
    for (auto p : kpre) if (n.size() > wcslen(p) + 1 && n.compare(0, wcslen(p), p) == 0 && iswupper(n[wcslen(p)])) return 1;
    return 0;
}

// ======================================================================= ejecución de código del driver
std::shared_ptr<Unit> ParseDriver(World& w, Drv& d) {
    d.unit = ParseUnit(d.source, false, w.shared.get(), true);
    return d.unit;
}
static ExecCtx makeKernelCtx(World& w, Drv& d, Proc& p, bool systemThread) {
    ExecCtx c(w); c.drv = &d; c.proc = &p; c.kernel = true; c.unit = d.unit.get(); c.globals = &d.globals; c.doc = L"drv:" + d.name;
    c.stackLow = p.kstackBase; c.sp = p.kstackTop - 0x1D0 - 0x600; c.systemThread = systemThread;
    return c;
}
bool KernelCall(World& w, Drv& d, Proc& p, const std::wstring& fn, std::vector<Value> args, Value& ret, bool systemThread, std::wstring* error) {
    ExecCtx c = makeKernelCtx(w, d, p, systemThread);
    auto f = d.unit->func(fn); if (!f) { if (error) *error = L"No existe " + fn; return false; }
    try { ret = CallFunc(c, *f, args); }
    catch (BugCheckThrow&) { if (error) *error = L"BSOD"; return false; }
    catch (RtError& e) { auto& s = w.step(3, L"Driver", L"Error en el código del driver (línea " + std::to_wstring(e.line) + L")", e.msg); s.doc = c.doc; s.line = e.line; s.fixText = e.fix; if (error) *error = e.msg; return false; }
    catch (HangThrow& h) { auto& s = w.step(3, L"Driver", L"El hilo del kernel se queda bloqueado", h.msg); s.doc = c.doc; s.line = c.line; if (error) *error = h.msg; return false; }
    catch (SehRaise& r) {
        try { Bug(c, systemThread ? 0x7E : 0x3B, r.status, c.rip(), 0, 0, L"Excepción " + NtStatusText(r.status) + L" no manejada: " + r.msg, L"Envuelve el código que puede fallar en __try/__except."); } catch (BugCheckThrow&) {}
        if (error) *error = L"BSOD"; return false;
    }
    catch (ReturnEx& r) { ret = r.v; }
    if (c.irql != 0 && !w.bsod.active) {
        try { Bug(c, systemThread ? 0xC4 : 0x4A, c.irql, c.rip(), 0, 0, L"La rutina " + fn + L" devolvió con el IRQL elevado (" + std::to_wstring(c.irql) + L"): se olvidó KeReleaseSpinLock/KeLowerIrql.", L"Libera cada spinlock y baja el IRQL antes de volver."); } catch (BugCheckThrow&) {}
        return false;
    }
    return true;
}

static u64 imageCursor = 0xFFFFF8062A400000ull;
bool World::loadDriver(Drv& d) {
    World& w = *this;
    beginOp(L"sc start " + d.name, L"drv:" + d.name, 0);
    if (bsod.active) { step(3, L"Kernel", L"El sistema está en pantallazo azul", L"Reinicia la simulación."); endOp(0, L"BSOD", true); return false; }
    if (d.loaded) { step(3, L"SCM", L"StartService → ERROR_SERVICE_ALREADY_RUNNING (1056)", L"El driver ya está cargado. Descárgalo (sc stop) para recargar el código nuevo."); endOp(1056, L"Ya en ejecución", true); return false; }
    auto u = ParseDriver(w, d);
    for (auto& dg : u->diags) if (dg.sev == 2) {
        auto& s = step(3, L"Compilador", L"Error de compilación en la línea " + std::to_wstring(dg.line), dg.msg); s.doc = L"drv:" + d.name; s.line = dg.line; s.fixText = dg.fix;
    }
    if (u->hasErrors()) { endOp(0, L"No compila", true); return false; }
    auto entry = u->func(L"DriverEntry");
    if (!entry) { auto& s = step(3, L"Enlazador", L"Falta DriverEntry", L"El enlazador usa /ENTRY:DriverEntry: sin esa función no hay punto de entrada."); s.fixText = L"NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath) { … return STATUS_SUCCESS; }"; endOp(0, L"Sin DriverEntry", true); return false; }
    auto sys = system();
    step(0, L"Usuario", L"sc.exe start " + d.name, L"El Service Control Manager (services.exe) recibe la orden de iniciar el servicio de tipo kernel (Type=1, Start=3 demanda).");
    step(0, L"SCM", L"NtLoadDriver(\"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\" + d.name + L"\")", L"Requiere SeLoadDriverPrivilege (services.exe lo tiene). El kernel lee ImagePath de la clave del servicio.");
    step(1, L"Code Integrity", L"ci.dll valida la firma de " + d.fileName, L"Firmado con el certificado de pruebas de DriverForge; se acepta porque el arranque tiene TESTSIGNING activado (Secure Boot desactivado). Sin testsigning: STATUS_INVALID_IMAGE_HASH (577).");
    // imagen
    d.imageBase = imageCursor + (u64)(rnd() % 0x40) * 0x10000; imageCursor = d.imageBase + 0x100000;
    u64 textSize = 0x1000 + ((u64)u->funcs.size() * 0x120 + 0xFFF) / 0x1000 * 0x1000;
    d.imageSize = 0x1000 + textSize + 0x2000 + 0x2000 + 0x1000;
    alloc(0x1000, L"cabecera PE", d.name, false, 4, 0, d.imageBase);
    alloc(textSize, L".text", d.name, false, 4, 0, d.imageBase + 0x1000);
    u64 rdata = d.imageBase + 0x1000 + textSize; alloc(0x2000, L".rdata", d.name, false, 4, 0, rdata); d.rdataNext = rdata + 0x100;
    u64 data = rdata + 0x2000; alloc(0x2000, L".data", d.name, false, 4, 0, data); d.dataBase = d.dataNext = data;
    d.funcAddr.clear(); int i = 0; for (auto& f : u->funcs) d.funcAddr[f->name] = d.imageBase + 0x1010 + (u64)i++ * 0x120;
    d.globals = Scope(); d.literals.clear(); d.statics.clear(); d.createdInEntry.clear(); d.pool.clear(); d.runtimeDiags.clear(); d.zombie = false; d.unloadPending = false;
    step(1, L"Memoria", L"MmLoadSystemImage: " + d.fileName + L" mapeado en " + addrw(d.imageBase), L"Tamaño " + hexw(d.imageSize) + L"; secciones .text (" + addrw(d.imageBase + 0x1000) + L"), .rdata, .data. Se resuelven las importaciones de ntoskrnl.exe.");
    // objetos
    std::wstring dn = L"\\Driver\\" + d.name;
    if (auto old = nsDir(L"\\Driver")) if (nsChild(old, d.name)) nsRemove(dn);
    d.driverObject = newKernelObject(L"DRIVER_OBJECT", L"Driver", dn, 0x76697244 /*Driv*/, d.name, 0, 0x50);
    u64 dobj = d.driverObject; d.ext = dobj + 0x150; newObj(L"DRIVER_EXTENSION", d.ext, L"DRIVER_EXTENSION de " + d.name);
    { u32 s2; nsInsert(dn, L"Driver", dobj, s2, L"I/O manager"); }
    d.ldr = poolAlloc(0xA0, 0x644C6D4D, L"Sistema"); newObj(L"KLDR_DATA_TABLE_ENTRY", d.ldr, d.fileName);
    fset(d.ldr, L"DllBase", d.imageBase); fset(d.ldr, L"EntryPoint", d.funcAddr[L"DriverEntry"]); fset(d.ldr, L"SizeOfImage", d.imageSize);
    writeUStrAt(faddr(d.ldr, L"FullDllName"), L"\\??\\C:\\DriverForge\\out\\" + d.fileName, L"Sistema"); writeUStrAt(faddr(d.ldr, L"BaseDllName"), d.fileName, L"Sistema");
    fset(d.ldr, L"LoadCount", 1); fset(d.ldr, L"SignatureLevel", 0x4); fset(d.ldr, L"SignatureType", 1); fset(d.ldr, L"Flags", 0x49104000); fset(d.ldr, L"TimeDateStamp", 0x67A3C1F0 + rnd() % 1000); fset(d.ldr, L"CheckSum", 0x1A3F2 + rnd() % 0x8000);
    fset(d.ldr, L"SizeOfImageNotRounded", d.imageSize - 0x200);
    fset(dobj, L"DriverStart", d.imageBase); fset(dobj, L"DriverSize", d.imageSize); fset(dobj, L"DriverSection", d.ldr); fset(dobj, L"DriverExtension", d.ext);
    writeUStrAt(faddr(dobj, L"DriverName"), dn, L"I/O manager");
    u64 hw = poolAlloc(0x10, 0x6D4E624F, L"Sistema"); writeUStrAt(hw, L"\\REGISTRY\\MACHINE\\HARDWARE\\DESCRIPTION\\SYSTEM", L"Sistema"); fset(dobj, L"HardwareDatabase", hw);
    fset(dobj, L"DriverInit", d.funcAddr[L"DriverEntry"]); fset(dobj, L"Flags", 0x2);
    for (int k = 0; k < 28; k++) { u64 inv = irpMjInvalid(); write(faddr(dobj, L"MajorFunction") + k * 8, &inv, 8); }
    fset(d.ext, L"DriverObject", dobj); writeUStrAt(faddr(d.ext, L"ServiceKeyName"), d.name, L"I/O manager"); fset(d.ext, L"Count", 1);
    d.regPath = poolAlloc(0x10, 0x6D4E624F, L"I/O manager"); newObj(L"UNICODE_STRING", d.regPath, L"RegistryPath");
    writeUStrAt(d.regPath, L"\\REGISTRY\\MACHINE\\SYSTEM\\ControlSet001\\Services\\" + d.name, L"I/O manager");
    Obj& dob = *obj(dobj); dob.ownerDriver = d.name; dob.label = dn;
    step(1, L"I/O Manager", L"IopLoadDriver crea el DRIVER_OBJECT " + dn, L"DRIVER_OBJECT en " + addrw(dobj) + L". Las 28 entradas de MajorFunction apuntan a nt!IopInvalidDeviceRequest hasta que el driver las rellene.", 0, dobj);
    step(0, L"I/O Manager", L"Llamada a DriverEntry(DriverObject, RegistryPath) en un hilo del sistema (proceso System, PID 4) a PASSIVE_LEVEL", L"RegistryPath = \\REGISTRY\\MACHINE\\SYSTEM\\ControlSet001\\Services\\" + d.name, dobj, d.funcAddr[L"DriverEntry"]);
    // ejecutar
    ExecCtx c = makeKernelCtx(w, d, *sys, true);
    Value ret;
    bool ok = true; std::wstring err;
    try { InitGlobals(c); } catch (RtError& e) { auto& s = step(3, L"Driver", L"Error al inicializar variables globales", e.msg); s.line = e.line; s.doc = c.doc; ok = false; } catch (BugCheckThrow&) { ok = false; }
    std::vector<Value> args; { Value a1; a1.t = BuiltinType(L"PDRIVER_OBJECT"); a1.v = dobj; Value a2; a2.t = BuiltinType(L"PUNICODE_STRING"); a2.v = d.regPath; args = { a1, a2 }; }
    if (ok) ok = KernelCall(w, d, *sys, L"DriverEntry", args, ret, true, &err);
    if (!ok) {
        d.failed = true;
        if (bsod.active) { endOp(0, L"BSOD durante DriverEntry", true); return false; }
        step(3, L"SCM", L"StartService falla: el driver no llegó a cargarse", err);
        nsRemove(dn); if (obj(dobj)) obj(dobj)->dead = true;
        endOp(0, L"Error", true); return false;
    }
    u32 status = (u32)ret.v; d.lastEntryStatus = status;
    if ((i32)status < 0) {
        auto& s = step(3, L"I/O Manager", L"DriverEntry devolvió " + NtStatusText(status), L"El I/O manager descarga la imagen SIN llamar a DriverUnload. sc start mostrará el error Win32 " + std::to_wstring(NtStatusToWin32(status)) + L": " + Win32ErrorText(NtStatusToWin32(status)));
        s.to = dobj;
        u64 dev = fget(dobj, L"DeviceObject");
        if (dev) { auto& s2 = step(2, L"I/O Manager", L"Quedan DEVICE_OBJECTs creados por DriverEntry", L"En la ruta de error hay que deshacer lo hecho: IoDeleteSymbolicLink + IoDeleteDevice antes de devolver el error. Si no, el nombre queda ocupado y la siguiente carga falla con STATUS_OBJECT_NAME_COLLISION."); s2.to = dev; }
        nsRemove(dn); obj(dobj)->dead = true; d.failed = true;
        for (auto& r : mem) if (r.second.owner == d.name && (r.second.kind == L".text" || r.second.kind == L".data" || r.second.kind == L".rdata" || r.second.kind == L"cabecera PE")) r.second.freed = true;
        endOp(status, NtStatusText(status), true); return false;
    }
    // éxito
    for (u64 dev : d.createdInEntry) if (Obj* o = obj(dev); o && !o->dead) { u64 f = fget(dev, L"Flags"); if (f & 0x80) { fset(dev, L"Flags", f & ~0x80ull); } }
    if (!d.createdInEntry.empty()) step(1, L"I/O Manager", L"Se limpia DO_DEVICE_INITIALIZING en los dispositivos creados durante DriverEntry", L"A partir de ahora aceptan aperturas (CreateFile).");
    fset(dobj, L"Flags", fget(dobj, L"Flags") | 0x10);
    d.loaded = true; d.failed = false;
    step(1, L"SCM", L"Servicio " + d.name + L" en estado RUNNING", L"DriverEntry devolvió " + NtStatusText(status) + L".", 0, dobj);
    // comprobaciones posteriores
    if (fget(dobj, L"DriverUnload") == 0) { auto& s = step(2, L"Análisis", L"DriverUnload = NULL: el driver NO se podrá descargar", L"sc stop fallará con ERROR_INVALID_SERVICE_CONTROL (1052) y habrá que reiniciar para cargar una versión nueva."); s.fixText = L"DriverObject->DriverUnload = MiUnload;"; s.to = dobj; }
    u64 dev = fget(dobj, L"DeviceObject");
    if (!dev) step(2, L"Análisis", L"El driver no ha creado ningún DEVICE_OBJECT", L"Sin dispositivo no hay nada que abrir con CreateFile: las aplicaciones no pueden comunicarse con él.").fixText = L"IoCreateDevice(DriverObject, 0, &devName, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &deviceObject);";
    else {
        u64 create = 0; read(faddr(dobj, L"MajorFunction"), &create, 8);
        if (create == irpMjInvalid()) { auto& s = step(2, L"Análisis", L"MajorFunction[IRP_MJ_CREATE] no está asignada", L"Todo CreateFile contra los dispositivos del driver fallará con ERROR_INVALID_FUNCTION (1): nt!IopInvalidDeviceRequest completa el IRP con STATUS_INVALID_DEVICE_REQUEST."); s.fixText = L"DriverObject->MajorFunction[IRP_MJ_CREATE] = MiCreateClose;"; s.to = dobj; }
        bool linked = false; std::function<void(std::shared_ptr<NsNode>)> scan = [&](std::shared_ptr<NsNode> n) { for (auto& k : n->kids) { if (k.second->type == L"SymbolicLink" && k.second->createdBy == d.name) linked = true; if (k.second->type == L"Directory") scan(k.second); } };
        scan(root);
        if (!linked) step(0, L"Análisis", L"El driver no crea enlace simbólico", L"Desde modo usuario solo se podrá abrir con la ruta \\\\.\\GLOBALROOT\\Device\\Nombre.");
    }
    endOp(status, NtStatusText(status), false);
    return true;
}

static void finishUnload(World& w, Drv& d) {
    auto sys = w.system();
    u64 dobj = d.driverObject;
    u64 unload = w.fget(dobj, L"DriverUnload");
    w.step(0, L"I/O Manager", L"Llamada a DriverUnload(DriverObject) en un hilo del sistema", L"", dobj, unload);
    Value ret; Value a1; a1.t = BuiltinType(L"PDRIVER_OBJECT"); a1.v = dobj;
    std::wstring err;
    std::wstring fn = w.symbolize(unload); fn = fn.substr(fn.find(L'!') + 1);
    if (!d.unit->func(fn)) { w.step(3, L"I/O Manager", L"DriverUnload apunta a una dirección que no es una función del driver", w.describeAddr(unload)); return; }
    bool ok = KernelCall(w, d, *sys, fn, { a1 }, ret, true, &err);
    if (!ok) return;
    // fugas
    u64 dev = w.fget(dobj, L"DeviceObject");
    for (; dev; dev = w.fget(dev, L"NextDevice")) {
        Obj* o = w.obj(dev); if (!o || o->dead) break;
        auto& s = w.step(3, L"Análisis", L"FUGA: el DEVICE_OBJECT «" + (o->label.empty() ? addrw(dev) : o->label) + L"» sigue existiendo tras DriverUnload",
            L"La imagen del driver se descarga pero el dispositivo queda vivo y su MajorFunction apunta a código que ya no existe: abrirlo provocará un pantallazo (DRIVER_UNLOADED_WITHOUT_CANCELLING_PENDING_OPERATIONS) y el nombre queda ocupado."); s.to = dev;
        s.fixText = L"En DriverUnload: IoDeleteDevice(DriverObject->DeviceObject);";
        d.zombie = true;
    }
    std::function<void(std::shared_ptr<NsNode>)> scan = [&](std::shared_ptr<NsNode> n) {
        for (auto& k : n->kids) {
            if (k.second->type == L"SymbolicLink" && k.second->createdBy == d.name) {
                auto& s = w.step(2, L"Análisis", L"FUGA: el enlace simbólico " + k.second->path() + L" sigue en el namespace", L"La próxima carga fallará en IoCreateSymbolicLink con STATUS_OBJECT_NAME_COLLISION."); s.to = k.second->obj; s.fixText = L"En DriverUnload: IoDeleteSymbolicLink(&symLink);";
            }
            if (k.second->type == L"Directory") scan(k.second);
        }
    };
    scan(w.root);
    u64 leaked = 0; for (u64 p : d.pool) { auto it = w.mem.find(p); if (it != w.mem.end() && !it->second.freed) { leaked += it->second.size; auto& s = w.step(2, L"Análisis", L"FUGA de pool: " + std::to_wstring(it->second.size) + L" bytes en " + addrw(p) + L" (etiqueta '" + tagText(it->second.tag) + L"', línea " + std::to_wstring(it->second.allocLine) + L")", L"Con Driver Verifier esto es un pantallazo 0xC4 (0x62: driver descargado sin liberar su memoria)."); s.fixText = L"Libera con ExFreePoolWithTag antes de salir de DriverUnload."; } }
    w.nsRemove(L"\\Driver\\" + d.name);
    if (Obj* o = w.obj(dobj)) { o->dead = true; o->note = L"Driver descargado"; }
    for (auto& r : w.mem) if (r.second.owner == d.name && (r.second.kind == L".text" || r.second.kind == L".data" || r.second.kind == L".rdata" || r.second.kind == L"cabecera PE")) { r.second.freed = true; r.second.note = L"imagen descargada"; }
    d.loaded = false; d.unloadPending = false;
    w.step(d.zombie ? 2 : 1, L"SCM", L"Servicio " + d.name + L" en estado STOPPED", d.zombie ? L"Descargado con fugas." : L"Descargado limpiamente: ningún objeto ni memoria pendiente.");
}
bool World::unloadDriver(Drv& d, bool force) {
    (void)force;
    beginOp(L"sc stop " + d.name, L"drv:" + d.name, 0);
    if (bsod.active) { step(3, L"Kernel", L"El sistema está en pantallazo azul", L""); endOp(0, L"BSOD", true); return false; }
    if (!d.loaded) { step(3, L"SCM", L"ControlService → ERROR_SERVICE_NOT_ACTIVE (1062)", L"El driver no está cargado."); endOp(1062, L"No cargado", true); return false; }
    step(0, L"Usuario", L"sc.exe stop " + d.name, L"SERVICE_CONTROL_STOP → NtUnloadDriver.");
    u64 dobj = d.driverObject;
    if (fget(dobj, L"DriverUnload") == 0) {
        auto& s = step(3, L"I/O Manager", L"NtUnloadDriver → STATUS_INVALID_DEVICE_REQUEST", L"DriverObject->DriverUnload es NULL: el I/O manager no sabe cómo descargarlo. sc stop devuelve ERROR_INVALID_SERVICE_CONTROL (1052)."); s.fixText = L"DriverObject->DriverUnload = MiUnload; (en DriverEntry)"; s.to = dobj;
        s.fixes.push_back({ L"Forzar reinicio de la simulación", L"Equivale a reiniciar Windows: se pierde el estado.", [](World& ww) { ww.Reset(true); return true; } });
        endOp(1052, Win32ErrorText(1052), true); return false;
    }
    i64 refs = 0; for (u64 dev = fget(dobj, L"DeviceObject"); dev; dev = fget(dev, L"NextDevice")) { if (!obj(dev) || obj(dev)->dead) break; refs += (i32)fget(dev, L"ReferenceCount"); }
    if (refs > 0) {
        d.unloadPending = true;
        step(2, L"I/O Manager", L"Descarga PENDIENTE: hay " + std::to_wstring(refs) + L" handle(s) abiertos contra los dispositivos", L"El I/O manager marca la descarga y llamará a DriverUnload cuando se cierre el último handle. Mientras tanto el servicio queda en STOP_PENDING.");
        endOp(0, L"STOP_PENDING", false); return true;
    }
    finishUnload(*this, d);
    endOp(0, d.loaded ? L"Error" : L"Detenido", d.loaded);
    return !d.loaded;
}
void CompletePendingUnload(World& w, Drv& d) { if (d.unloadPending && d.loaded) { w.step(0, L"I/O Manager", L"Último handle cerrado: se completa la descarga pendiente de " + d.name); finishUnload(w, d); } }
}
