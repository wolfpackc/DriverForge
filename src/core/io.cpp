// DriverForge — I/O manager, API de usuario y ejecución de scripts de proceso
#include "io.h"
namespace df {

struct ExitProc { u32 code = 0; };
static Value vp(u64 a) { Value v; v.t = TPtr(TVoid()); v.v = a; return v; }
static Value bval(bool b) { return Value::I(b ? 1 : 0, TInt(4, true)); }
static const u64 kInvalidHandle = 0xFFFFFFFFFFFFFFFFull;

Drv* DriverOfDevice(World& w, u64 dev) {
    u64 dobj = w.fget(dev, L"DriverObject");
    for (auto& d : w.drvs) if (d->driverObject == dobj) return d.get();
    return nullptr;
}
static FlowStep& S(World& w, int kind, const std::wstring& layer, const std::wstring& title, const std::wstring& detail = L"", u64 from = 0, u64 to = 0) { return w.step(kind, layer, title, detail, from, to); }
static std::wstring mjName(int mj) { auto n = ConstName(L"IRP_MJ_", (u64)mj); return n.empty() ? L"IRP_MJ_" + std::to_wstring(mj) : n; }

// ------------------------------------------------------------------ IRP
static u64 newIrp(World& w, Proc& p, u64 dev, u64 fo, int mj) {
    int stackSize = std::max<int>(1, (int)(i8)w.fget(dev, L"StackSize"));
    u64 size = 0xD0 + (u64)stackSize * 0x48;
    u64 irp = w.poolAlloc(size, 0x20707249 /*Irp */, L"I/O manager");
    Obj& o = w.newObj(L"IRP", irp, mjName(mj));
    o.ownerPid = p.pid;
    u64 sl = irp + 0xD0 + (u64)(stackSize - 1) * 0x48;
    w.newObj(L"IO_STACK_LOCATION", sl, mjName(mj)).ownerPid = p.pid;
    w.fset(irp, L"Size", size); w.fset(irp, L"StackCount", stackSize); w.fset(irp, L"CurrentLocation", stackSize);
    w.fset(irp, L"Tail.Overlay.CurrentStackLocation", sl); w.fset(irp, L"Tail.Overlay.Thread", p.ethread); w.fset(irp, L"Tail.Overlay.OriginalFileObject", fo);
    w.fset(irp, L"RequestorMode", p.pid == 4 ? 0 : 1); w.fset(irp, L"AllocationProcessorNumber", w.rnd() % 4); w.fset(irp, L"ApcEnvironment", 0);
    w.fset(irp, L"IoStatus.Status", 0); w.fset(irp, L"UserIosb", p.stackTop ? p.stackTop - 0x300 : 0);
    // encadenar en ETHREAD.IrpList
    u64 head = w.faddr(p.ethread, L"IrpList"), le = irp + 0x20;
    w.write(le, &head, 8); w.write(le + 8, &head, 8); w.write(head, &le, 8); w.write(head + 8, &le, 8);
    u8 m = (u8)mj; w.write(sl, &m, 1);
    w.fset(sl, L"DeviceObject", dev); w.fset(sl, L"FileObject", fo);
    w.lastIrp = irp; w.lastStack = sl;
    w.setNote(irp, L"⏳ En curso: viaja hacia el driver");
    return irp;
}
static void freeIrp(World& w, Proc& p, u64 irp, bool completed) {
    if (!completed) { w.setNote(irp, L"✗ NUNCA completado: sigue en la IrpList del hilo"); return; }
    u64 head = w.faddr(p.ethread, L"IrpList"); w.write(head, &head, 8); w.write(head + 8, &head, 8);
    w.setNote(irp, L"✓ Completado y liberado (IoFreeIrp)");
    w.freeRegion(irp, L"IoFreeIrp tras la finalización");
}
static ExecCtx kctx(World& w, Drv& d, Proc& p) {
    ExecCtx c(w); c.drv = &d; c.proc = &p; c.kernel = true; c.unit = d.unit.get(); c.globals = &d.globals; c.doc = L"drv:" + d.name;
    c.stackLow = p.kstackBase; c.sp = p.kstackTop - 0x1D0 - 0xA00; c.systemThread = p.pid == 4;
    return c;
}
DispatchResult CallDispatch(World& w, Drv& d, Proc& p, u64 dev, u64 irp, int mj) {
    DispatchResult r;
    u64 dobj = w.fget(dev, L"DriverObject");
    u64 fn = 0; w.read(w.faddr(dobj, L"MajorFunction") + (u64)mj * 8, &fn, 8);
    S(w, 0, L"I/O Manager", L"DEVICE_OBJECT.DriverObject → DRIVER_OBJECT " + (w.obj(dobj) ? w.obj(dobj)->label : std::wstring()) + L": MajorFunction[" + mjName(mj) + L"] = " + (w.symbolize(fn).empty() ? addrw(fn) : w.symbolize(fn)),
      L"IoCallDriver no sabe nada del código del driver: sigue el puntero DriverObject del dispositivo y llama a la rutina registrada en la tabla de despacho para este tipo de IRP.", dev, dobj);
    if (!d.loaded || d.zombie) {
        ExecCtx c = kctx(w, d, p);
        try { Bug(c, 0xCE, fn, 8, fn, 0, L"Se envió " + mjName(mj) + L" a un dispositivo cuyo driver YA ESTÁ DESCARGADO: MajorFunction apunta a código que ya no existe (" + addrw(fn) + L").", L"En DriverUnload borra TODOS los dispositivos (IoDeleteDevice) y sus enlaces."); } catch (BugCheckThrow&) {}
        r.bsod = true; return r;
    }
    if (fn == w.irpMjInvalid()) {
        w.fset(irp, L"IoStatus.Status", 0xC0000010); w.fset(irp, L"IoStatus.Information", 0);
        bool benign = mj == 0x12 || mj == 0x2;
        auto& s = S(w, benign ? 0 : 3, L"I/O Manager", L"MajorFunction[" + mjName(mj) + L"] = nt!IopInvalidDeviceRequest", benign
            ? L"El driver no gestiona " + mjName(mj) + L": el kernel lo completa con STATUS_INVALID_DEVICE_REQUEST y el I/O manager ignora ese resultado al cerrar. Es habitual si no hay estado por apertura que limpiar."
            : L"El driver no registró ninguna rutina para " + mjName(mj) + L": el kernel completa el IRP con STATUS_INVALID_DEVICE_REQUEST (ERROR_INVALID_FUNCTION = 1).", dobj, irp);
        if (!benign) s.fixText = L"En DriverEntry: DriverObject->MajorFunction[" + mjName(mj) + L"] = MiRutina;";
        w.setNote(irp, L"completado");
        r.status = 0xC0000010; r.completions = 1; r.ok = true; return r;
    }
    ExecCtx c = kctx(w, d, p);
    const FuncDef* f = FuncAt(c, fn);
    if (!f) {
        try { Bug(c, 0x50, fn, 0x10, fn, 2, L"MajorFunction[" + mjName(mj) + L"] contiene " + addrw(fn) + L" (" + w.describeAddr(fn) + L"), que no es una función del driver: el procesador salta a memoria no ejecutable.", L"Asigna una rutina válida del driver."); } catch (BugCheckThrow&) {}
        r.bsod = true; return r;
    }
    auto& s0 = S(w, 0, L"I/O Manager", L"IoCallDriver → " + d.name + L"!" + f->name + L"(DeviceObject, Irp)", L"Se ejecuta en el contexto del hilo " + std::to_wstring(p.tid) + L" de " + p.name + L" (PreviousMode = UserMode), a PASSIVE_LEVEL.", irp, dev);
    s0.doc = c.doc; s0.line = f->line;
    Value a1; a1.t = BuiltinType(L"PDEVICE_OBJECT"); a1.v = dev; Value a2; a2.t = BuiltinType(L"PIRP"); a2.v = irp;
    Value ret;
    try { ret = CallFunc(c, *f, { a1, a2 }); }
    catch (BugCheckThrow&) { r.bsod = true; return r; }
    catch (RtError& e) { auto& s = S(w, 3, L"Driver", L"Error en el código del driver (línea " + std::to_wstring(e.line) + L")", e.msg); s.doc = c.doc; s.line = e.line; s.fixText = e.fix; r.codeError = true; return r; }
    catch (HangThrow& h) { auto& s = S(w, 3, L"Driver", L"El hilo queda bloqueado dentro del driver", h.msg); s.doc = c.doc; s.line = c.line; r.hung = true; return r; }
    catch (SehRaise& x) { try { Bug(c, 0x3B, x.status, c.rip(), 0, 0, L"Excepción " + NtStatusText(x.status) + L" no manejada en " + f->name + L": " + x.msg, L"Usa __try/__except alrededor del acceso."); } catch (BugCheckThrow&) {} r.bsod = true; return r; }
    if (c.irql != 0) { try { Bug(c, 0x4A, c.irql, c.rip(), 0, 0, L"IRQL_GT_ZERO_AT_SYSTEM_SERVICE: " + f->name + L" vuelve al sistema con IRQL " + std::to_wstring(c.irql) + L" (¿un spinlock sin liberar?).", L"Llama a KeReleaseSpinLock/KeLowerIrql en todas las rutas de salida."); } catch (BugCheckThrow&) {} r.bsod = true; return r; }
    r.status = (u32)ret.v; r.completions = c.completions; r.markedPending = c.markedPending; r.ok = true;
    u32 ios = (u32)w.fget(irp, L"IoStatus.Status");
    auto& sr = S(w, 0, L"Driver", f->name + L" devuelve " + NtStatusText(r.status), L"", dev, irp); sr.doc = c.doc; sr.line = f->endLine;
    if (r.status == 0x103) {
        r.pending = true;
        if (!r.markedPending) { auto& s = S(w, 2, L"Análisis", L"Devuelve STATUS_PENDING sin IoMarkIrpPending", L"Regla del I/O manager: si una rutina devuelve STATUS_PENDING debe haber llamado antes a IoMarkIrpPending(Irp)."); s.fixText = L"IoMarkIrpPending(Irp); … return STATUS_PENDING;"; }
        if (r.completions == 0) { auto& s = S(w, 3, L"I/O Manager", L"El IRP queda PENDIENTE y nadie lo completará", L"El handle es síncrono: el hilo de " + p.name + L" espera en FileObject->Event para siempre (el programa se cuelga). En un driver real se completaría desde una DPC, un hilo de trabajo o al cancelar."); s.to = irp; r.hung = true; }
    } else if (r.completions == 0) {
        auto& s = S(w, 3, L"Análisis", L"El driver devolvió " + NtStatusText(r.status) + L" SIN completar el IRP",
            L"Nadie llamó a IoCompleteRequest: el IRP nunca vuelve al I/O manager. El llamante recibe el código devuelto, pero los datos de salida no se copian y el IRP queda colgado en la IrpList del hilo: el proceso NO podrá terminar (se queda zombi al cerrar).", dev, irp);
        s.fixText = L"Irp->IoStatus.Status = status;\nIrp->IoStatus.Information = bytes;\nIoCompleteRequest(Irp, IO_NO_INCREMENT);\nreturn status;";
        s.doc = c.doc; s.line = f->endLine;
        p.exitHang = true;
    } else if (ios != r.status && r.status != 0x103) {
        auto& s = S(w, 2, L"Análisis", L"El valor devuelto (" + NtStatusText(r.status) + L") no coincide con Irp->IoStatus.Status (" + NtStatusText(ios) + L")", L"El llamante síncrono ve el valor de retorno; el que espera por evento ve IoStatus.Status. Deben ser iguales.");
        s.fixText = L"Usa una variable 'status' para ambas cosas: Irp->IoStatus.Status = status; … return status;";
    }
    return r;
}

// ------------------------------------------------------------------ handles
static u64 handleEntryAddr(World& w, Proc& p, u64 h) { u64 tc = w.fget(p.handleTable, L"TableCode") & ~7ull; return tc + (h / 4) * 0x10; }
static u64 insertHandle(World& w, Proc& p, u64 objBody, u32 granted) {
    u64 h = p.nextHandle; p.nextHandle += 4;
    Obj* o = w.obj(objBody); u64 hdr = o ? o->header : 0;
    HandleEntry e; e.obj = objBody; e.granted = granted; e.entryObj = handleEntryAddr(w, p, h);
    p.handles[h] = e;
    w.newObj(L"HANDLE_TABLE_ENTRY", e.entryObj, L"Handle " + hexw(h) + L" de " + p.name).ownerPid = p.pid;
    u64 low = ((hdr >> 4) << 20) | 1; w.write(e.entryObj, &low, 8); u32 ga = granted & 0x1FFFFFF; w.write(e.entryObj + 8, &ga, 4);
    if (hdr) { i64 hc = 0; w.read(hdr + 8, &hc, 8); hc++; w.write(hdr + 8, &hc, 8); i64 pc = 0; w.read(hdr, &pc, 8); pc++; w.write(hdr, &pc, 8); }
    return h;
}
static HandleEntry* getHandle(Proc& p, u64 h) { auto it = p.handles.find(h); return it == p.handles.end() ? nullptr : &it->second; }

// ------------------------------------------------------------------ CreateFile
static u32 setErr(World& w, Proc& p, u32 st) { u32 e = NtStatusToWin32(st); p.lastError = e; return e; }
static std::wstring accessText(u32 m) { return hexw(m, 8) + L" (" + AccessMaskText(m) + L")"; }

static u64 createFile(ExecCtx& c, const std::wstring& path, u32 access, u32 share, u32 disp, u32 flags) {
    World& w = c.w; Proc& p = *c.proc;
    std::wstring shown = path;
    S(w, 0, L"Usuario", L"CreateFileW(L\"" + shown + L"\", " + AccessMaskText(access) + L")", L"Compartir: " + hexw(share) + L"; disposición " + (ConstName(L"OPEN_", disp).empty() ? (ConstName(L"CREATE_", disp).empty() ? std::to_wstring(disp) : ConstName(L"CREATE_", disp)) : ConstName(L"OPEN_", disp)) + L"; flags " + hexw(flags), p.eprocess, 0);
    // --- ntdll: ruta Win32 → ruta NT
    std::wstring nt;
    if (startsw(path, L"\\\\.\\") || startsw(path, L"\\\\?\\")) nt = L"\\??\\" + path.substr(4);
    else if (startsw(path, L"\\??\\")) nt = path;
    else if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\') {
        S(w, 3, L"ntdll", L"Ruta UNC «" + path + L"»", L"\\\\servidor\\recurso va al redirector de red (MUP), que no forma parte de esta simulación.").fixText = L"Para un dispositivo: L\"\\\\\\\\.\\\\Nombre\"";
        setErr(w, p, 0xC00000BE); return kInvalidHandle;
    } else if (!path.empty() && path[0] == L'\\') {
        auto& s = S(w, 3, L"ntdll", L"RtlDosPathNameToNtPathName_U: «" + path + L"» → «\\??\\C:" + path + L"»",
            L"Una ruta que empieza por UNA sola barra es relativa a la RAÍZ DE LA UNIDAD ACTUAL (C:), no al Object Manager. Se buscaría el archivo C:" + path + L" en el disco → ERROR_PATH_NOT_FOUND (3).");
        s.fixText = startsw(path, L"\\Device\\") ? L"Usa L\"\\\\\\\\.\\\\GLOBALROOT" + std::wstring(L"\\\\Device\\\\") + path.substr(8) + L"\" o el enlace simbólico L\"\\\\\\\\.\\\\" + path.substr(8) + L"\"" : L"Para abrir un dispositivo usa L\"\\\\\\\\.\\\\Nombre\".";
        p.lastError = 3; return kInvalidHandle;
    } else {
        std::wstring hint = path.find(L':') != std::wstring::npos ? L"Es una ruta de disco: el sistema de archivos (NTFS) no se simula aquí." : L"Sin prefijo \\\\.\\ es un nombre de ARCHIVO relativo al directorio actual (C:\\Users\\alumno\\Desktop), no un dispositivo → ERROR_FILE_NOT_FOUND (2).";
        auto& s = S(w, 3, L"ntdll", L"«" + path + L"» no es una ruta de dispositivo", hint);
        s.fixText = L"L\"\\\\\\\\.\\\\" + path.substr(path.find_last_of(L"\\/") == std::wstring::npos ? 0 : path.find_last_of(L"\\/") + 1) + L"\"";
        p.lastError = path.find(L':') != std::wstring::npos ? 3 : 2; return kInvalidHandle;
    }
    S(w, 1, L"ntdll", L"RtlDosPathNameToNtPathName_U: «" + path + L"» → «" + nt + L"»", L"El prefijo \\\\.\\ se traduce al directorio virtual \\?? del Object Manager.");
    u32 desired = access | 0x100000 | 0x80;
    u32 ntDisp = disp == 3 ? 1 : disp == 1 ? 2 : disp == 2 ? 5 : disp == 4 ? 3 : disp == 5 ? 4 : 1;
    u32 opts = 0x40 | ((flags & 0x40000000) ? 0 : 0x20);
    S(w, 0, L"ntdll", L"NtCreateFile → syscall (modo usuario → modo kernel)", L"DesiredAccess = " + accessText(desired) + L" (kernel32 añade SYNCHRONIZE | FILE_READ_ATTRIBUTES); CreateDisposition = " + std::to_wstring(ntDisp) + L"; CreateOptions = " + hexw(opts) + L" (FILE_NON_DIRECTORY_FILE" + (opts & 0x20 ? L" | FILE_SYNCHRONOUS_IO_NONALERT" : L"") + L")", 0, p.ethread);
    // --- Object Manager: análisis de la ruta
    std::wstring cur = nt; std::shared_ptr<NsNode> node; std::wstring remaining; int reparses = 0; u64 lastLink = 0;
    S(w, 0, L"Object Manager", L"ObOpenObjectByName → ObpLookupObjectName(«" + nt + L"»)", L"El análisis empieza en el directorio raíz \\ y avanza componente a componente.");
    for (;;) {
        if (++reparses > 30) { S(w, 3, L"Object Manager", L"Demasiados reanálisis (bucle de enlaces simbólicos)", L"STATUS_REPARSE_POINT_NOT_RESOLVED"); setErr(w, p, 0xC0000034); return kInvalidHandle; }
        auto parts = splitw(cur, L'\\'); std::shared_ptr<NsNode> dir = w.root; bool redo = false; size_t i = 0; node = nullptr;
        for (; i < parts.size(); i++) {
            if (parts[i].empty()) continue;
            std::wstring nm = parts[i];
            if (nm == L"??" && dir == w.root) {
                std::wstring dd = w.dosDevicesFor(p); auto sess = w.nsDir(dd);
                std::wstring nextName; for (size_t j = i + 1; j < parts.size(); j++) if (!parts[j].empty()) { nextName = parts[j]; break; }
                if (sess && !nextName.empty() && w.nsChild(sess, nextName)) {
                    S(w, 1, L"Object Manager", L"\\?? → " + dd + L" (DosDevices de la sesión de logon)", L"El DEVICE_MAP del proceso (EPROCESS.DeviceMap) dice dónde buscar primero; «" + nextName + L"» existe en el directorio privado de la sesión.", p.eprocess, 0);
                    dir = sess; continue;
                }
                S(w, 0, L"Object Manager", L"\\?? → DosDevices de la sesión (" + dd + L") → no está → \\GLOBAL??", L"El DEVICE_MAP del proceso (EPROCESS.DeviceMap) indica el directorio privado de la sesión de logon y, como respaldo, \\GLOBAL??.", p.eprocess, 0);
                dir = w.nsDir(L"\\GLOBAL??"); continue;
            }
            auto k = w.nsChild(dir, nm);
            if (!k) {
                bool last = true; for (size_t j = i + 1; j < parts.size(); j++) if (!parts[j].empty()) last = false;
                u32 stc = last ? 0xC0000034 : 0xC000003A;
                std::wstring dpath = dir->path();
                auto& s = S(w, 3, L"Object Manager", L"«" + nm + L"» no existe en " + dpath, NtStatusText(stc) + L" → " + Win32ErrorText(NtStatusToWin32(stc)));
                // pistas y arreglos rápidos
                auto devDir = w.nsDir(L"\\Device"); auto dev = devDir ? w.nsChild(devDir, nm) : nullptr;
                if (dev && ieqw(dpath, L"\\GLOBAL??")) {
                    s.detail += L"\nEl dispositivo \\Device\\" + nm + L" SÍ existe, pero no hay enlace simbólico \\GLOBAL??\\" + nm + L" que lleve hasta él.";
                    s.fixText = L"En DriverEntry: IoCreateSymbolicLink(&symLink /* L\"\\\\??\\\\" + nm + L"\" */, &devName);\nO abre directamente: L\"\\\\\\\\.\\\\GLOBALROOT\\\\Device\\\\" + nm + L"\"";
                    std::wstring nmc = nm;
                    s.fixes.push_back({ L"Crear el enlace \\GLOBAL??\\" + nm + L" → \\Device\\" + nm, L"Como si el driver hubiera llamado a IoCreateSymbolicLink.", [nmc](World& ww) {
                        u32 st2; u64 so = ww.newKernelObject(L"OBJECT_SYMBOLIC_LINK", L"SymbolicLink", L"\\GLOBAL??\\" + nmc, 0x626D7953, L"Usuario (arreglo rápido)");
                        ww.writeUStrAt(ww.faddr(so, L"LinkTarget"), L"\\Device\\" + nmc, L"Usuario");
                        auto n = ww.nsInsert(L"\\GLOBAL??\\" + nmc, L"SymbolicLink", so, st2, L"Usuario (arreglo rápido)"); if (n) n->target = L"\\Device\\" + nmc;
                        FieldEdit fe; fe.field = L"LinkTarget"; fe.before = L"(no existía)"; fe.after = L"\\Device\\" + nmc; fe.isFix = true; fe.when = L"arreglo rápido"; ww.obj(so)->edits.push_back(fe);
                        return n != nullptr; } });
                } else {
                    std::vector<std::wstring> cands; if (dir) for (auto& kv : dir->kids) if (!kv.second->system) cands.push_back(kv.second->name);
                    std::wstring best; for (auto& cn : cands) { std::wstring a = lowerw(cn), b = lowerw(nm); if (a.find(b) != std::wstring::npos || b.find(a) != std::wstring::npos) best = cn; }
                    if (!best.empty()) s.fixText = L"¿Querías decir «" + best + L"»? (en " + dpath + L")";
                    else {
                        bool anyLoaded = false; for (auto& d : w.drvs) if (d->loaded) anyLoaded = true;
                        s.fixText = anyLoaded ? L"Comprueba que el nombre del enlace (IoCreateSymbolicLink) coincide con el de CreateFile." : L"Ningún driver está cargado: pulsa «sc start» (cargar driver) antes de ejecutar el proceso.";
                    }
                }
                setErr(w, p, stc); return kInvalidHandle;
            }
            if (k->type == L"SymbolicLink") {
                std::wstring rest; for (size_t j = i + 1; j < parts.size(); j++) if (!parts[j].empty()) rest += L"\\" + parts[j];
                S(w, 1, L"Object Manager", L"«" + k->path() + L"» es un enlace simbólico → «" + (k->target.empty() ? L"\\" : k->target) + L"»", L"STATUS_REPARSE: se sustituye el prefijo y el análisis vuelve a empezar desde la raíz con «" + k->target + rest + L"».", p.eprocess, k->obj); lastLink = k->obj;
                cur = k->target + rest; if (cur.empty()) cur = L"\\"; redo = true; break;
            }
            if (k->type == L"Directory") { dir = k; continue; }
            node = k; i++; break;
        }
        if (redo) continue;
        if (!node) { S(w, 3, L"Object Manager", L"La ruta termina en un directorio del Object Manager", L"«" + cur + L"» es un directorio, no un dispositivo."); setErr(w, p, 0xC0000022); return kInvalidHandle; }
        for (; i < parts.size(); i++) if (!parts[i].empty()) remaining += L"\\" + parts[i];
        break;
    }
    if (node->type != L"Device") { S(w, 3, L"Object Manager", L"«" + node->path() + L"» es un objeto de tipo " + node->type + L", no un dispositivo", L"CreateFile solo abre objetos con procedimiento de análisis de E/S (Device)."); setErr(w, p, 0xC0000024); return kInvalidHandle; }
    u64 dev = node->obj;
    S(w, 1, L"Object Manager", L"Encontrado \\Device\\" + node->name + L" (tipo Device) → IopParseDevice", L"El tipo Device tiene un procedimiento de análisis: el resto de la ruta («" + (remaining.empty() ? std::wstring(L"vacío") : remaining) + L"») lo interpreta el I/O manager.", lastLink ? lastLink : p.eprocess, dev);
    Obj* dob = w.obj(dev);
    if (!dob || dob->dead) { S(w, 3, L"I/O Manager", L"El dispositivo ya no existe", L"STATUS_NO_SUCH_DEVICE"); setErr(w, p, 0xC000000E); return kInvalidHandle; }
    if (!dob->note.empty() && dob->note.find(L"pendiente") != std::wstring::npos) { S(w, 3, L"I/O Manager", L"El dispositivo tiene un borrado pendiente", L"STATUS_DELETE_PENDING → ERROR_ACCESS_DENIED"); setErr(w, p, 0xC0000056); return kInvalidHandle; }
    Drv* d = DriverOfDevice(w, dev);
    if (!d) { S(w, 3, L"I/O Manager", L"El dispositivo no pertenece a ningún driver", L""); setErr(w, p, 0xC000000E); return kInvalidHandle; }
    if (d->unloadPending) { S(w, 3, L"I/O Manager", L"IopCheckDeviceAndDriver: el driver tiene una DESCARGA PENDIENTE", L"No se aceptan aperturas nuevas → STATUS_NO_SUCH_DEVICE (ERROR_FILE_NOT_FOUND)."); setErr(w, p, 0xC000000E); return kInvalidHandle; }
    u32 dflags = (u32)w.fget(dev, L"Flags"), chars = (u32)w.fget(dev, L"Characteristics");
    if (dflags & 0x80) {
        auto& s = S(w, 3, L"I/O Manager", L"IopCheckDeviceAndDriver: el dispositivo sigue con DO_DEVICE_INITIALIZING", L"Mientras ese bit esté puesto el I/O manager rechaza las aperturas con STATUS_NO_SUCH_DEVICE (ERROR_FILE_NOT_FOUND). El I/O manager solo lo limpia solo en los dispositivos creados DENTRO de DriverEntry.", 0, dev);
        s.fixText = L"DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;  // al terminar de inicializarlo";
        u64 devc = dev; s.fixes.push_back({ L"Limpiar DO_DEVICE_INITIALIZING en DEVICE_OBJECT.Flags", L"Edita el campo Flags del objeto (queda marcado como corrección).", [devc](World& ww) { return ww.editField(devc, L"Flags", ww.fget(devc, L"Flags") & ~0x80ull); } });
        setErr(w, p, 0xC000000E); return kInvalidHandle;
    }
    i32 refs = (i32)w.fget(dev, L"ReferenceCount");
    if ((dflags & 0x8) && refs > 0) { auto& s = S(w, 3, L"I/O Manager", L"Dispositivo EXCLUSIVO ya abierto", L"Se creó con Exclusive = TRUE (DO_EXCLUSIVE) y ya tiene " + std::to_wstring(refs) + L" apertura(s): solo se permite una → STATUS_ACCESS_DENIED.", 0, dev); s.fixText = L"Cierra el otro handle o crea el dispositivo con Exclusive = FALSE."; setErr(w, p, 0xC0000022); return kInvalidHandle; }
    // --- SRM
    u64 sdA = w.fget(dev, L"SecurityDescriptor");
    u32 granted = desired;
    if (!remaining.empty() && !(chars & 0x100)) {
        auto& s = S(w, 2, L"SRM", L"Comprobación de seguridad OMITIDA: se abre «" + node->name + remaining + L"» y el dispositivo no tiene FILE_DEVICE_SECURE_OPEN", L"Con un nombre a continuación del dispositivo el I/O manager asume que el driver gestiona su propio espacio de nombres y NO evalúa el descriptor de seguridad del dispositivo. Un atacante sin permisos puede abrirlo así.", sdA, dev);
        s.fixText = L"Crea el dispositivo con FILE_DEVICE_SECURE_OPEN en DeviceCharacteristics.";
    } else {
        auto it = w.sds.find(sdA);
        SecDesc sd = it != w.sds.end() ? it->second : SecDesc();
        S(w, 0, L"SRM", L"SeAccessCheck: token de " + p.name + L" (" + p.tok.user + L", " + IntegrityName(p.tok.integrity) + L") contra el SD del dispositivo", L"SD: " + sd.sddl(), p.token, sdA);
        AccessResult ar = AccessCheck(sd, p.tok, desired, kFileMapping);
        if (!ar.ok) {
            auto& s = S(w, 3, L"SRM", L"ACCESO DENEGADO: " + ar.reason, joinw(ar.trace, L"\n"), p.token, dev);
            s.fixText = L"Opciones: pide solo el acceso que necesitas (p. ej. GENERIC_READ), ejecuta el proceso con un token con más derechos o crea el dispositivo con IoCreateDeviceSecure y un SDDL que lo permita, p. ej. L\"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;BU)\".";
            u32 pid = p.pid;
            if (!p.tok.elevated && p.tok.integrity < 0x4000) s.fixes.push_back({ L"Ejecutar " + p.name + L" como administrador (token elevado, integridad alta)", L"Cambia el token del proceso; vuelve a ejecutar la sentencia.", [pid](World& ww) { auto pp = ww.proc(pid); if (!pp) return false; ww.applyTokenPreset(*pp, L"admin"); return true; } });
            u64 sdc = sdA, devc = dev;
            s.fixes.push_back({ L"Añadir al SD del dispositivo una ACE que conceda lectura/escritura a Todos (WD)", L"Edita el SECURITY_DESCRIPTOR del objeto (queda marcado como corrección).", [sdc, devc](World& ww) {
                auto it2 = ww.sds.find(sdc); if (it2 == ww.sds.end()) return false; std::wstring before = it2->second.sddl();
                Ace a; a.type = 0; a.mask = 0x80000000 | 0x40000000; a.sid = L"S-1-1-0"; it2->second.dacl.insert(it2->second.dacl.begin(), a);
                if (!it2->second.saclPresent) { Ace l; l.type = 0x11; l.mask = 1; l.sid = L"S-1-16-4096"; it2->second.sacl.push_back(l); it2->second.saclPresent = true; }
                FieldEdit fe; fe.field = L"DACL (SDDL)"; fe.before = before; fe.after = it2->second.sddl(); fe.isFix = true; fe.when = L"arreglo rápido";
                if (Obj* o = ww.obj(sdc)) o->edits.push_back(fe); if (Obj* o = ww.obj(devc)) o->edits.push_back(fe);
                return true; } });
            setErr(w, p, ar.status ? ar.status : 0xC0000022); return kInvalidHandle;
        }
        granted = ar.granted;
        S(w, 1, L"SRM", L"Acceso concedido: " + AccessMaskText(granted), joinw(ar.trace, L"\n"), p.token, dev);
    }
    // --- FILE_OBJECT
    u64 fo = w.newKernelObject(L"FILE_OBJECT", L"File", L"", 0x656C6946 /*File*/, L"I/O manager");
    Obj& fob = *w.obj(fo); fob.label = L"\\Device\\" + node->name + remaining + L" (" + p.name + L")"; fob.ownerPid = p.pid; fob.created = { c.doc, c.line, LineText(c, c.line) };
    w.fset(fo, L"DeviceObject", dev);
    if (!remaining.empty()) w.writeUStrAt(w.faddr(fo, L"FileName"), remaining, L"I/O manager");
    w.fset(fo, L"Flags", (opts & 0x20) ? 0x2 : 0); w.fset(fo, L"ReadAccess", (granted & 0x1) != 0); w.fset(fo, L"WriteAccess", (granted & 0x6) != 0); w.fset(fo, L"DeleteAccess", (granted & 0x10000) != 0);
    w.fset(fo, L"SharedRead", (share & 1) != 0); w.fset(fo, L"SharedWrite", (share & 2) != 0); w.fset(fo, L"SharedDelete", (share & 4) != 0);
    { u8 t = 1; w.write(w.faddr(fo, L"Event"), &t, 1); u8 t2 = 1; w.write(w.faddr(fo, L"Lock"), &t2, 1); }
    w.fset(dev, L"ReferenceCount", (u64)(refs + 1));
    w.setNote(fo, L"⏳ Recién creado: falta que el driver acepte IRP_MJ_CREATE");
    S(w, 1, L"I/O Manager", L"Se crea el FILE_OBJECT (una apertura) y se enlaza al DEVICE_OBJECT", L"FILE_OBJECT en " + addrw(fo) + L"; FileName = «" + remaining + L"»; DEVICE_OBJECT.ReferenceCount = " + std::to_wstring(refs + 1), fo, dev);
    // --- IRP_MJ_CREATE
    u64 irp = newIrp(w, p, dev, fo, 0); u64 sl = w.fget(irp, L"Tail.Overlay.CurrentStackLocation");
    w.fset(irp, L"Flags", 0x884);
    u64 sc = p.kstackTop - 0x480; w.newObj(L"IO_SECURITY_CONTEXT", sc, L"IO_SECURITY_CONTEXT").ownerPid = p.pid; w.fset(sc, L"DesiredAccess", desired); w.fset(sc, L"FullCreateOptions", opts); w.fset(sc, L"AccessState", p.kstackTop - 0x420);
    w.fset(sl, L"Parameters.Create.SecurityContext", sc); w.fset(sl, L"Parameters.Create.Options", ((u64)ntDisp << 24) | opts);
    w.fset(sl, L"Parameters.Create.FileAttributes", flags & 0x7FA7); w.fset(sl, L"Parameters.Create.ShareAccess", share);
    S(w, 0, L"I/O Manager", L"IoAllocateIrp(StackSize = " + std::to_wstring((int)(i8)w.fget(dev, L"StackSize")) + L") → IRP_MJ_CREATE", L"IRP en " + addrw(irp) + L", IO_STACK_LOCATION en " + addrw(sl) + L". Parameters.Create.SecurityContext->DesiredAccess = " + hexw(desired), fo, irp);
    DispatchResult r = CallDispatch(w, *d, p, dev, irp, 0);
    if (r.bsod) throw BugCheckThrow();
    if (r.hung) { HangThrow h; h.msg = L"CreateFileW no vuelve: el IRP_MJ_CREATE quedó pendiente."; throw h; }
    if (r.codeError) { w.fset(dev, L"ReferenceCount", (u64)refs); w.setNote(fo, L"✗ Destruido: el código del driver falló"); fob.dead = true; p.lastError = 1359; return kInvalidHandle; }
    u32 st = r.completions ? (u32)w.fget(irp, L"IoStatus.Status") : r.status;
    freeIrp(w, p, irp, r.completions > 0);
    if ((i32)st < 0) {
        w.fset(dev, L"ReferenceCount", (u64)refs); w.setNote(fo, L"✗ Apertura rechazada por el driver: " + NtStatusText(st)); fob.dead = true; fob.deadClock = w.clock + 0.5;
        auto& s = S(w, 3, L"I/O Manager", L"IRP_MJ_CREATE completado con " + NtStatusText(st), L"El driver rechaza la apertura. El FILE_OBJECT se destruye y CreateFileW devuelve INVALID_HANDLE_VALUE con GetLastError() = " + std::to_wstring(NtStatusToWin32(st)) + L" (" + Win32ErrorText(NtStatusToWin32(st)) + L").", irp, fo);
        (void)s; setErr(w, p, st); return kInvalidHandle;
    }
    w.fset(fo, L"Flags", w.fget(fo, L"Flags") | 0x40000); w.fset(fo, L"FinalStatus", st);
    u64 h = insertHandle(w, p, fo, granted);
    w.setNote(fo, L"✓ Apertura aceptada por el driver · handle " + hexw(h) + L" de " + p.name);
    S(w, 1, L"I/O Manager", L"✓ FILE_OBJECT completo: el driver aceptó la apertura (STATUS_SUCCESS)", L"Flags |= FO_HANDLE_CREATED; FinalStatus = 0. Desde ahora este FILE_OBJECT representa la apertura de " + p.name + L" sobre el dispositivo y cualquier ReadFile/WriteFile/DeviceIoControl con el handle llegará por él.", dev, fo);
    S(w, 1, L"Object Manager", L"ObInsertObject → handle " + hexw(h) + L" en la tabla de " + p.name, L"HANDLE_TABLE_ENTRY en " + addrw(handleEntryAddr(w, p, h)) + L" con GrantedAccess = " + accessText(granted), fo, handleEntryAddr(w, p, h));
    p.lastError = 0;
    return h;
}

