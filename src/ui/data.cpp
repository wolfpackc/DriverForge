// DriverForge — plantillas de escenarios, fragmentos de código y firmas de API
#include "app.h"

// ======================================================================= plantillas
#include "tpl_sources.h"

static Scenario mk(const std::wstring& name, const std::wstring& notes, std::vector<DrvDef> d, std::vector<ProcDef> p, const std::wstring& hdr = L"") {
    Scenario s; s.name = name; s.notes = notes; s.drivers = std::move(d); s.procs = std::move(p); s.header = hdr; return s;
}
static ProcDef pd(const std::wstring& n, const std::wstring& preset, const std::wstring& script, const std::wstring& user = L"") { ProcDef x; x.name = n; x.preset = preset; x.script = script; x.user = user; return x; }
std::vector<Template>& Templates() {
    static std::vector<Template> v;
    if (!v.empty()) return v;
    auto add = [&](const std::wstring& t, const std::wstring& d, Scenario s) { Template x; x.title = t; x.desc = d; x.sc = std::move(s); x.sc.name = t; v.push_back(std::move(x)); };
    add(L"Hola, driver: IOCTL de eco", L"Lo básico: DriverEntry, IoCreateDevice, enlace simbólico, CREATE/CLOSE y un IOCTL METHOD_BUFFERED que devuelve el texto en mayúsculas. Pulsa «sc start Hello» y luego ▶.",
        mk(L"", L"", { { L"Hello", kHelloDrv } }, { pd(L"cliente.exe", L"user", kHelloCli) }));
    add(L"Lectura y escritura (DO_BUFFERED_IO)", L"WriteFile/ReadFile: IRP_MJ_WRITE/READ, SystemBuffer y la DeviceExtension como almacenamiento del driver.",
        mk(L"", L"", { { L"Buzon", kRwDrv } }, { pd(L"buzon_cli.exe", L"user", kRwCli) }));
    add(L"Seguridad: SDDL, tokens e integridad", L"IoCreateDeviceSecure con un SDDL, el SRM evaluando tres tokens distintos (usuario, administrador elevado y sandbox de integridad baja) y un IOCTL que exige FILE_WRITE_ACCESS.",
        mk(L"", L"", { { L"Guardian", kSecDrv } }, { pd(L"usuario.exe", L"user", kSecUser), pd(L"admin.exe", L"admin", kSecAdmin, L"DESKTOP-7Q2M4KD\\admin"), pd(L"sandbox.exe", L"low", kSecLow) }, kSecHdr));
    add(L"METHOD_NEITHER: inseguro frente a seguro", L"El driver recibe punteros de usuario sin validar. Con __try + ProbeForRead la excepción se captura; sin ellos, pantallazo azul 0x3B.",
        mk(L"", L"", { { L"Lector", kNeitherDrv } }, { pd(L"atacante.exe", L"user", kNeitherCli) }));
    add(L"Errores clásicos (fugas, IRP sin completar, pool)", L"Information mayor que el búfer (pisa variables vecinas), IRP sin IoCompleteRequest (proceso zombi) y desbordamiento de pool (BAD_POOL_HEADER).",
        mk(L"", L"", { { L"Errores", kBugsDrv } }, { pd(L"pruebas.exe", L"user", kBugsCli) }, kBugsHdr));
    add(L"Olvidé el enlace simbólico", L"CreateFile(\"\\\\.\\Olvido\") falla con ERROR_FILE_NOT_FOUND. Verás el análisis del Object Manager, un arreglo rápido y las rutas \\Device\\… y GLOBALROOT.",
        mk(L"", L"", { { L"Olvido", kNoLinkDrv } }, { pd(L"cliente.exe", L"user", kNoLinkCli) }));
    add(L"Contexto por apertura (FsContext) y CLEANUP/CLOSE", L"Cada CreateFile crea un FILE_OBJECT distinto: el driver cuelga su propio contexto en FsContext y lo libera en IRP_MJ_CLOSE.",
        mk(L"", L"", { { L"Contador", kCtxDrv } }, { pd(L"contador_cli.exe", L"user", kCtxCli) }));
    add(L"E/S directa: METHOD_OUT_DIRECT y MDL", L"El I/O manager bloquea el búfer del usuario con un MDL y el driver escribe en él a través de una dirección de sistema.",
        mk(L"", L"", { { L"Espejo", kMdlDrv } }, { pd(L"espejo_cli.exe", L"user", kMdlCli) }));
    add(L"Varios drivers y procesos", L"Dos drivers cargados a la vez y tres procesos con tokens distintos usando ambos.",
        mk(L"", L"", { { L"Hello", kHelloDrv }, { L"Contador", kCtxDrv } }, { pd(L"cliente.exe", L"user", kHelloCli), pd(L"contador_cli.exe", L"user", kCtxCli), pd(L"admin.exe", L"admin", std::wstring(LR"C(HANDLE h = CreateFileW(L"\\\\.\\Hello", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
HANDLE c = CreateFileW(L"\\\\.\\Contador", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
printf("Hello=%p Contador=%p\n", h, c);
CloseHandle(h);
CloseHandle(c);
)C"), L"DESKTOP-7Q2M4KD\\admin") }));
    add(L"Lienzo en blanco", L"Un driver mínimo y un proceso vacío para empezar desde cero con los fragmentos del panel izquierdo.",
        mk(L"", L"", { { L"MiDriver", kBlankDrv } }, { pd(L"cliente.exe", L"user", L"// Escribe aquí las llamadas de modo usuario (o arrastra fragmentos)\n") }));
    // plantillas del usuario
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW((TemplatesDir() + L"\\*.dfs").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do { std::wstring p = TemplatesDir() + L"\\" + fd.cFileName; Scenario s; if (LoadScenario(p, s)) { Template t; t.title = s.name; t.desc = s.notes; t.sc = s; t.user = true; t.file = p; v.push_back(t); } } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return v;
}

// ======================================================================= fragmentos
const std::vector<Snippet>& Snippets() {
    static std::vector<Snippet> v;
    if (!v.empty()) return v;
    auto D = [&](const wchar_t* g, const wchar_t* t, const wchar_t* d, const wchar_t* c, bool full = false) { Snippet s; s.group = g; s.title = t; s.desc = d; s.code = c; s.scope = 0; s.full = full; v.push_back(s); };
    auto U = [&](const wchar_t* g, const wchar_t* t, const wchar_t* d, const wchar_t* c, bool full = false) { Snippet s; s.group = g; s.title = t; s.desc = d; s.code = c; s.scope = 1; s.full = full; v.push_back(s); };
    D(L"Plantillas completas", L"Driver completo con IOCTL", L"Dispositivo + enlace + CREATE/CLOSE + DEVICE_CONTROL + Unload", kHelloDrv, true);
    D(L"Plantillas completas", L"Driver de lectura/escritura", L"DO_BUFFERED_IO con IRP_MJ_READ e IRP_MJ_WRITE", kRwDrv, true);
    D(L"Plantillas completas", L"Driver mínimo", L"Solo DriverEntry y DriverUnload", kBlankDrv, true);
    D(L"Esqueleto", L"DriverEntry", L"Punto de entrada: crea el dispositivo y registra las rutinas", LR"C(NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    DriverObject->DriverUnload = MiUnload;
    return STATUS_SUCCESS;
}
)C");
    D(L"Esqueleto", L"DriverUnload", L"Deshace lo que hizo DriverEntry (enlace + dispositivo)", LR"C(VOID MiUnload(PDRIVER_OBJECT DriverObject)
{
    UNICODE_STRING enlace = RTL_CONSTANT_STRING(L"\\??\\MiDispositivo");
    IoDeleteSymbolicLink(&enlace);
    IoDeleteDevice(DriverObject->DeviceObject);
}
)C");
    D(L"Dispositivo", L"IoCreateDevice + enlace simbólico", L"Dispositivo en \\Device y enlace en \\??; con limpieza si falla", LR"C(    UNICODE_STRING nombre = RTL_CONSTANT_STRING(L"\\Device\\MiDispositivo");
    UNICODE_STRING enlace = RTL_CONSTANT_STRING(L"\\??\\MiDispositivo");
    PDEVICE_OBJECT dispositivo = NULL;
    NTSTATUS status = IoCreateDevice(DriverObject, 0, &nombre, FILE_DEVICE_UNKNOWN,
                                     FILE_DEVICE_SECURE_OPEN, FALSE, &dispositivo);
    if (!NT_SUCCESS(status)) return status;
    status = IoCreateSymbolicLink(&enlace, &nombre);
    if (!NT_SUCCESS(status)) { IoDeleteDevice(dispositivo); return status; }
    dispositivo->Flags |= DO_BUFFERED_IO;
)C");
    D(L"Dispositivo", L"IoCreateDeviceSecure (solo admins)", L"SDDL: SYSTEM y Administradores con acceso total; nadie más", LR"C(    UNICODE_STRING sddl = RTL_CONSTANT_STRING(L"D:P(A;;GA;;;SY)(A;;GA;;;BA)");
    status = IoCreateDeviceSecure(DriverObject, 0, &nombre, FILE_DEVICE_UNKNOWN,
                                  FILE_DEVICE_SECURE_OPEN, FALSE, &sddl, NULL, &dispositivo);
)C");
    D(L"Dispositivo", L"Registrar rutinas de despacho", L"MajorFunction para CREATE, CLOSE y DEVICE_CONTROL", LR"C(    DriverObject->MajorFunction[IRP_MJ_CREATE] = MiCreateClose;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = MiCreateClose;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = MiDeviceControl;
    DriverObject->DriverUnload = MiUnload;
)C");
    D(L"Despacho", L"CREATE/CLOSE", L"Acepta aperturas y cierres completando el IRP", LR"C(NTSTATUS MiCreateClose(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}
)C");
    D(L"Despacho", L"DEVICE_CONTROL con switch", L"Rutina IOCTL con completado único al final", LR"C(NTSTATUS MiDeviceControl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION pila = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS status = STATUS_SUCCESS;
    ULONG_PTR bytes = 0;
    UNREFERENCED_PARAMETER(DeviceObject);
    switch (pila->Parameters.DeviceIoControl.IoControlCode) {
    case IOCTL_MI_OPERACION:
        // ... trabajo ...
        break;
    default:
        status = STATUS_INVALID_DEVICE_REQUEST;
        break;
    }
    Irp->IoStatus.Status = status;
    Irp->IoStatus.Information = bytes;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return status;
}
)C");
    D(L"Despacho", L"Rutina READ (DO_BUFFERED_IO)", L"Copia datos al SystemBuffer respetando Parameters.Read.Length", LR"C(NTSTATUS MiRead(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION pila = IoGetCurrentIrpStackLocation(Irp);
    ULONG len = pila->Parameters.Read.Length;
    const char datos[] = "datos del driver";
    ULONG n = len < sizeof(datos) ? len : sizeof(datos);
    UNREFERENCED_PARAMETER(DeviceObject);
    RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, datos, n);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = n;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}
)C");
    D(L"IOCTL", L"Definir un IOCTL (CTL_CODE)", L"Tipo, función (≥ 0x800), método y acceso requerido", L"#define IOCTL_MI_OPERACION CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_ANY_ACCESS)\n");
    D(L"IOCTL", L"Caso METHOD_BUFFERED con validación", L"Comprueba tamaños antes de tocar el SystemBuffer", LR"C(    case IOCTL_MI_OPERACION: {
        ULONG entrada = pila->Parameters.DeviceIoControl.InputBufferLength;
        ULONG salida = pila->Parameters.DeviceIoControl.OutputBufferLength;
        PVOID buf = Irp->AssociatedIrp.SystemBuffer;
        if (entrada < sizeof(ULONG) || salida < sizeof(ULONG)) { status = STATUS_BUFFER_TOO_SMALL; break; }
        *(PULONG)buf = *(PULONG)buf + 1;
        bytes = sizeof(ULONG);
        break;
    }
)C");
    D(L"IOCTL", L"Caso METHOD_NEITHER seguro", L"__try + ProbeForRead sobre Type3InputBuffer", LR"C(    case IOCTL_MI_OPERACION: {
        PULONG p = (PULONG)pila->Parameters.DeviceIoControl.Type3InputBuffer;
        __try {
            ProbeForRead(p, sizeof(ULONG), sizeof(ULONG));
            DbgPrint("valor = %lu\n", *p);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            status = GetExceptionCode();
        }
        break;
    }
)C");
    D(L"IOCTL", L"Caso METHOD_OUT_DIRECT (MDL)", L"MmGetSystemAddressForMdlSafe sobre Irp->MdlAddress", LR"C(    case IOCTL_MI_OPERACION: {
        PUCHAR destino = (PUCHAR)MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority);
        if (!destino) { status = STATUS_INSUFFICIENT_RESOURCES; break; }
        RtlFillMemory(destino, pila->Parameters.DeviceIoControl.OutputBufferLength, 'X');
        bytes = pila->Parameters.DeviceIoControl.OutputBufferLength;
        break;
    }
)C");
    D(L"Memoria", L"ExAllocatePool2 + comprobación", L"Reserva no paginada a cero con etiqueta", LR"C(    PVOID mem = ExAllocatePool2(POOL_FLAG_NON_PAGED, 64, 'gaTM');
    if (mem == NULL) return STATUS_INSUFFICIENT_RESOURCES;
)C");
    D(L"Memoria", L"ExFreePoolWithTag", L"Libera con la misma etiqueta y anula el puntero", L"    ExFreePoolWithTag(mem, 'gaTM');\n    mem = NULL;\n");
    D(L"Memoria", L"Contexto por apertura (FsContext)", L"Guarda datos propios en el FILE_OBJECT en IRP_MJ_CREATE", LR"C(    PVOID ctx = ExAllocatePool2(POOL_FLAG_NON_PAGED, 16, 'xtCM');
    if (ctx) pila->FileObject->FsContext = ctx;
)C");
    D(L"Sincronización", L"Spinlock", L"Protege datos compartidos (sube a DISPATCH_LEVEL)", LR"C(    KSPIN_LOCK cerrojo;
    KIRQL anterior;
    KeInitializeSpinLock(&cerrojo);
    KeAcquireSpinLock(&cerrojo, &anterior);
    // ... sección crítica breve, sin memoria paginada ...
    KeReleaseSpinLock(&cerrojo, anterior);
)C");
    D(L"Depuración", L"DbgPrintEx", L"Mensaje visible con el filtro por defecto (nivel ERROR)", L"    DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, \"MiDriver: valor %lu\\n\", 0);\n");
    D(L"Depuración", L"KdPrint", L"Solo en compilaciones de depuración (DBG)", L"    KdPrint((\"MiDriver: paso por aqui\\n\"));\n");
    D(L"Errores para aprender", L"Doble IoCompleteRequest", L"Provoca MULTIPLE_IRP_COMPLETE_REQUESTS (0x44)", L"    IoCompleteRequest(Irp, IO_NO_INCREMENT);\n    IoCompleteRequest(Irp, IO_NO_INCREMENT);\n");
    D(L"Errores para aprender", L"Puntero de usuario sin validar", L"Desreferencia directa de Type3InputBuffer", L"    ULONG v = *(PULONG)pila->Parameters.DeviceIoControl.Type3InputBuffer;\n");
    D(L"Errores para aprender", L"Desbordamiento de pool", L"Copia más bytes que la reserva", L"    PUCHAR b = (PUCHAR)ExAllocatePool2(POOL_FLAG_NON_PAGED, 4, 'gaTM');\n    RtlFillMemory(b, 32, 0x41);\n");
    U(L"Plantillas completas", L"Cliente completo", L"Abrir, IOCTL, mostrar resultado y cerrar", kHelloCli, true);
    U(L"Abrir y cerrar", L"CreateFileW (\\\\.\\Nombre)", L"Abre el dispositivo a través de su enlace simbólico", L"HANDLE h = CreateFileW(L\"\\\\\\\\.\\\\MiDispositivo\", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);\n");
    U(L"Abrir y cerrar", L"Comprobar INVALID_HANDLE_VALUE", L"Muestra el error si CreateFile falla", L"if (h == INVALID_HANDLE_VALUE) printf(\"CreateFile fallo: %lu\\n\", GetLastError());\n");
    U(L"Abrir y cerrar", L"Abrir por GLOBALROOT", L"Sin enlace simbólico, directamente \\Device\\Nombre", L"HANDLE g = CreateFileW(L\"\\\\\\\\.\\\\GLOBALROOT\\\\Device\\\\MiDispositivo\", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);\n");
    U(L"Abrir y cerrar", L"CloseHandle", L"Cierra el handle (CLEANUP + CLOSE en el driver)", L"CloseHandle(h);\n");
    U(L"Peticiones", L"DeviceIoControl", L"Envía un IOCTL con búfer de entrada y de salida", L"char entrada[16] = \"hola\";\nchar salida[16] = { 0 };\nDWORD bytes = 0;\nBOOL ok = DeviceIoControl(h, IOCTL_MI_OPERACION, entrada, sizeof(entrada), salida, sizeof(salida), &bytes, NULL);\n");
    U(L"Peticiones", L"WriteFile", L"IRP_MJ_WRITE", L"char datos[] = \"datos\";\nDWORD escritos = 0;\nWriteFile(h, datos, sizeof(datos), &escritos, NULL);\n");
    U(L"Peticiones", L"ReadFile", L"IRP_MJ_READ", L"char leido[64] = { 0 };\nDWORD leidos = 0;\nReadFile(h, leido, sizeof(leido), &leidos, NULL);\n");
    U(L"Peticiones", L"Mostrar el error", L"GetLastError tras una llamada fallida", L"printf(\"resultado: error %lu\\n\", GetLastError());\n");
    return v;
}