// ------------------------------------------------------------------ búferes de usuario
static bool userRangeOk(World& w, Proc& p, u64 a, u64 n, std::wstring* why) {
    if (n == 0) return true;
    if (a == 0) { if (why) *why = L"puntero NULL"; return false; }
    if (a >= 0x00007FFFFFFF0000ull) { if (why) *why = L"dirección fuera del espacio de usuario"; return false; }
    Region* r = w.find(a, n);
    if (!r || !r->user || r->pid != p.pid) { if (why) *why = L"memoria no mapeada (o el tamaño indicado es mayor que el búfer real)"; return false; }
    if (r->freed) { if (why) *why = L"memoria ya liberada"; return false; }
    return true;
}
static std::wstring hexdump(World& w, u64 a, u64 n) {
    std::wstring s; u64 m = std::min<u64>(n, 32);
    for (u64 i = 0; i < m; i++) { u8 b = 0; w.read(a + i, &b, 1); s += hexw(b, 2, false) + L" "; }
    if (n > m) s += L"…"; return s;
}
static std::wstring asciiPreview(World& w, u64 a, u64 n) {
    std::wstring s; for (u64 i = 0; i < std::min<u64>(n, 48); i++) { u8 b = 0; w.read(a + i, &b, 1); s += (b >= 32 && b < 127) ? (wchar_t)b : L'.'; } return s;
}
static void fillKernelGarbage(World& w, u64 a, u64 n) {
    // restos de usos anteriores del pool: punteros de kernel, etiquetas… (lo que se filtraría)
    static const u8 pat[] = { 0x40, 0x7A, 0x2E, 0x89, 0x05, 0xC3, 0xFF, 0xFF, 0x46, 0x69, 0x6C, 0x65, 0x10, 0x00, 0x08, 0x00, 0x60, 0x1C, 0x4A, 0x1E, 0x06, 0xF8, 0xFF, 0xFF, 0x41, 0x44, 0x4D, 0x49, 0x4E, 0x3A, 0x31, 0x00 };
    for (u64 i = 0; i < n; i++) { u8 b = pat[(i + (a >> 4)) % sizeof(pat)]; w.write(a + i, &b, 1); }
}
static u64 makeMdl(World& w, Proc& p, u64 ubuf, u64 len, bool write) {
    u64 mdl = w.poolAlloc(0x30 + 8 * ((len + 0xFFF) / 0x1000 + 1), 0x206C644D /*Mdl */, L"I/O manager");
    w.newObj(L"MDL", mdl, L"MDL de " + hexw(len) + L" bytes").ownerPid = p.pid;
    Region* ur = w.find(ubuf, len);
    u64 sys = 0xFFFF9A0000000000ull + (u64)(w.rnd() % 0x100000) * 0x1000 + (ubuf & 0xFFF);
    Region alias; alias.base = sys; alias.size = len; alias.bytes = ur->bytes; alias.offInBytes = ur->offInBytes + (ubuf - ur->base);
    alias.kind = L"mapeo de sistema (MDL)"; alias.owner = L"I/O manager"; alias.note = L"Mismas páginas físicas que " + addrw(ubuf) + L" de " + p.name;
    w.mem[sys] = alias;
    w.fset(mdl, L"Size", 0x30 + 8 * ((len + 0xFFF) / 0x1000 + 1)); w.fset(mdl, L"MdlFlags", 0x2 | (write ? 0x80 : 0)); w.fset(mdl, L"Process", p.eprocess);
    w.fset(mdl, L"StartVa", ubuf & ~0xFFFull); w.fset(mdl, L"ByteOffset", ubuf & 0xFFF); w.fset(mdl, L"ByteCount", len); w.fset(mdl, L"MappedSystemVa", sys);
    return mdl;
}
static void freeMdl(World& w, u64 mdl) {
    u64 sys = w.fget(mdl, L"MappedSystemVa"); auto it = w.mem.find(sys); if (it != w.mem.end()) { it->second.freed = true; it->second.note = L"MmUnlockPages/IoFreeMdl: mapeo deshecho"; }
    w.freeRegion(mdl, L"IoFreeMdl");
}

// ------------------------------------------------------------------ DeviceIoControl / ReadFile / WriteFile
static bool lookupFile(ExecCtx& c, u64 h, u64& fo, u64& dev, Drv*& d, HandleEntry*& he) {
    World& w = c.w; Proc& p = *c.proc;
    he = getHandle(p, h);
    if (!he) {
        auto& s = S(w, 3, L"Object Manager", L"ObReferenceObjectByHandle(" + (h == kInvalidHandle ? std::wstring(L"INVALID_HANDLE_VALUE") : hexw(h)) + L") → STATUS_INVALID_HANDLE", h == kInvalidHandle ? L"Se está usando el valor que devolvió un CreateFile FALLIDO." : L"Ese handle no existe en la tabla del proceso (¿ya se cerró?).");
        s.fixText = L"if (h == INVALID_HANDLE_VALUE) { printf(\"CreateFile falló: %lu\\n\", GetLastError()); return; }";
        setErr(w, p, 0xC0000008); return false;
    }
    fo = he->obj; dev = w.fget(fo, L"DeviceObject"); d = DriverOfDevice(w, dev);
    S(w, 0, L"Object Manager", L"ObReferenceObjectByHandle(" + hexw(h) + L"): tabla de handles de " + p.name + L" → HANDLE_TABLE_ENTRY", L"El handle es solo un índice en la tabla de handles del proceso (EPROCESS.ObjectTable).", p.handleTable, he->entryObj);
    S(w, 0, L"Object Manager", L"La entrada apunta al FILE_OBJECT (acceso concedido: " + AccessMaskText(he->granted) + L")", L"", he->entryObj, fo);
    S(w, 0, L"I/O Manager", L"FILE_OBJECT.DeviceObject → " + (w.obj(dev) ? w.obj(dev)->label : addrw(dev)), L"Así sabe el I/O manager a qué dispositivo (y por tanto a qué driver) va la petición.", fo, dev);
    if (!d) { S(w, 3, L"I/O Manager", L"El dispositivo del handle ya no tiene driver", L""); setErr(w, p, 0xC000000E); return false; }
    return true;
}
static Value deviceIoControl(ExecCtx& c, std::vector<Value>& a) {
    World& w = c.w; Proc& p = *c.proc;
    if (a.size() < 8) Err(c, L"DeviceIoControl necesita 8 argumentos");
    u64 h = a[0].v; u32 code = (u32)a[1].v; u64 in = a[2].v; u32 inLen = (u32)a[3].v; u64 out = a[4].v; u32 outLen = (u32)a[5].v; u64 pRet = a[6].v, ov = a[7].v;
    u32 dt = code >> 16, acc = (code >> 14) & 3, fn = (code >> 2) & 0xFFF, method = code & 3;
    static const wchar_t* mnames[] = { L"METHOD_BUFFERED", L"METHOD_IN_DIRECT", L"METHOD_OUT_DIRECT", L"METHOD_NEITHER" };
    static const wchar_t* anames[] = { L"FILE_ANY_ACCESS", L"FILE_READ_ACCESS", L"FILE_WRITE_ACCESS", L"FILE_READ_ACCESS | FILE_WRITE_ACCESS" };
    S(w, 0, L"Usuario", L"DeviceIoControl(" + hexw(h) + L", " + hexw(code, 8) + L", in " + std::to_wstring(inLen) + L" B, out " + std::to_wstring(outLen) + L" B)",
      L"IOCTL " + hexw(code, 8) + L" = CTL_CODE(" + (ConstName(L"FILE_DEVICE_", dt).empty() ? hexw(dt) : ConstName(L"FILE_DEVICE_", dt)) + L", " + hexw(fn) + L", " + mnames[method] + L", " + anames[acc] + L")" + (inLen ? L"\nEntrada: " + hexdump(w, in, inLen) + L" «" + asciiPreview(w, in, inLen) + L"»" : L""), p.eprocess, 0);
    if (ov) S(w, 2, L"Usuario", L"OVERLAPPED con un handle síncrono", L"Sin FILE_FLAG_OVERLAPPED en CreateFile el handle es síncrono: el parámetro lpOverlapped no hace la llamada asíncrona.");
    u64 fo, dev; Drv* d; HandleEntry* he;
    if (!lookupFile(c, h, fo, dev, d, he)) return bval(false);
    S(w, 0, L"ntdll", L"NtDeviceIoControlFile → syscall", L"", p.ethread, fo);
    u32 need = (acc & 1 ? 0x1u : 0) | (acc & 2 ? 0x2u : 0);
    if ((he->granted & need) != need) {
        auto& s = S(w, 3, L"I/O Manager", L"El IOCTL exige " + std::wstring(anames[acc]) + L" pero el handle no tiene " + AccessMaskText(need & ~he->granted), L"El I/O manager compara los bits de acceso del código IOCTL con el GrantedAccess del handle (" + AccessMaskText(he->granted) + L") → STATUS_ACCESS_DENIED.", he->entryObj, fo);
        s.fixText = L"Abre el dispositivo con GENERIC_READ | GENERIC_WRITE, o define el IOCTL con FILE_ANY_ACCESS si no necesita protección.";
        setErr(w, p, 0xC0000022); return bval(false);
    }
    std::wstring why;
    if (method != 3) {
        if (inLen && !userRangeOk(w, p, in, inLen, &why)) { S(w, 3, L"I/O Manager", L"Búfer de entrada inválido: " + why, L"El I/O manager valida (ProbeForRead) el búfer de entrada → STATUS_ACCESS_VIOLATION → ERROR_NOACCESS (998).").fixText = L"Pasa un búfer válido y su tamaño real (sizeof)."; setErr(w, p, 0xC0000005); return bval(false); }
        if (outLen && !userRangeOk(w, p, out, outLen, &why)) { S(w, 3, L"I/O Manager", L"Búfer de salida inválido: " + why, L"El I/O manager valida el búfer de salida → STATUS_ACCESS_VIOLATION → ERROR_NOACCESS (998).").fixText = L"El tamaño indicado no puede ser mayor que el búfer real."; setErr(w, p, 0xC0000005); return bval(false); }
    }
    u64 irp = newIrp(w, p, dev, fo, 0xE); u64 sl = w.fget(irp, L"Tail.Overlay.CurrentStackLocation");
    w.fset(sl, L"Parameters.DeviceIoControl.OutputBufferLength", outLen); w.fset(sl, L"Parameters.DeviceIoControl.InputBufferLength", inLen);
    w.fset(sl, L"Parameters.DeviceIoControl.IoControlCode", code); w.fset(sl, L"Parameters.DeviceIoControl.Type3InputBuffer", in);
    w.fset(irp, L"UserBuffer", out);
    u64 sb = 0, sbSize = 0, mdl = 0;
    if (method == 0) {
        sbSize = std::max(inLen, outLen);
        if (sbSize) { sb = w.poolAlloc(sbSize, 0x20636F49 /*Ioc */, L"I/O manager"); fillKernelGarbage(w, sb, sbSize); if (inLen) { std::vector<u8> b(inLen); w.read(in, b.data(), inLen); w.write(sb, b.data(), inLen); } if (Region* r = w.find(sb)) r->note = L"SystemBuffer (METHOD_BUFFERED)"; }
        w.fset(irp, L"AssociatedIrp.SystemBuffer", sb); w.fset(irp, L"Flags", (sb ? 0x30 : 0) | (outLen ? 0x40 : 0));
        S(w, 1, L"I/O Manager", L"METHOD_BUFFERED: SystemBuffer de " + std::to_wstring(sbSize) + L" bytes en el pool (" + addrw(sb) + L")", L"Tamaño = max(entrada, salida). Se copian los " + std::to_wstring(inLen) + L" bytes de entrada; el resto NO se inicializa (contiene restos de usos anteriores). Al completar, el I/O manager copiará IoStatus.Information bytes al búfer de salida del usuario.", irp, sb);
    } else if (method == 1 || method == 2) {
        if (inLen) { sb = w.poolAlloc(inLen, 0x20636F49, L"I/O manager"); std::vector<u8> b(inLen); w.read(in, b.data(), inLen); w.write(sb, b.data(), inLen); w.fset(irp, L"AssociatedIrp.SystemBuffer", sb); w.fset(irp, L"Flags", 0x30); }
        if (outLen) { mdl = makeMdl(w, p, out, outLen, method == 2); w.fset(irp, L"MdlAddress", mdl); }
        S(w, 1, L"I/O Manager", std::wstring(mnames[method]) + L": entrada copiada a SystemBuffer y salida bloqueada con un MDL", L"MDL en " + addrw(mdl) + L": IoAllocateMdl + MmProbeAndLockPages(" + (method == 2 ? L"IoWriteAccess" : L"IoReadAccess") + L") sobre el búfer de usuario " + addrw(out) + L". El driver obtiene una dirección de sistema con MmGetSystemAddressForMdlSafe.", irp, mdl);
    } else {
        S(w, 2, L"I/O Manager", L"METHOD_NEITHER: el driver recibe los punteros de USUARIO tal cual", L"Type3InputBuffer = " + addrw(in) + L", UserBuffer = " + addrw(out) + L". El I/O manager no valida nada: el driver DEBE usar __try/__except + ProbeForRead/ProbeForWrite, y solo es válido en el contexto del proceso llamante.", irp, 0);
    }
    w.trackBase = (method == 0 && sb) ? sb : 0; w.trackMask.assign(w.trackBase ? sbSize : 0, 0);
    DispatchResult r = CallDispatch(w, *d, p, dev, irp, 0xE);
    std::vector<u8> written = w.trackMask; w.trackBase = 0; w.trackMask.clear();
    if (r.bsod) throw BugCheckThrow();
    if (r.hung) { HangThrow hh; hh.msg = L"DeviceIoControl no vuelve: el IRP quedó pendiente."; throw hh; }
    if (r.codeError) { p.lastError = 1359; return bval(false); }
    bool completed = r.completions > 0;
    u32 st = completed ? (u32)w.fget(irp, L"IoStatus.Status") : r.status; u64 info = completed ? w.fget(irp, L"IoStatus.Information") : 0;
    if (completed && method == 0 && ((st >> 30) != 3) && info && outLen + 0 >= 0) {
        if (info > outLen) {
            auto& s = S(w, 3, L"I/O Manager", L"IoStatus.Information (" + std::to_wstring(info) + L") > OutputBufferLength (" + std::to_wstring(outLen) + L")",
                L"El I/O manager copia exactamente Information bytes desde el SystemBuffer al búfer del usuario: se ESCRIBE MÁS ALLÁ del búfer de salida (desbordamiento en el proceso)" + std::wstring(info > sbSize ? L" y se LEEN bytes de pool que no pertenecen al SystemBuffer (fuga de información del kernel)." : L"."), irp, out);
            s.fixText = L"Nunca pongas en Information más que OutputBufferLength:\nif (outLen < needed) { status = STATUS_BUFFER_TOO_SMALL; info = 0; }";
        } else if (info > inLen && sb && !w.find(sb)->freed) {
            // bytes devueltos al usuario que el driver nunca escribió = restos del pool
            u64 untouched = 0; for (u64 i = inLen; i < info && i < sbSize && i < written.size(); i++) if (!written[i]) untouched++;
            if (untouched) {
                auto& st = S(w, 3, L"Análisis", L"FUGA DE INFORMACIÓN: " + std::to_wstring(untouched) + L" de los " + std::to_wstring(info) + L" bytes devueltos nunca los escribió el driver", L"El I/O manager no inicializa el SystemBuffer más allá de la entrada: esos bytes son restos de otras asignaciones del pool del kernel (punteros, datos de otros procesos…) y acaban en el búfer del usuario.", irp, sb);
                st.fixText = L"RtlZeroMemory(Irp->AssociatedIrp.SystemBuffer, OutputBufferLength); // antes de rellenar la salida\n// y devuelve en Information solo los bytes que de verdad escribiste";
            }
        }
        u64 n = info; Region* ur = w.find(out); u64 room = ur ? ur->base + ur->size - out : 0;
        for (u64 i = 0; i < n; i++) {
            u8 b = 0; if (i < sbSize) w.read(sb + i, &b, 1); else b = (u8)(0x41 + (i % 26));
            if (i < room) w.write(out + i, &b, 1);
        }
        if (n > room) S(w, 3, L"Usuario", L"La copia de salida se sale de la memoria del proceso", L"El kernel atrapa la excepción al escribir; el resultado queda corrupto.");
        S(w, 1, L"I/O Manager", L"IopCompleteRequest: se copian " + std::to_wstring(info) + L" bytes del SystemBuffer al búfer del usuario", L"Salida: " + hexdump(w, out, std::min<u64>(info, outLen)) + L" «" + asciiPreview(w, out, std::min<u64>(info, outLen)) + L"»", sb, out);
    } else if (completed && (method == 1 || method == 2) && info) {
        S(w, 1, L"I/O Manager", L"Los datos ya están en el búfer del usuario (se escribieron a través del MDL)", L"Salida: " + hexdump(w, out, std::min<u64>(info, outLen)) + L" «" + asciiPreview(w, out, std::min<u64>(info, outLen)) + L"»", mdl, out);
        if (info > outLen) S(w, 2, L"Análisis", L"Information (" + std::to_wstring(info) + L") > tamaño del búfer (" + std::to_wstring(outLen) + L")", L"Con E/S directa no se copia nada, pero el llamante creerá que recibió más bytes de los que caben.");
    }
    if (sb) w.freeRegion(sb, L"SystemBuffer liberado al completar");
    if (mdl) freeMdl(w, mdl);
    freeIrp(w, p, irp, completed);
    if (pRet) { std::wstring wy; if (userRangeOk(w, p, pRet, 4, &wy)) { u32 v = (u32)info; w.write(pRet, &v, 4); } }
    else if (!ov) S(w, 2, L"Usuario", L"lpBytesReturned = NULL en una llamada síncrona", L"La documentación exige un puntero válido cuando lpOverlapped es NULL.");
    bool ok = (i32)st >= 0;
    u32 err = ok ? 0 : setErr(w, p, st);
    S(w, ok ? 1 : 3, L"Usuario", std::wstring(L"DeviceIoControl devuelve ") + (ok ? L"TRUE" : L"FALSE") + L"; *lpBytesReturned = " + std::to_wstring(info), ok ? NtStatusText(st) : NtStatusText(st) + L" → GetLastError() = " + std::to_wstring(err) + L" (" + Win32ErrorText(err) + L")", 0, p.eprocess);
    if (ok) p.lastError = 0;
    return bval(ok);
}
static Value readWrite(ExecCtx& c, std::vector<Value>& a, bool isWrite) {
    World& w = c.w; Proc& p = *c.proc;
    if (a.size() < 5) Err(c, std::wstring(isWrite ? L"WriteFile" : L"ReadFile") + L" necesita 5 argumentos");
    u64 h = a[0].v, buf = a[1].v; u32 len = (u32)a[2].v; u64 pN = a[3].v;
    std::wstring nm = isWrite ? L"WriteFile" : L"ReadFile";
    S(w, 0, L"Usuario", nm + L"(" + hexw(h) + L", " + addrw(buf) + L", " + std::to_wstring(len) + L")", isWrite && len ? L"Datos: " + hexdump(w, buf, len) + L" «" + asciiPreview(w, buf, len) + L"»" : L"", p.eprocess, 0);
    u64 fo, dev; Drv* d; HandleEntry* he;
    if (!lookupFile(c, h, fo, dev, d, he)) return bval(false);
    u32 need = isWrite ? 0x2 : 0x1;
    if (!(he->granted & (isWrite ? 0x6 : 0x1))) { auto& s = S(w, 3, L"I/O Manager", L"El handle no tiene " + AccessMaskText(need), L"GrantedAccess = " + AccessMaskText(he->granted) + L" → STATUS_ACCESS_DENIED.", he->entryObj, fo); s.fixText = std::wstring(L"Abre con ") + (isWrite ? L"GENERIC_WRITE" : L"GENERIC_READ") + L"."; setErr(w, p, 0xC0000022); return bval(false); }
    std::wstring why; if (len && !userRangeOk(w, p, buf, len, &why)) { S(w, 3, L"I/O Manager", L"Búfer inválido: " + why, L"STATUS_ACCESS_VIOLATION → ERROR_NOACCESS (998)"); setErr(w, p, 0xC0000005); return bval(false); }
    S(w, 0, L"ntdll", std::wstring(isWrite ? L"NtWriteFile" : L"NtReadFile") + L" → syscall", L"", p.ethread, fo);
    int mj = isWrite ? 4 : 3;
    u64 irp = newIrp(w, p, dev, fo, mj); u64 sl = w.fget(irp, L"Tail.Overlay.CurrentStackLocation");
    w.fset(sl, isWrite ? L"Parameters.Write.Length" : L"Parameters.Read.Length", len);
    w.fset(sl, isWrite ? L"Parameters.Write.ByteOffset" : L"Parameters.Read.ByteOffset", w.fget(fo, L"CurrentByteOffset"));
    w.fset(irp, L"UserBuffer", buf);
    u32 dfl = (u32)w.fget(dev, L"Flags"); u64 sb = 0, mdl = 0;
    if (dfl & 0x4) {
        sb = w.poolAlloc(std::max<u32>(len, 1), 0x20202020 | 0x6F49, L"I/O manager"); fillKernelGarbage(w, sb, len);
        if (isWrite && len) { std::vector<u8> b(len); w.read(buf, b.data(), len); w.write(sb, b.data(), len); }
        w.fset(irp, L"AssociatedIrp.SystemBuffer", sb); w.fset(irp, L"Flags", isWrite ? 0x30 : 0x70);
        S(w, 1, L"I/O Manager", L"DO_BUFFERED_IO: SystemBuffer de " + std::to_wstring(len) + L" bytes en " + addrw(sb), isWrite ? L"Los datos del usuario se copian al pool." : L"Al completar se copiarán IoStatus.Information bytes al búfer del usuario.", irp, sb);
    } else if (dfl & 0x10) {
        if (len) { mdl = makeMdl(w, p, buf, len, !isWrite); w.fset(irp, L"MdlAddress", mdl); }
        S(w, 1, L"I/O Manager", L"DO_DIRECT_IO: el búfer de usuario se bloquea y se describe con un MDL", L"MDL en " + addrw(mdl), irp, mdl);
    } else {
        S(w, 2, L"I/O Manager", L"El dispositivo no tiene DO_BUFFERED_IO ni DO_DIRECT_IO (E/S «neither»)", L"El driver recibe en Irp->UserBuffer el puntero de USUARIO sin validar. Para ReadFile/WriteFile normalmente se pone DeviceObject->Flags |= DO_BUFFERED_IO.", irp, 0).fixText = L"deviceObject->Flags |= DO_BUFFERED_IO;  // en DriverEntry";
    }
    DispatchResult r = CallDispatch(w, *d, p, dev, irp, mj);
    if (r.bsod) throw BugCheckThrow();
    if (r.hung) { HangThrow hh; hh.msg = nm + L" no vuelve: el IRP quedó pendiente."; throw hh; }
    if (r.codeError) { p.lastError = 1359; return bval(false); }
    bool completed = r.completions > 0;
    u32 st = completed ? (u32)w.fget(irp, L"IoStatus.Status") : r.status; u64 info = completed ? w.fget(irp, L"IoStatus.Information") : 0;
    if (!isWrite && completed && sb && (st >> 30) != 3 && info) {
        if (info > len) S(w, 3, L"I/O Manager", L"IoStatus.Information (" + std::to_wstring(info) + L") > Length (" + std::to_wstring(len) + L")", L"Se copiarán más bytes de los que caben en el búfer del usuario.", irp, buf).fixText = L"Information nunca puede superar Parameters.Read.Length.";
        Region* ur = w.find(buf); u64 room = ur ? ur->base + ur->size - buf : 0;
        for (u64 i = 0; i < info; i++) { u8 b = 0; if (i < std::max<u32>(len, 1)) w.read(sb + i, &b, 1); else b = 0x4B; if (i < room) w.write(buf + i, &b, 1); }
        S(w, 1, L"I/O Manager", L"Se copian " + std::to_wstring(info) + L" bytes al búfer del usuario", L"Datos: " + hexdump(w, buf, std::min<u64>(info, len)) + L" «" + asciiPreview(w, buf, std::min<u64>(info, len)) + L"»", sb, buf);
    }
    if (completed && (i32)st >= 0) w.fset(fo, L"CurrentByteOffset", w.fget(fo, L"CurrentByteOffset") + info);
    if (sb) w.freeRegion(sb, L"SystemBuffer liberado"); if (mdl) freeMdl(w, mdl);
    freeIrp(w, p, irp, completed);
    if (pN) { std::wstring wy; if (userRangeOk(w, p, pN, 4, &wy)) { u32 v = (u32)info; w.write(pN, &v, 4); } }
    bool ok = (i32)st >= 0; u32 err = ok ? 0 : setErr(w, p, st); if (ok) p.lastError = 0;
    S(w, ok ? 1 : 3, L"Usuario", nm + L" devuelve " + (ok ? L"TRUE" : L"FALSE") + L"; bytes = " + std::to_wstring(info), ok ? NtStatusText(st) : NtStatusText(st) + L" → GetLastError() = " + std::to_wstring(err) + L" (" + Win32ErrorText(err) + L")", 0, p.eprocess);
    return bval(ok);
}