// ======================================================================= firmas de API
const std::vector<ApiSig>& ApiSigs() {
    static std::vector<ApiSig> v;
    if (!v.empty()) return v;
    auto S = [&](int scope, const wchar_t* n, const wchar_t* ret, const wchar_t* d, std::vector<std::pair<std::wstring, std::wstring>> p, std::vector<std::vector<std::wstring>> s = {}) { ApiSig a; a.scope = scope; a.name = n; a.ret = ret; a.desc = d; a.params = p; a.sugg = s; a.sugg.resize(a.params.size()); v.push_back(a); };
    S(1, L"CreateFileW", L"HANDLE", L"Abre un dispositivo o archivo. Para un driver: L\"\\\\\\\\.\\\\Nombre\" (enlace en \\GLOBAL??).",
      { { L"LPCWSTR", L"lpFileName" }, { L"DWORD", L"dwDesiredAccess" }, { L"DWORD", L"dwShareMode" }, { L"LPSECURITY_ATTRIBUTES", L"lpSecurityAttributes" }, { L"DWORD", L"dwCreationDisposition" }, { L"DWORD", L"dwFlagsAndAttributes" }, { L"HANDLE", L"hTemplateFile" } },
      { { L"L\"\\\\\\\\.\\\\Hello\"", L"L\"\\\\\\\\.\\\\GLOBALROOT\\\\Device\\\\Hello\"" }, { L"GENERIC_READ | GENERIC_WRITE", L"GENERIC_READ", L"GENERIC_WRITE", L"0", L"FILE_READ_DATA", L"MAXIMUM_ALLOWED" }, { L"0", L"FILE_SHARE_READ", L"FILE_SHARE_READ | FILE_SHARE_WRITE" }, { L"NULL" }, { L"OPEN_EXISTING", L"OPEN_ALWAYS", L"CREATE_NEW" }, { L"FILE_ATTRIBUTE_NORMAL", L"0", L"FILE_FLAG_OVERLAPPED" }, { L"NULL" } });
    S(1, L"DeviceIoControl", L"BOOL", L"Envía un IOCTL al driver (IRP_MJ_DEVICE_CONTROL).",
      { { L"HANDLE", L"hDevice" }, { L"DWORD", L"dwIoControlCode" }, { L"LPVOID", L"lpInBuffer" }, { L"DWORD", L"nInBufferSize" }, { L"LPVOID", L"lpOutBuffer" }, { L"DWORD", L"nOutBufferSize" }, { L"LPDWORD", L"lpBytesReturned" }, { L"LPOVERLAPPED", L"lpOverlapped" } },
      { { L"h" }, { L"IOCTL_" }, { L"entrada", L"NULL" }, { L"sizeof(entrada)", L"0" }, { L"salida", L"NULL" }, { L"sizeof(salida)", L"0" }, { L"&bytes" }, { L"NULL" } });
    S(1, L"ReadFile", L"BOOL", L"Lee del dispositivo (IRP_MJ_READ).", { { L"HANDLE", L"hFile" }, { L"LPVOID", L"lpBuffer" }, { L"DWORD", L"nNumberOfBytesToRead" }, { L"LPDWORD", L"lpNumberOfBytesRead" }, { L"LPOVERLAPPED", L"lpOverlapped" } }, { { L"h" }, {}, { L"sizeof(buffer)" }, { L"&leidos" }, { L"NULL" } });
    S(1, L"WriteFile", L"BOOL", L"Escribe en el dispositivo (IRP_MJ_WRITE).", { { L"HANDLE", L"hFile" }, { L"LPCVOID", L"lpBuffer" }, { L"DWORD", L"nNumberOfBytesToWrite" }, { L"LPDWORD", L"lpNumberOfBytesWritten" }, { L"LPOVERLAPPED", L"lpOverlapped" } }, { { L"h" }, {}, { L"sizeof(datos)" }, { L"&escritos" }, { L"NULL" } });
    S(1, L"CloseHandle", L"BOOL", L"Cierra el handle: el driver recibe IRP_MJ_CLEANUP y después IRP_MJ_CLOSE.", { { L"HANDLE", L"hObject" } }, { { L"h" } });
    S(1, L"GetLastError", L"DWORD", L"Código de error Win32 del hilo (traducido del NTSTATUS).", {});
    S(1, L"printf", L"int", L"Escribe en la consola del proceso.", { { L"const char*", L"format" }, { L"...", L"" } }, { { L"\"%lu\\n\"", L"\"%s\\n\"", L"\"%p\\n\"" }, {} });
    S(0, L"IoCreateDevice", L"NTSTATUS", L"Crea un DEVICE_OBJECT (con DO_DEVICE_INITIALIZING hasta que termine DriverEntry).",
      { { L"PDRIVER_OBJECT", L"DriverObject" }, { L"ULONG", L"DeviceExtensionSize" }, { L"PUNICODE_STRING", L"DeviceName" }, { L"DEVICE_TYPE", L"DeviceType" }, { L"ULONG", L"DeviceCharacteristics" }, { L"BOOLEAN", L"Exclusive" }, { L"PDEVICE_OBJECT*", L"DeviceObject" } },
      { { L"DriverObject" }, { L"0", L"sizeof(DEVICE_EXTENSION)" }, { L"&nombre" }, { L"FILE_DEVICE_UNKNOWN" }, { L"FILE_DEVICE_SECURE_OPEN", L"0" }, { L"FALSE", L"TRUE" }, { L"&dispositivo" } });
    S(0, L"IoCreateDeviceSecure", L"NTSTATUS", L"Como IoCreateDevice pero con un descriptor de seguridad en SDDL (wdmsec.h).",
      { { L"PDRIVER_OBJECT", L"DriverObject" }, { L"ULONG", L"DeviceExtensionSize" }, { L"PUNICODE_STRING", L"DeviceName" }, { L"DEVICE_TYPE", L"DeviceType" }, { L"ULONG", L"DeviceCharacteristics" }, { L"BOOLEAN", L"Exclusive" }, { L"PCUNICODE_STRING", L"DefaultSDDLString" }, { L"LPCGUID", L"DeviceClassGuid" }, { L"PDEVICE_OBJECT*", L"DeviceObject" } },
      { { L"DriverObject" }, { L"0" }, { L"&nombre" }, { L"FILE_DEVICE_UNKNOWN" }, { L"FILE_DEVICE_SECURE_OPEN" }, { L"FALSE" }, { L"&sddl" }, { L"NULL" }, { L"&dispositivo" } });
    S(0, L"IoCreateSymbolicLink", L"NTSTATUS", L"Crea un enlace del Object Manager (\\??\\Nombre → \\Device\\Nombre).", { { L"PUNICODE_STRING", L"SymbolicLinkName" }, { L"PUNICODE_STRING", L"DeviceName" } }, { { L"&enlace" }, { L"&nombre" } });
    S(0, L"IoDeleteSymbolicLink", L"NTSTATUS", L"Borra el enlace (en DriverUnload).", { { L"PUNICODE_STRING", L"SymbolicLinkName" } }, { { L"&enlace" } });
    S(0, L"IoDeleteDevice", L"VOID", L"Borra el DEVICE_OBJECT (y su DeviceExtension).", { { L"PDEVICE_OBJECT", L"DeviceObject" } }, { { L"DriverObject->DeviceObject" } });
    S(0, L"IoCompleteRequest", L"VOID", L"Devuelve el IRP al I/O manager. EXACTAMENTE una vez por IRP.", { { L"PIRP", L"Irp" }, { L"CCHAR", L"PriorityBoost" } }, { { L"Irp" }, { L"IO_NO_INCREMENT" } });
    S(0, L"IoGetCurrentIrpStackLocation", L"PIO_STACK_LOCATION", L"Parámetros de la petición para este driver.", { { L"PIRP", L"Irp" } }, { { L"Irp" } });
    S(0, L"IoMarkIrpPending", L"VOID", L"Obligatorio antes de devolver STATUS_PENDING.", { { L"PIRP", L"Irp" } }, { { L"Irp" } });
    S(0, L"RtlInitUnicodeString", L"VOID", L"Inicializa un UNICODE_STRING que apunta a la cadena (no copia).", { { L"PUNICODE_STRING", L"DestinationString" }, { L"PCWSTR", L"SourceString" } }, { { L"&nombre" }, { L"L\"\\\\Device\\\\Hello\"" } });
    S(0, L"ExAllocatePool2", L"PVOID", L"Reserva pool (a cero salvo POOL_FLAG_UNINITIALIZED). Devuelve NULL si falla.", { { L"POOL_FLAGS", L"Flags" }, { L"SIZE_T", L"NumberOfBytes" }, { L"ULONG", L"Tag" } }, { { L"POOL_FLAG_NON_PAGED", L"POOL_FLAG_PAGED", L"POOL_FLAG_NON_PAGED | POOL_FLAG_UNINITIALIZED" }, { L"64" }, { L"'gaTM'" } });
    S(0, L"ExFreePoolWithTag", L"VOID", L"Libera una reserva de pool.", { { L"PVOID", L"P" }, { L"ULONG", L"Tag" } }, { { L"mem" }, { L"'gaTM'" } });
    S(0, L"ProbeForRead", L"VOID", L"Comprueba que un rango está en el espacio de usuario (lanza excepción: usar dentro de __try).", { { L"volatile VOID*", L"Address" }, { L"SIZE_T", L"Length" }, { L"ULONG", L"Alignment" } }, { { L"p" }, { L"sizeof(ULONG)" }, { L"1", L"sizeof(ULONG)" } });
    S(0, L"ProbeForWrite", L"VOID", L"Como ProbeForRead y además comprueba que es escribible.", { { L"volatile VOID*", L"Address" }, { L"SIZE_T", L"Length" }, { L"ULONG", L"Alignment" } }, { { L"p" }, { L"len" }, { L"1" } });
    S(0, L"MmGetSystemAddressForMdlSafe", L"PVOID", L"Dirección de sistema del búfer descrito por el MDL.", { { L"PMDL", L"Mdl" }, { L"ULONG", L"Priority" } }, { { L"Irp->MdlAddress" }, { L"NormalPagePriority", L"NormalPagePriority | MdlMappingNoExecute" } });
    S(0, L"DbgPrint", L"ULONG", L"Mensaje para el depurador / DebugView.", { { L"PCSTR", L"Format" }, { L"...", L"" } }, { { L"\"MiDriver: %lu\\n\"" }, {} });
    S(0, L"DbgPrintEx", L"ULONG", L"Mensaje con componente y nivel (el filtro por defecto solo muestra ERROR).", { { L"ULONG", L"ComponentId" }, { L"ULONG", L"Level" }, { L"PCSTR", L"Format" }, { L"...", L"" } }, { { L"DPFLTR_IHVDRIVER_ID" }, { L"DPFLTR_ERROR_LEVEL", L"DPFLTR_INFO_LEVEL" }, { L"\"…\\n\"" }, {} });
    S(0, L"RtlCopyMemory", L"VOID", L"memcpy: comprueba antes los tamaños.", { { L"PVOID", L"Destination" }, { L"const VOID*", L"Source" }, { L"SIZE_T", L"Length" } });
    S(0, L"RtlZeroMemory", L"VOID", L"Pone a cero un búfer.", { { L"PVOID", L"Destination" }, { L"SIZE_T", L"Length" } });
    S(0, L"RtlStringCbCopyW", L"NTSTATUS", L"Copia segura de cadenas (nunca desborda).", { { L"NTSTRSAFE_PWSTR", L"pszDest" }, { L"size_t", L"cbDest" }, { L"NTSTRSAFE_PCWSTR", L"pszSrc" } }, { { L"buf" }, { L"sizeof(buf)" }, { L"L\"texto\"" } });
    S(0, L"KeAcquireSpinLock", L"VOID", L"Adquiere un spinlock (sube a DISPATCH_LEVEL).", { { L"PKSPIN_LOCK", L"SpinLock" }, { L"PKIRQL", L"OldIrql" } }, { { L"&cerrojo" }, { L"&anterior" } });
    S(0, L"KeReleaseSpinLock", L"VOID", L"Libera el spinlock y restaura el IRQL.", { { L"PKSPIN_LOCK", L"SpinLock" }, { L"KIRQL", L"NewIrql" } }, { { L"&cerrojo" }, { L"anterior" } });
    S(0, L"PsGetCurrentProcessId", L"HANDLE", L"PID del proceso en cuyo contexto se ejecuta el driver.", {});
    S(0, L"SeSinglePrivilegeCheck", L"BOOLEAN", L"¿Tiene el llamante este privilegio habilitado?", { { L"LUID", L"PrivilegeValue" }, { L"KPROCESSOR_MODE", L"PreviousMode" } }, { { L"RtlConvertLongToLuid(SE_LOAD_DRIVER_PRIVILEGE)" }, { L"UserMode" } });
    S(2, L"CTL_CODE", L"ULONG", L"Construye un código IOCTL: (Tipo << 16) | (Acceso << 14) | (Función << 2) | Método.", { { L"DEVICE_TYPE", L"DeviceType" }, { L"ULONG", L"Function" }, { L"ULONG", L"Method" }, { L"ULONG", L"Access" } },
      { { L"FILE_DEVICE_UNKNOWN" }, { L"0x800" }, { L"METHOD_BUFFERED", L"METHOD_IN_DIRECT", L"METHOD_OUT_DIRECT", L"METHOD_NEITHER" }, { L"FILE_ANY_ACCESS", L"FILE_READ_ACCESS", L"FILE_WRITE_ACCESS", L"FILE_READ_ACCESS | FILE_WRITE_ACCESS" } });
    return v;
}
const ApiSig* FindSig(const std::wstring& n) { for (auto& s : ApiSigs()) if (s.name == n) return &s; if (n == L"CreateFile" || n == L"CreateFileA") return FindSig(L"CreateFileW"); if (n == L"IofCompleteRequest") return FindSig(L"IoCompleteRequest"); return nullptr; }