// ------------------------------------------------------------------ CloseHandle
void CloseHandleInternal(World& w, Proc& p, u64 h, bool byExit) {
    HandleEntry* he = getHandle(p, h); if (!he) return;
    u64 fo = he->obj, entry = he->entryObj; p.handles.erase(h);
    if (Obj* eo = w.obj(entry)) { eo->dead = true; u64 z = 0; w.write(entry, &z, 8); w.write(entry + 8, &z, 8); }
    Obj* o = w.obj(fo); if (!o) return;
    i64 hc = 0; w.read(o->header + 8, &hc, 8); hc--; w.write(o->header + 8, &hc, 8);
    S(w, 0, L"Object Manager", (byExit ? L"Fin del proceso: el kernel cierra el handle " : L"NtClose(") + hexw(h) + (byExit ? L"" : L")"), L"HandleCount del FILE_OBJECT = " + std::to_wstring(hc), entry, fo);
    if (hc > 0) return;
    u64 dev = w.fget(fo, L"DeviceObject"); Drv* d = DriverOfDevice(w, dev);
    for (int mj : { 0x12, 0x2 }) {
        if (!d) break;
        u64 irp = newIrp(w, p, dev, fo, mj);
        w.fset(irp, L"Flags", mj == 2 ? 0x404 : 0x404);
        S(w, 0, L"I/O Manager", mj == 0x12 ? L"Último handle cerrado → IRP_MJ_CLEANUP" : L"Última referencia liberada → IRP_MJ_CLOSE", mj == 0x12 ? L"CLEANUP: el proceso ya no tiene handles a este FILE_OBJECT (se cancelan sus IRPs pendientes)." : L"CLOSE: el FILE_OBJECT se va a destruir; aquí se libera el contexto por apertura (FsContext).", fo, irp);
        DispatchResult r = CallDispatch(w, *d, p, dev, irp, mj);
        if (r.bsod) throw BugCheckThrow();
        if (r.hung) { HangThrow hh; hh.msg = mjName(mj) + L" no vuelve."; throw hh; }
        freeIrp(w, p, irp, r.completions > 0);
        if (mj == 0x12) w.fset(fo, L"Flags", w.fget(fo, L"Flags") | 0x4000);
    }
    i64 pc = 0; w.read(o->header, &pc, 8); w.write(o->header, &(pc = std::max<i64>(0, pc - 1)), 8);
    w.setNote(fo, L"✗ Cerrado y destruido (IopDeleteFile)"); o->dead = true; o->deadClock = w.clock + 0.5;
    i32 refs = (i32)w.fget(dev, L"ReferenceCount") - 1; if (refs < 0) refs = 0; w.fset(dev, L"ReferenceCount", (u64)refs);
    S(w, 1, L"I/O Manager", L"FILE_OBJECT destruido; DEVICE_OBJECT.ReferenceCount = " + std::to_wstring(refs), L"", fo, dev);
    if (Obj* dob = w.obj(dev); dob && refs == 0 && dob->note.find(L"pendiente") != std::wstring::npos) { w.freeRegion(dob->header ? dob->header - 0x20 : dev, L"IoDeleteDevice diferido"); dob->dead = true; S(w, 1, L"I/O Manager", L"Se completa el IoDeleteDevice diferido", L"", 0, dev); }
    if (d && d->unloadPending) {
        i64 tot = 0; for (u64 dv = w.fget(d->driverObject, L"DeviceObject"); dv; dv = w.fget(dv, L"NextDevice")) { if (!w.obj(dv) || w.obj(dv)->dead) break; tot += (i32)w.fget(dv, L"ReferenceCount"); }
        if (tot == 0) CompletePendingUnload(w, *d);
    }
}

// ------------------------------------------------------------------ built-ins de usuario
static std::wstring readStrArg(ExecCtx& c, u64 p, bool wide) { if (!p) return L""; if (wide) return ReadWStrChecked(c, p); auto s = ReadAStrChecked(c, p); return std::wstring(s.begin(), s.end()); }
bool UserBuiltin(ExecCtx& c, const std::wstring& n, const Expr* call, std::vector<Value>& a, Value& out) {
    World& w = c.w; Proc& p = *c.proc;
    auto A = [&](size_t i) -> u64 { if (i >= a.size()) Err(c, n + L": faltan argumentos"); return a[i].v; };
    if (n == L"CreateFileW" || n == L"CreateFileA" || n == L"CreateFile") {
        if (a.size() < 7) Err(c, n + L" necesita 7 argumentos: (ruta, acceso, compartir, seguridad, disposición, flags, plantilla)");
        bool wide = n == L"CreateFileW" || (n == L"CreateFile" && a[0].t && a[0].t->k == Type::Ptr && a[0].t->base && a[0].t->base->isWChar);
        if (n == L"CreateFileW" && a[0].t && a[0].t->k == Type::Ptr && a[0].t->base && a[0].t->base->isChar) Warn(c, L"CreateFileW recibe una cadena ANSI (\"...\"): falta la L delante", L"L\"\\\\\\\\.\\\\Nombre\"");
        std::wstring path = readStrArg(c, A(0), wide);
        w.beginOp(n + L"(L\"" + path + L"\")", c.doc, c.line);
        u64 h = kInvalidHandle;
        try { h = createFile(c, path, (u32)A(1), (u32)A(2), (u32)A(4), (u32)A(5)); }
        catch (...) { w.endOp(0, L"interrumpido", true); throw; }
        bool ok = h != kInvalidHandle;
        S(w, ok ? 1 : 3, L"Usuario", ok ? L"CreateFileW devuelve el handle " + hexw(h) : L"CreateFileW devuelve INVALID_HANDLE_VALUE", ok ? L"" : L"GetLastError() = " + std::to_wstring(p.lastError) + L" (" + Win32ErrorText(p.lastError) + L")", 0, p.eprocess);
        w.endOp(ok ? 0 : p.lastError, ok ? L"handle " + hexw(h) : Win32ErrorText(p.lastError), !ok);
        out = vp(h); return true;
    }
    if (n == L"DeviceIoControl") {
        w.beginOp(L"DeviceIoControl(" + hexw(a.size() > 1 ? a[1].v : 0, 8) + L")", c.doc, c.line);
        try { out = deviceIoControl(c, a); } catch (...) { w.endOp(0, L"interrumpido", true); throw; }
        w.endOp(p.lastError, out.v ? L"TRUE" : L"FALSE — " + Win32ErrorText(p.lastError), !out.v); return true;
    }
    if (n == L"ReadFile" || n == L"WriteFile") {
        w.beginOp(n + L"(" + std::to_wstring(a.size() > 2 ? (u32)a[2].v : 0) + L" bytes)", c.doc, c.line);
        try { out = readWrite(c, a, n == L"WriteFile"); } catch (...) { w.endOp(0, L"interrumpido", true); throw; }
        w.endOp(p.lastError, out.v ? L"TRUE" : L"FALSE — " + Win32ErrorText(p.lastError), !out.v); return true;
    }
    if (n == L"CloseHandle") {
        u64 h = A(0);
        w.beginOp(L"CloseHandle(" + hexw(h) + L")", c.doc, c.line);
        if (!getHandle(p, h)) {
            auto& s = S(w, 3, L"Object Manager", L"NtClose(" + (h == kInvalidHandle ? std::wstring(L"INVALID_HANDLE_VALUE") : hexw(h)) + L") → STATUS_INVALID_HANDLE", L"Handle inexistente o ya cerrado (doble CloseHandle)."); s.fixText = L"Pon el handle a NULL/INVALID_HANDLE_VALUE tras cerrarlo.";
            p.lastError = 6; w.endOp(6, Win32ErrorText(6), true); out = bval(false); return true;
        }
        try { CloseHandleInternal(w, p, h, false); } catch (...) { w.endOp(0, L"interrumpido", true); throw; }
        S(w, 1, L"Usuario", L"CloseHandle devuelve TRUE");
        w.endOp(0, L"TRUE", false); out = bval(true); return true;
    }
    if (n == L"GetLastError") { out = Value::I(p.lastError, TInt(4, false)); return true; }
    if (n == L"SetLastError") { p.lastError = (u32)A(0); out = Value::I(0, TVoid()); return true; }
    if (n == L"printf" || n == L"wprintf" || n == L"_tprintf" || n == L"puts" || n == L"_putws") {
        if (a.empty()) Err(c, n + L": falta el formato");
        bool wide = n[0] == L'w' || n == L"_putws" || (a[0].t && a[0].t->k == Type::Ptr && a[0].t->base && a[0].t->base->isWChar);
        std::wstring f = readStrArg(c, a[0].v, wide);
        std::wstring s = (n == L"puts" || n == L"_putws") ? f + L"\n" : FormatC(c, f, a, 1);
        if (p.console.empty()) p.console.push_back(L"");
        for (wchar_t ch : s) { if (ch == L'\n') p.console.push_back(L""); else p.console.back() += ch; }
        if (p.console.size() > 2000) p.console.erase(p.console.begin(), p.console.begin() + 500);
        out = Value::I(s.size(), TInt(4, true)); return true;
    }
    if (n == L"MessageBoxW" || n == L"MessageBoxA" || n == L"MessageBox") { bool wide = n != L"MessageBoxA"; if (!p.console.empty() && p.console.back().empty()) p.console.pop_back(); p.console.push_back(L"[MessageBox] " + readStrArg(c, A(2), wide) + L": " + readStrArg(c, A(1), wide)); p.console.push_back(L""); out = Value::I(1, TInt(4, true)); return true; }
    if (n == L"Sleep" || n == L"SleepEx") { w.clock += (double)A(0) / 1000.0; out = Value::I(0, TVoid()); return true; }
    if (n == L"GetCurrentProcessId") { out = Value::I(p.pid, TInt(4, false)); return true; }
    if (n == L"GetCurrentThreadId") { out = Value::I(p.tid, TInt(4, false)); return true; }
    if (n == L"GetCurrentProcess") { out = vp(kInvalidHandle); return true; }
    if (n == L"GetProcessHeap") { out = vp(p.heapNext & ~0xFFFFFull); return true; }
    if (n == L"malloc" || n == L"HeapAlloc" || n == L"calloc" || n == L"VirtualAlloc" || n == L"LocalAlloc" || n == L"GlobalAlloc") {
        u64 size = n == L"malloc" ? A(0) : n == L"calloc" ? A(0) * A(1) : n == L"HeapAlloc" ? A(2) : n == L"VirtualAlloc" ? A(1) : A(1);
        if (size > 0x10000000) { out = vp(0); return true; }
        out = vp(UserAlloc(c, size, n + L"(" + std::to_wstring(size) + L") en la línea " + std::to_wstring(c.line)));
        if (n == L"malloc" || n == L"HeapAlloc") { Region* r = w.find(out.v); if (r && !(n == L"HeapAlloc" && (A(1) & 8))) for (auto& b : *r->bytes) b = 0xCD; }
        return true;
    }
    if (n == L"free" || n == L"HeapFree" || n == L"VirtualFree" || n == L"LocalFree" || n == L"GlobalFree") {
        u64 ptr = n == L"HeapFree" ? A(2) : A(0);
        if (!ptr) { out = Value::I(n == L"HeapFree" || n == L"VirtualFree", TInt(4, true)); return true; }
        auto it = w.mem.find(ptr);
        if (it == w.mem.end() || !it->second.user || it->second.kind != L"heap") { ProcCrash pc; pc.status = 0xC0000374; pc.msg = L"Corrupción del heap: " + n + L" de un puntero que no viene de malloc/HeapAlloc (" + w.describeAddr(ptr) + L")"; pc.line = c.line; throw pc; }
        if (it->second.freed) { ProcCrash pc; pc.status = 0xC0000374; pc.msg = L"Doble liberación en el heap de usuario (" + addrw(ptr) + L"): STATUS_HEAP_CORRUPTION"; pc.line = c.line; throw pc; }
        w.freeRegion(ptr, n); out = Value::I(1, TInt(4, true)); return true;
    }
    if (n == L"ExitProcess" || n == L"exit") { ExitProc e; e.code = (u32)A(0); throw e; }
    if (n == L"IsUserAnAdmin") { out = Value::I(p.tok.elevated, TInt(4, true)); return true; }
    if (n == L"sprintf" || n == L"sprintf_s" || n == L"swprintf_s" || n == L"wsprintfW" || n == L"swprintf" || n == L"_snwprintf_s") {
        bool wide = n[0] == L'w' || n.find(L"swprintf") != std::wstring::npos || n == L"_snwprintf_s"; bool sized = n.find(L"_s") != std::wstring::npos || n == L"swprintf";
        size_t fi = sized ? 2 : 1; u64 d = A(0), cap = sized ? A(1) : ~0ull;
        std::wstring s = FormatC(c, readStrArg(c, A(fi), wide), a, fi + 1);
        int cs = wide ? 2 : 1; if (s.size() + 1 > cap) { ProcCrash pc; pc.status = 0xC0000409; pc.msg = n + L": la cadena no cabe en el destino (" + std::to_wstring(cap) + L"): el CRT aborta (invalid parameter handler)."; pc.line = c.line; throw pc; }
        for (size_t i = 0; i < s.size(); i++) WriteU(c, d + i * cs, (u16)s[i], cs); WriteU(c, d + s.size() * cs, 0, cs);
        out = Value::I(s.size(), TInt(4, true)); return true;
    }
    return false;
}

// ------------------------------------------------------------------ scripts
static std::wstring scriptPrelude(World& w) {
    std::wstring pre = w.sharedHeader + L"\n";
    for (auto& d : w.drvs) {
        auto lines = splitw(d->source, L'\n');
        for (size_t i = 0; i < lines.size(); i++) {
            std::wstring l = trimw(lines[i]);
            if (!startsw(l, L"#define")) continue;
            std::wstring full = l; while (!full.empty() && full.back() == L'\\' && i + 1 < lines.size()) { full.pop_back(); full += L" " + trimw(lines[++i]); }
            if (full.find(L"CTL_CODE") != std::wstring::npos || full.find(L"IOCTL_") != std::wstring::npos) pre += full + L"\n";
        }
    }
    return pre;
}
void World::resetScript(Proc& p) {
    auto pre = ParseUnit(scriptPrelude(*this), false, shared.get(), false);
    p.unit = ParseUnit(p.script, true, pre.get(), false);
    p.pc = 0; p.globals = Scope(); p.literals.clear(); p.running = p.hung = p.crashed = p.finished = false; p.exitHang = false;
    p.usp = p.stackTop - 0x200; p.rdataNext = p.imageBase + 0x2000; p.console.clear();
    p.stmtStatus.assign(p.unit->script.size(), L"");
    if (Region* r = find(p.stackBase)) std::fill(r->bytes->begin(), r->bytes->end(), 0);
    if (Region* r = find(p.imageBase + 0x2000)) std::fill(r->bytes->begin(), r->bytes->end(), 0);
}
static void processExit(World& w, Proc& p, u32 code, bool crashed) {
    w.beginOp(p.name + L": fin del proceso (código " + hexw(code) + L")", L"proc:" + p.name, 0);
    S(w, 0, L"Kernel", L"PspExitProcess: se destruye la tabla de handles", L"El kernel cierra todos los handles que el programa dejó abiertos; los drivers reciben IRP_MJ_CLEANUP e IRP_MJ_CLOSE.", p.eprocess, p.handleTable);
    std::vector<u64> hs; for (auto& h : p.handles) hs.push_back(h.first);
    if (!hs.empty() && !crashed) S(w, 2, L"Análisis", L"El programa terminó con " + std::to_wstring(hs.size()) + L" handle(s) sin cerrar", L"No es un error grave (el kernel los cierra), pero conviene llamar a CloseHandle.").fixText = L"CloseHandle(h);";
    try { for (u64 h : hs) CloseHandleInternal(w, p, h, true); }
    catch (BugCheckThrow&) { w.endOp(0, L"BSOD", true); return; }
    catch (HangThrow& h) { S(w, 3, L"Kernel", L"El proceso no puede terminar", h.msg); w.endOp(0, L"colgado", true); p.hung = true; return; }
    if (p.exitHang) { S(w, 3, L"Kernel", L"El proceso NO puede terminar: hay IRPs sin completar en la IrpList de su hilo", L"Queda como proceso zombi (visible en el Administrador de tareas, imposible de matar) hasta reiniciar. Causa: una rutina de despacho no llamó a IoCompleteRequest.", p.ethread, w.lastIrp); w.endOp(0, L"zombi", true); p.hung = true; return; }
    w.fset(p.eprocess, L"ExitStatus", code);
    S(w, 1, L"Kernel", p.name + L" terminó", L"ExitStatus = " + hexw(code));
    w.endOp(code, L"terminado", crashed);
}
bool World::stepScript(Proc& p) {
    World& w = *this;
    if (bsod.active || p.finished || p.crashed || p.hung) return false;
    if (!p.unit) resetScript(p);
    for (auto& dg : p.unit->diags) if (dg.sev == 2) {
        beginOp(p.name + L": el script no compila", L"proc:" + p.name, dg.line);
        auto& s = step(3, L"Compilador", L"Línea " + std::to_wstring(dg.line) + L": " + dg.msg, dg.fix); s.doc = L"proc:" + p.name; s.line = dg.line; s.fixText = dg.fix;
        endOp(0, L"no compila", true); return false;
    }
    if (p.pc >= p.unit->script.size()) { if (!p.finished) { p.finished = true; processExit(w, p, 0, false); } return false; }
    const Stmt* s = p.unit->script[p.pc].get();
    ExecCtx c(w); c.proc = &p; c.kernel = false; c.unit = p.unit.get(); c.globals = &p.globals; c.doc = L"proc:" + p.name;
    c.stackLow = p.stackBase; c.sp = p.usp; c.line = s->line;
    p.running = true;
    size_t opsBefore = ops.size();
    std::wstring status = L"ok";
    try { Exec(c, s); }
    catch (ReturnEx&) { p.pc = p.unit->script.size(); }
    catch (ExitProc& e) { p.usp = c.sp; p.pc = p.unit->script.size(); p.stmtStatus[std::min(p.pc - 1, p.stmtStatus.size() - 1)] = L"ok"; p.finished = true; processExit(w, p, e.code, false); return false; }
    catch (BugCheckThrow&) { status = L"error"; if (curOp) endOp(0, L"BSOD", true); }
    catch (RtError& e) {
        if (curOp) endOp(0, L"error", true);
        beginOp(p.name + L": error en la línea " + std::to_wstring(e.line), c.doc, e.line);
        auto& st = step(3, L"Usuario", e.msg, LineText(c, e.line)); st.doc = c.doc; st.line = e.line; st.fixText = e.fix;
        endOp(0, L"error", true); status = L"error";
        if (p.pc < p.stmtStatus.size()) p.stmtStatus[p.pc] = status;
        p.running = false; return false;      // no avanza: se puede corregir y repetir
    }
    catch (ProcCrash& pc) {
        if (curOp) endOp(0, L"excepción", true);
        beginOp(p.name + L": excepción no controlada", c.doc, pc.line);
        auto& st = step(3, L"Usuario", L"Excepción " + NtStatusText(pc.status) + L" en la línea " + std::to_wstring(pc.line), pc.msg); st.doc = c.doc; st.line = pc.line;
        step(0, L"Usuario", L"WerFault.exe: «" + p.name + L" dejó de funcionar»", L"El proceso termina con código " + hexw(pc.status) + L". Solo muere el proceso: el sistema sigue en pie (a diferencia de un fallo en el driver).");
        endOp(pc.status, L"crash", true);
        p.crashed = true; status = L"error";
        if (p.pc < p.stmtStatus.size()) p.stmtStatus[p.pc] = status;
        processExit(w, p, pc.status, true);
        p.running = false; return false;
    }
    catch (HangThrow& h) {
        if (curOp) { step(3, L"Kernel", L"El hilo queda bloqueado", h.msg); endOp(0, L"colgado", true); }
        else { beginOp(p.name + L": colgado", c.doc, c.line); step(3, L"Usuario", L"El hilo queda bloqueado", h.msg); endOp(0, L"colgado", true); }
        p.hung = true; status = L"error";
    }
    catch (SehRaise& r) {
        ProcCrash pc; pc.status = r.status; pc.msg = r.msg; pc.line = r.line;
        beginOp(p.name + L": excepción no controlada", c.doc, r.line); step(3, L"Usuario", L"Excepción " + NtStatusText(r.status), r.msg); endOp(r.status, L"crash", true);
        p.crashed = true; status = L"error";
    }
    p.usp = c.sp;
    if (curOp) { curOp->doc = c.doc; curOp->line = s->line; curOp->title = p.name + L": " + LineText(c, s->line); endOp(0, L"avisos", false); }
    if (status == L"ok" && ops.size() == opsBefore) {
        // sentencia sin llamadas al sistema: también se muestra en el flujo
        beginOp(p.name + L": " + LineText(c, s->line), c.doc, s->line);
        std::wstring detail = L"Se ejecuta íntegramente en modo usuario, sin entrar en el kernel.";
        if (s->k == SK::Decl) for (auto& d : s->decls) {
            auto it = p.globals.vars.find(d.name);
            if (it != p.globals.vars.end()) {
                detail += L"\n«" + d.name + L"» (" + d.t->str() + L", " + std::to_wstring(TypeSize(d.t)) + L" bytes) en la pila del hilo: " + addrw(it->second.addr);
                if (d.t->k == Type::Ptr || (d.t->k == Type::Int && d.t->size <= 8)) { u64 v = 0; read(it->second.addr, &v, d.t->k == Type::Ptr ? 8 : d.t->size); detail += L" = " + hexw(v); }
            }
        }
        auto& st = step(1, L"Usuario", L"Sentencia ejecutada en modo usuario", detail, 0, 0); st.doc = c.doc; st.line = s->line;
        endOp(0, L"ok", false);
    }
    if (status == L"ok") for (size_t i = opsBefore; i < ops.size(); i++) { if (ops[i].failed) status = L"error"; else { for (auto& st : ops[i].steps) if (st.kind == 2 && status == L"ok") status = L"aviso"; } }
    if (p.pc < p.stmtStatus.size()) p.stmtStatus[p.pc] = status;
    p.running = false;
    if (bsod.active) return false;
    if (p.hung || p.crashed) return false;
    p.pc++;
    if (onChange) onChange();
    return true;
}
void ScriptStepAll(World& w, Proc& p) { int guard = 0; while (w.stepScript(p) && ++guard < 10000) {} }
}
