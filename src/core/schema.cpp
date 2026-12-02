// Layouts de estructuras del kernel (Windows 11 23H2 x64, ilustrativos para la simulación).
#include "sim.h"
namespace df {
namespace {
SField F(const wchar_t* p, const wchar_t* t, u32 off, u32 size, FK k = FK::Int, bool imp = false, const wchar_t* doc = L"", int count = 0) {
    SField f; f.path = p; f.type = t; f.off = off; f.size = size; f.kind = k; f.important = imp; f.doc = doc; f.count = count; return f;
}
SField P(const wchar_t* p, const wchar_t* t, u32 off, bool imp = false, const wchar_t* doc = L"") { return F(p, t, off, 8, FK::Ptr, imp, doc); }
SField U(const wchar_t* p, u32 off, bool imp = false, const wchar_t* doc = L"") { return F(p, L"_UNICODE_STRING", off, 16, FK::UStr, imp, doc); }
std::map<std::wstring, Schema>& gSchemas() { static std::map<std::wstring, Schema> m; return m; }
#define g gSchemas()
void add(const wchar_t* name, u32 size, const wchar_t* fam, const wchar_t* doc, std::vector<SField> f, u16 ioType = 0) {
    Schema s; s.name = name; s.size = size; s.family = fam; s.doc = doc; s.fields = std::move(f); s.ioType = ioType; g[name] = s;
}
void init() {
    if (!g.empty()) return;
    add(L"UNICODE_STRING", 0x10, L"UNICODE_STRING", L"Cadena contada: Length y MaximumLength en BYTES (no caracteres) y Buffer sin terminador obligatorio.", {
        F(L"Length", L"USHORT", 0, 2, FK::Int, true, L"Longitud en bytes, sin contar el terminador"), F(L"MaximumLength", L"USHORT", 2, 2, FK::Int, true, L"Capacidad del búfer en bytes"),
        P(L"Buffer", L"PWCH", 8, true, L"Puntero a los caracteres UTF-16") });
    add(L"DRIVER_OBJECT", 0x150, L"DRIVER", L"Lo crea el I/O manager al cargar el driver y lo recibe DriverEntry. Contiene la tabla de despacho MajorFunction.", {
        F(L"Type", L"CSHORT", 0, 2, FK::Int, false, L"IO_TYPE_DRIVER = 4"), F(L"Size", L"CSHORT", 2, 2),
        P(L"DeviceObject", L"PDEVICE_OBJECT", 8, true, L"Primer DEVICE_OBJECT creado por el driver (lista NextDevice)"), F(L"Flags", L"ULONG", 0x10, 4, FK::Int, true),
        P(L"DriverStart", L"PVOID", 0x18, true, L"Base de la imagen .sys"), F(L"DriverSize", L"ULONG", 0x20, 4, FK::Int, true), P(L"DriverSection", L"PVOID", 0x28, false, L"KLDR_DATA_TABLE_ENTRY"),
        P(L"DriverExtension", L"PDRIVER_EXTENSION", 0x30), U(L"DriverName", 0x38, true), P(L"HardwareDatabase", L"PUNICODE_STRING", 0x48), P(L"FastIoDispatch", L"PFAST_IO_DISPATCH", 0x50),
        P(L"DriverInit", L"PDRIVER_INITIALIZE", 0x58, false, L"Punto de entrada (DriverEntry / GsDriverEntry)"), P(L"DriverStartIo", L"PDRIVER_STARTIO", 0x60),
        P(L"DriverUnload", L"PDRIVER_UNLOAD", 0x68, true, L"Si es NULL el driver no se puede descargar (sc stop falla)"),
        F(L"MajorFunction", L"PDRIVER_DISPATCH[28]", 0x70, 0xE0, FK::ArrPtr, true, L"Tabla de despacho: una rutina por tipo de IRP. Por defecto nt!IopInvalidDeviceRequest", 28) }, 4);
    add(L"DRIVER_EXTENSION", 0x50, L"DRIVER_EXT", L"Extensión del DRIVER_OBJECT (AddDevice, nombre de la clave de servicio).", {
        P(L"DriverObject", L"PDRIVER_OBJECT", 0, true), P(L"AddDevice", L"PDRIVER_ADD_DEVICE", 8, false, L"Solo drivers PnP"), F(L"Count", L"ULONG", 0x10, 4),
        U(L"ServiceKeyName", 0x18, true), P(L"ClientDriverExtension", L"PIO_CLIENT_EXTENSION", 0x28), P(L"FsFilterCallbacks", L"PFS_FILTER_CALLBACKS", 0x30),
        P(L"KseCallbacks", L"PVOID", 0x38), P(L"DvCallbacks", L"PVOID", 0x40), P(L"VerifierContext", L"PVOID", 0x48) });
    add(L"KLDR_DATA_TABLE_ENTRY", 0xA0, L"LDR", L"Entrada de la lista de módulos del kernel (PsLoadedModuleList).", {
        F(L"InLoadOrderLinks", L"_LIST_ENTRY", 0, 16), P(L"ExceptionTable", L"PVOID", 0x10), F(L"ExceptionTableSize", L"ULONG", 0x18, 4), P(L"GpValue", L"PVOID", 0x20),
        P(L"NonPagedDebugInfo", L"PNON_PAGED_DEBUG_INFO", 0x28), P(L"DllBase", L"PVOID", 0x30, true), P(L"EntryPoint", L"PVOID", 0x38, true), F(L"SizeOfImage", L"ULONG", 0x40, 4, FK::Int, true),
        U(L"FullDllName", 0x48, true), U(L"BaseDllName", 0x58, true), F(L"Flags", L"ULONG", 0x68, 4), F(L"LoadCount", L"USHORT", 0x6C, 2),
        F(L"SignatureLevel", L"UCHAR", 0x6E, 1, FK::Int, false, L"Nivel de firma validado por CI"), F(L"SignatureType", L"UCHAR", 0x6F, 1), P(L"SectionPointer", L"PVOID", 0x70),
        F(L"CheckSum", L"ULONG", 0x78, 4), F(L"CoverageSectionSize", L"ULONG", 0x7C, 4), P(L"CoverageSection", L"PVOID", 0x80), P(L"LoadedImports", L"PVOID", 0x88),
        P(L"Spare", L"PVOID", 0x90), F(L"SizeOfImageNotRounded", L"ULONG", 0x98, 4), F(L"TimeDateStamp", L"ULONG", 0x9C, 4) });
    add(L"DEVICE_OBJECT", 0x150, L"DEVICE", L"Representa un dispositivo lógico. Las peticiones de E/S (IRP) se dirigen a un DEVICE_OBJECT, que apunta a su driver.", {
        F(L"Type", L"CSHORT", 0, 2, FK::Int, false, L"IO_TYPE_DEVICE = 3"), F(L"Size", L"USHORT", 2, 2), F(L"ReferenceCount", L"LONG", 4, 4, FK::Int, true, L"Aperturas activas (FILE_OBJECTs)"),
        P(L"DriverObject", L"PDRIVER_OBJECT", 8, true), P(L"NextDevice", L"PDEVICE_OBJECT", 0x10, true), P(L"AttachedDevice", L"PDEVICE_OBJECT", 0x18, false, L"Filtro apilado encima (v2)"),
        P(L"CurrentIrp", L"PIRP", 0x20), P(L"Timer", L"PIO_TIMER", 0x28), F(L"Flags", L"ULONG", 0x30, 4, FK::Int, true, L"DO_BUFFERED_IO / DO_DIRECT_IO / DO_EXCLUSIVE / DO_DEVICE_INITIALIZING…"),
        F(L"Characteristics", L"ULONG", 0x34, 4, FK::Int, true, L"FILE_DEVICE_SECURE_OPEN…"), P(L"Vpb", L"PVPB", 0x38), P(L"DeviceExtension", L"PVOID", 0x40, true, L"Memoria privada del driver (tamaño pedido en IoCreateDevice)"),
        F(L"DeviceType", L"DEVICE_TYPE", 0x48, 4, FK::Int, true), F(L"StackSize", L"CHAR", 0x4C, 1, FK::Int, true, L"Nº de IO_STACK_LOCATION que necesita un IRP para este dispositivo"),
        F(L"Queue", L"<unnamed-tag>", 0x50, 0x48, FK::Embedded), F(L"AlignmentRequirement", L"ULONG", 0x98, 4), F(L"DeviceQueue", L"_KDEVICE_QUEUE", 0xA0, 0x28, FK::Embedded),
        F(L"Dpc", L"_KDPC", 0xC8, 0x40, FK::Embedded), F(L"ActiveThreadCount", L"ULONG", 0x108, 4), P(L"SecurityDescriptor", L"PSECURITY_DESCRIPTOR", 0x110, true, L"Lo evalúa el Security Reference Monitor en cada apertura"),
        F(L"DeviceLock", L"_KEVENT", 0x118, 0x18, FK::Embedded), F(L"SectorSize", L"USHORT", 0x130, 2), F(L"Spare1", L"USHORT", 0x132, 2),
        P(L"DeviceObjectExtension", L"PDEVOBJ_EXTENSION", 0x138), P(L"Reserved", L"PVOID", 0x140) }, 3);
    add(L"DEVOBJ_EXTENSION", 0x70, L"DEVICE", L"Extensión interna del DEVICE_OBJECT (gestión de energía/PnP y pila).", {
        F(L"Type", L"CSHORT", 0, 2), F(L"Size", L"USHORT", 2, 2), P(L"DeviceObject", L"PDEVICE_OBJECT", 8, true), F(L"PowerFlags", L"ULONG", 0x10, 4), P(L"Dope", L"PDEVICE_OBJECT_POWER_EXTENSION", 0x18),
        F(L"ExtensionFlags", L"ULONG", 0x20, 4), P(L"DeviceNode", L"PVOID", 0x28, false, L"NULL: driver de software sin DevNode"), P(L"AttachedTo", L"PDEVICE_OBJECT", 0x30), F(L"StartIoCount", L"LONG", 0x38, 4),
        F(L"StartIoKey", L"LONG", 0x3C, 4), F(L"StartIoFlags", L"ULONG", 0x40, 4), P(L"Vpb", L"PVPB", 0x48), P(L"DependencyNode", L"PVOID", 0x50), P(L"InterruptContext", L"PVOID", 0x58),
        F(L"InterruptCount", L"LONG", 0x60, 4), P(L"VerifierContext", L"PVOID", 0x68) });
    add(L"FILE_OBJECT", 0xD8, L"FILE", L"Representa UNA apertura (handle) de un dispositivo. Lo crea el I/O manager al procesar CreateFile, antes de enviar IRP_MJ_CREATE.", {
        F(L"Type", L"CSHORT", 0, 2, FK::Int, false, L"IO_TYPE_FILE = 5"), F(L"Size", L"CSHORT", 2, 2), P(L"DeviceObject", L"PDEVICE_OBJECT", 8, true), P(L"Vpb", L"PVPB", 0x10),
        P(L"FsContext", L"PVOID", 0x18, true, L"Contexto libre por apertura para el driver"), P(L"FsContext2", L"PVOID", 0x20, true), P(L"SectionObjectPointer", L"PSECTION_OBJECT_POINTERS", 0x28),
        P(L"PrivateCacheMap", L"PVOID", 0x30), F(L"FinalStatus", L"NTSTATUS", 0x38, 4), P(L"RelatedFileObject", L"PFILE_OBJECT", 0x40), F(L"LockOperation", L"BOOLEAN", 0x48, 1, FK::Bool),
        F(L"DeletePending", L"BOOLEAN", 0x49, 1, FK::Bool), F(L"ReadAccess", L"BOOLEAN", 0x4A, 1, FK::Bool, true), F(L"WriteAccess", L"BOOLEAN", 0x4B, 1, FK::Bool, true),
        F(L"DeleteAccess", L"BOOLEAN", 0x4C, 1, FK::Bool), F(L"SharedRead", L"BOOLEAN", 0x4D, 1, FK::Bool), F(L"SharedWrite", L"BOOLEAN", 0x4E, 1, FK::Bool), F(L"SharedDelete", L"BOOLEAN", 0x4F, 1, FK::Bool),
        F(L"Flags", L"ULONG", 0x50, 4, FK::Int, true, L"FO_SYNCHRONOUS_IO, FO_HANDLE_CREATED…"), U(L"FileName", 0x58, true, L"Resto de la ruta tras el nombre del dispositivo"),
        F(L"CurrentByteOffset", L"_LARGE_INTEGER", 0x68, 8), F(L"Waiters", L"ULONG", 0x70, 4), F(L"Busy", L"ULONG", 0x74, 4), P(L"LastLock", L"PVOID", 0x78),
        F(L"Lock", L"_KEVENT", 0x80, 0x18, FK::Embedded), F(L"Event", L"_KEVENT", 0x98, 0x18, FK::Embedded), P(L"CompletionContext", L"PIO_COMPLETION_CONTEXT", 0xB0),
        F(L"IrpListLock", L"ULONG64", 0xB8, 8), F(L"IrpList", L"_LIST_ENTRY", 0xC0, 0x10), P(L"FileObjectExtension", L"PVOID", 0xD0) }, 5);
    add(L"IRP", 0xD0, L"IRP", L"I/O Request Packet: la petición que viaja del I/O manager al driver. Va seguida de StackCount IO_STACK_LOCATIONs.", {
        F(L"Type", L"CSHORT", 0, 2, FK::Int, false, L"IO_TYPE_IRP = 6"), F(L"Size", L"USHORT", 2, 2), F(L"AllocationProcessorNumber", L"USHORT", 4, 2), F(L"Reserved", L"USHORT", 6, 2),
        P(L"MdlAddress", L"PMDL", 8, true, L"METHOD_*_DIRECT / DO_DIRECT_IO: describe el búfer de usuario"), F(L"Flags", L"ULONG", 0x10, 4, FK::Int, true),
        P(L"AssociatedIrp.SystemBuffer", L"PVOID", 0x18, true, L"METHOD_BUFFERED / DO_BUFFERED_IO: copia en pool del búfer de usuario"),
        P(L"ThreadListEntry", L"_LIST_ENTRY", 0x20), F(L"IoStatus.Status", L"NTSTATUS", 0x30, 4, FK::Int, true, L"Resultado que verá el llamante"), P(L"IoStatus.Pointer", L"PVOID", 0x30),
        F(L"IoStatus.Information", L"ULONG_PTR", 0x38, 8, FK::Int, true, L"Bytes transferidos (lo que verá lpBytesReturned)"), F(L"RequestorMode", L"KPROCESSOR_MODE", 0x40, 1, FK::Int, true, L"UserMode (1) si viene de un proceso"),
        F(L"PendingReturned", L"BOOLEAN", 0x41, 1, FK::Bool), F(L"StackCount", L"CHAR", 0x42, 1, FK::Int, true), F(L"CurrentLocation", L"CHAR", 0x43, 1, FK::Int, true),
        F(L"Cancel", L"BOOLEAN", 0x44, 1, FK::Bool), F(L"CancelIrql", L"KIRQL", 0x45, 1), F(L"ApcEnvironment", L"CCHAR", 0x46, 1), F(L"AllocationFlags", L"UCHAR", 0x47, 1),
        P(L"UserIosb", L"PIO_STATUS_BLOCK", 0x48), P(L"UserEvent", L"PKEVENT", 0x50), F(L"Overlay.AsynchronousParameters", L"<unnamed-tag>", 0x58, 0x10, FK::Embedded),
        P(L"CancelRoutine", L"PDRIVER_CANCEL", 0x68), P(L"UserBuffer", L"PVOID", 0x70, true, L"Búfer de salida del usuario (METHOD_NEITHER / copia de vuelta)"),
        F(L"Tail.Overlay.DriverContext", L"PVOID[4]", 0x78, 0x20, FK::Embedded), P(L"Tail.Overlay.Thread", L"PETHREAD", 0x98, true, L"Hilo que originó la petición"),
        P(L"Tail.Overlay.AuxiliaryBuffer", L"PCHAR", 0xA0), F(L"Tail.Overlay.ListEntry", L"_LIST_ENTRY", 0xA8, 0x10),
        P(L"Tail.Overlay.CurrentStackLocation", L"PIO_STACK_LOCATION", 0xB8, true, L"Lo que devuelve IoGetCurrentIrpStackLocation(Irp)"),
        P(L"Tail.Overlay.OriginalFileObject", L"PFILE_OBJECT", 0xC0, true), P(L"Tail.Overlay.IrpExtension", L"PVOID", 0xC8) }, 6);
    add(L"IO_STACK_LOCATION", 0x48, L"STACK", L"Parámetros de la petición para UN driver de la pila. El significado de Parameters depende de MajorFunction.", {
        F(L"MajorFunction", L"UCHAR", 0, 1, FK::Int, true), F(L"MinorFunction", L"UCHAR", 1, 1), F(L"Flags", L"UCHAR", 2, 1), F(L"Control", L"UCHAR", 3, 1),
        P(L"Parameters.Create.SecurityContext", L"PIO_SECURITY_CONTEXT", 8, true), F(L"Parameters.Create.Options", L"ULONG", 0x10, 4, FK::Int, true, L"(Disposición << 24) | CreateOptions"),
        F(L"Parameters.Create.FileAttributes", L"USHORT", 0x18, 2), F(L"Parameters.Create.ShareAccess", L"USHORT", 0x1A, 2, FK::Int, true), F(L"Parameters.Create.EaLength", L"ULONG", 0x20, 4),
        F(L"Parameters.Read.Length", L"ULONG", 8, 4, FK::Int, true), F(L"Parameters.Read.Key", L"ULONG", 0x10, 4), F(L"Parameters.Read.ByteOffset", L"_LARGE_INTEGER", 0x18, 8),
        F(L"Parameters.Write.Length", L"ULONG", 8, 4, FK::Int, true), F(L"Parameters.Write.Key", L"ULONG", 0x10, 4), F(L"Parameters.Write.ByteOffset", L"_LARGE_INTEGER", 0x18, 8),
        F(L"Parameters.DeviceIoControl.OutputBufferLength", L"ULONG", 8, 4, FK::Int, true), F(L"Parameters.DeviceIoControl.InputBufferLength", L"ULONG", 0x10, 4, FK::Int, true),
        F(L"Parameters.DeviceIoControl.IoControlCode", L"ULONG", 0x18, 4, FK::Int, true), P(L"Parameters.DeviceIoControl.Type3InputBuffer", L"PVOID", 0x20, true, L"METHOD_NEITHER: puntero de usuario SIN validar"),
        P(L"DeviceObject", L"PDEVICE_OBJECT", 0x28, true), P(L"FileObject", L"PFILE_OBJECT", 0x30, true), P(L"CompletionRoutine", L"PIO_COMPLETION_ROUTINE", 0x38), P(L"Context", L"PVOID", 0x40) });
    add(L"IO_SECURITY_CONTEXT", 0x18, L"STACK", L"Contexto de seguridad de IRP_MJ_CREATE.", {
        P(L"SecurityQos", L"PSECURITY_QUALITY_OF_SERVICE", 0), P(L"AccessState", L"PACCESS_STATE", 8), F(L"DesiredAccess", L"ACCESS_MASK", 0x10, 4, FK::Int, true), F(L"FullCreateOptions", L"ULONG", 0x14, 4) });
    add(L"IO_STATUS_BLOCK", 0x10, L"IRP", L"Resultado de una operación de E/S.", { F(L"Status", L"NTSTATUS", 0, 4, FK::Int, true), P(L"Pointer", L"PVOID", 0), F(L"Information", L"ULONG_PTR", 8, 8, FK::Int, true) });
    add(L"MDL", 0x30, L"MDL", L"Memory Descriptor List: describe las páginas físicas de un búfer de usuario bloqueado en memoria.", {
        P(L"Next", L"PMDL", 0), F(L"Size", L"CSHORT", 8, 2), F(L"MdlFlags", L"CSHORT", 0xA, 2, FK::Int, true), F(L"AllocationProcessorNumber", L"USHORT", 0xC, 2), F(L"Reserved", L"USHORT", 0xE, 2),
        P(L"Process", L"PEPROCESS", 0x10, true), P(L"MappedSystemVa", L"PVOID", 0x18, true, L"Lo que devuelve MmGetSystemAddressForMdlSafe"), P(L"StartVa", L"PVOID", 0x20, true),
        F(L"ByteCount", L"ULONG", 0x28, 4, FK::Int, true), F(L"ByteOffset", L"ULONG", 0x2C, 4) });
    add(L"KEVENT", 0x18, L"GENERIC", L"Evento del kernel.", { F(L"Header.Type", L"UCHAR", 0, 1), F(L"Header.SignalState", L"LONG", 4, 4), F(L"Header.WaitListHead", L"_LIST_ENTRY", 8, 16) });
    add(L"FAST_MUTEX", 0x38, L"GENERIC", L"Mutex rápido (eleva a APC_LEVEL).", { F(L"Count", L"LONG", 0, 4), P(L"Owner", L"PVOID", 8), F(L"Contention", L"ULONG", 0x10, 4), F(L"Event", L"_KEVENT", 0x18, 0x18, FK::Embedded), F(L"OldIrql", L"ULONG", 0x30, 4) });
    add(L"OBJECT_HEADER", 0x38, L"OBJ_HEADER", L"Cabecera que precede a todo objeto del Object Manager (cuerpo = cabecera + 0x30).", {
        F(L"PointerCount", L"LONG_PTR", 0, 8, FK::Int, true, L"Referencias en el kernel"), F(L"HandleCount", L"LONG_PTR", 8, 8, FK::Int, true, L"Handles abiertos"),
        P(L"Lock", L"EX_PUSH_LOCK", 0x10), F(L"TypeIndex", L"UCHAR", 0x18, 1, FK::Int, true, L"Índice en ObTypeIndexTable (cifrado con ObHeaderCookie en sistemas reales)"),
        F(L"TraceFlags", L"UCHAR", 0x19, 1), F(L"InfoMask", L"UCHAR", 0x1A, 1, FK::Int, true, L"Qué cabeceras opcionales existen (NAME_INFO = 0x2…)"), F(L"Flags", L"UCHAR", 0x1B, 1, FK::Int, true),
        F(L"Reserved", L"ULONG", 0x1C, 4), P(L"ObjectCreateInfo", L"POBJECT_CREATE_INFORMATION", 0x20), P(L"SecurityDescriptor", L"PVOID", 0x28, true, L"EX_FAST_REF: los 4 bits bajos son un contador"),
        P(L"Body", L"QUAD", 0x30, true, L"El objeto en sí") });
    add(L"OBJECT_HEADER_NAME_INFO", 0x20, L"OBJ_HEADER", L"Cabecera opcional con el nombre y el directorio del objeto.", {
        P(L"Directory", L"POBJECT_DIRECTORY", 0, true), U(L"Name", 8, true), F(L"ReferenceCount", L"LONG", 0x18, 4) });
    add(L"OBJECT_SYMBOLIC_LINK", 0x38, L"SYMLINK", L"Enlace simbólico del Object Manager (p. ej. \\GLOBAL??\\Hello → \\Device\\Hello).", {
        F(L"CreationTime", L"_LARGE_INTEGER", 0, 8, FK::Time, true), U(L"LinkTarget", 8, true, L"Destino: se re-analiza la ruta con este texto"), F(L"DosDeviceDriveIndex", L"ULONG", 0x18, 4),
        F(L"Flags", L"ULONG", 0x1C, 4), F(L"AccessMask", L"ULONG", 0x20, 4), F(L"IntegrityLevel", L"ULONG", 0x24, 4), P(L"Silo", L"PVOID", 0x28) });
    add(L"OBJECT_DIRECTORY", 0x158, L"GENERIC", L"Directorio del Object Manager (tabla hash de 37 cubos).", {
        F(L"HashBuckets", L"POBJECT_DIRECTORY_ENTRY[37]", 0, 0x128, FK::Embedded), P(L"Lock", L"EX_PUSH_LOCK", 0x128), P(L"DeviceMap", L"PDEVICE_MAP", 0x130), P(L"ShadowDirectory", L"POBJECT_DIRECTORY", 0x138),
        P(L"NamespaceEntry", L"PVOID", 0x140), P(L"SessionObject", L"PVOID", 0x148), F(L"Flags", L"ULONG", 0x150, 4), F(L"SessionId", L"ULONG", 0x154, 4) });
    add(L"OBJECT_TYPE", 0xD8, L"GENERIC", L"Tipo de objeto (Device, File, Process…).", {
        F(L"TypeList", L"_LIST_ENTRY", 0, 16), U(L"Name", 0x10, true), P(L"DefaultObject", L"PVOID", 0x20), F(L"Index", L"UCHAR", 0x28, 1, FK::Int, true),
        F(L"TotalNumberOfObjects", L"ULONG", 0x2C, 4, FK::Int, true), F(L"TotalNumberOfHandles", L"ULONG", 0x30, 4, FK::Int, true), F(L"HighWaterNumberOfObjects", L"ULONG", 0x34, 4),
        F(L"HighWaterNumberOfHandles", L"ULONG", 0x38, 4), F(L"TypeInfo", L"_OBJECT_TYPE_INITIALIZER", 0x40, 0x78, FK::Embedded), F(L"Key", L"ULONG", 0xC0, 4), F(L"CallbackList", L"_LIST_ENTRY", 0xC8, 16) });
    add(L"SECURITY_DESCRIPTOR", 0x14, L"SEC_DESC", L"Descriptor de seguridad (formato relativo): propietario, grupo, DACL y SACL.", {
        F(L"Revision", L"UCHAR", 0, 1), F(L"Sbz1", L"UCHAR", 1, 1), F(L"Control", L"SECURITY_DESCRIPTOR_CONTROL", 2, 2, FK::Int, true), F(L"Owner", L"ULONG", 4, 4, FK::Int, true, L"Offset del SID propietario"),
        F(L"Group", L"ULONG", 8, 4), F(L"Sacl", L"ULONG", 0xC, 4), F(L"Dacl", L"ULONG", 0x10, 4, FK::Int, true) });
    add(L"EPROCESS", 0xA40, L"PROCESS", L"Objeto proceso del kernel. Incluye KPROCESS (Pcb), el token, la tabla de handles y la lista de hilos.", {
        F(L"Pcb.Header.Type", L"UCHAR", 0, 1, FK::Int, false, L"ProcessObject = 3"), P(L"Pcb.DirectoryTableBase", L"ULONG64", 0x28, true, L"CR3: raíz de la tabla de páginas"),
        F(L"Pcb.ThreadListHead", L"_LIST_ENTRY", 0x30, 16), F(L"Pcb.ProcessLock", L"ULONG", 0x40, 4), F(L"Pcb.ProcessTimerDelay", L"ULONG", 0x44, 4), F(L"Pcb.DeepFreezeStartTime", L"ULONG64", 0x48, 8),
        P(L"Pcb.Affinity", L"PKAFFINITY_EX", 0x50), F(L"Pcb.BasePriority", L"CHAR", 0x2C8, 1), F(L"Pcb.QuantumReset", L"CHAR", 0x2C9, 1), F(L"Pcb.KernelTime", L"ULONG", 0x380, 4),
        F(L"Pcb.UserTime", L"ULONG", 0x384, 4), P(L"Pcb.UserDirectoryTableBase", L"ULONG64", 0x388), F(L"ProcessLock", L"EX_PUSH_LOCK", 0x438, 8),
        F(L"UniqueProcessId", L"PVOID", 0x440, 8, FK::Int, true), F(L"ActiveProcessLinks", L"_LIST_ENTRY", 0x448, 16), F(L"RundownProtect", L"EX_RUNDOWN_REF", 0x458, 8),
        F(L"Flags2", L"ULONG", 0x460, 4), F(L"Flags", L"ULONG", 0x464, 4), F(L"CreateTime", L"_LARGE_INTEGER", 0x468, 8, FK::Time, true), F(L"ProcessQuotaUsage", L"ULONG64[2]", 0x470, 16),
        F(L"PeakVirtualSize", L"ULONG64", 0x490, 8), F(L"VirtualSize", L"ULONG64", 0x498, 8), F(L"SessionProcessLinks", L"_LIST_ENTRY", 0x4A0, 16), P(L"ExceptionPortData", L"PVOID", 0x4B0),
        P(L"Token", L"EX_FAST_REF", 0x4B8, true, L"Token primario (los 4 bits bajos son un contador de referencias rápidas)"), F(L"MmReserved", L"ULONG64", 0x4C0, 8),
        F(L"AddressCreationLock", L"EX_PUSH_LOCK", 0x4C8, 8), F(L"PageTableCommitmentLock", L"EX_PUSH_LOCK", 0x4D0, 8), P(L"RotateInProgress", L"PETHREAD", 0x4D8), P(L"ForkInProgress", L"PETHREAD", 0x4E0),
        P(L"CommitChargeJob", L"PEJOB", 0x4E8), F(L"CloneRoot", L"_RTL_AVL_TREE", 0x4F0, 8), F(L"NumberOfPrivatePages", L"ULONG64", 0x4F8, 8), F(L"NumberOfLockedPages", L"ULONG64", 0x500, 8),
        P(L"Win32Process", L"PVOID", 0x508), P(L"Job", L"PEJOB", 0x510), P(L"SectionObject", L"PVOID", 0x518, true), P(L"SectionBaseAddress", L"PVOID", 0x520, true),
        F(L"Cookie", L"ULONG", 0x528, 4), P(L"WorkingSetWatch", L"PPAGEFAULT_HISTORY", 0x530), P(L"Win32WindowStation", L"PVOID", 0x538),
        F(L"InheritedFromUniqueProcessId", L"PVOID", 0x540, 8, FK::Int, true), F(L"OwnerProcessId", L"ULONG64", 0x548, 8), P(L"Peb", L"PPEB", 0x550, true, L"Dirección de modo usuario"),
        P(L"Session", L"PMM_SESSION_SPACE", 0x558), P(L"Spare1", L"PVOID", 0x560), P(L"QuotaBlock", L"PEPROCESS_QUOTA_BLOCK", 0x568),
        P(L"ObjectTable", L"PHANDLE_TABLE", 0x570, true, L"Tabla de handles del proceso"), P(L"DebugPort", L"PVOID", 0x578), P(L"WoW64Process", L"PEWOW64PROCESS", 0x580),
        P(L"DeviceMap", L"PDEVICE_MAP", 0x588, true, L"Resolución de \\?? para este proceso (DosDevices de su sesión → \\GLOBAL??)"), P(L"EtwDataSource", L"PVOID", 0x590),
        F(L"PageDirectoryPte", L"ULONG64", 0x598, 8), P(L"ImageFilePointer", L"PFILE_OBJECT", 0x5A0), F(L"ImageFileName", L"UCHAR[15]", 0x5A8, 15, FK::Str16, true), F(L"PriorityClass", L"UCHAR", 0x5B7, 1),
        P(L"SecurityPort", L"PVOID", 0x5B8), P(L"SeAuditProcessCreationInfo", L"_SE_AUDIT_PROCESS_CREATION_INFO", 0x5C0), F(L"JobLinks", L"_LIST_ENTRY", 0x5C8, 16),
        P(L"HighestUserAddress", L"PVOID", 0x5D8), F(L"ThreadListHead", L"_LIST_ENTRY", 0x5E0, 16, FK::Int, true), F(L"ActiveThreads", L"ULONG", 0x5F0, 4, FK::Int, true),
        F(L"ImagePathHash", L"ULONG", 0x5F4, 4), F(L"DefaultHardErrorProcessing", L"ULONG", 0x5F8, 4), F(L"LastThreadExitStatus", L"LONG", 0x5FC, 4), F(L"PrefetchTrace", L"EX_FAST_REF", 0x600, 8),
        P(L"LockedPagesList", L"PVOID", 0x608), F(L"ReadOperationCount", L"_LARGE_INTEGER", 0x610, 8), F(L"WriteOperationCount", L"_LARGE_INTEGER", 0x618, 8),
        F(L"OtherOperationCount", L"_LARGE_INTEGER", 0x620, 8, FK::Int, true, L"Incluye las peticiones DeviceIoControl"), F(L"ReadTransferCount", L"_LARGE_INTEGER", 0x628, 8),
        F(L"WriteTransferCount", L"_LARGE_INTEGER", 0x630, 8), F(L"OtherTransferCount", L"_LARGE_INTEGER", 0x638, 8), F(L"CommitChargeLimit", L"ULONG64", 0x640, 8),
        F(L"CommitCharge", L"ULONG64", 0x648, 8), F(L"CommitChargePeak", L"ULONG64", 0x650, 8), F(L"MmProcessLinks", L"_LIST_ENTRY", 0x680, 16),
        F(L"ExitStatus", L"LONG", 0x7D4, 4, FK::Int, true, L"STATUS_PENDING (0x103) mientras vive"), F(L"VadRoot", L"_RTL_AVL_TREE", 0x7D8, 8, FK::Int, true),
        P(L"VadHint", L"PVOID", 0x7E0), F(L"VadCount", L"ULONG64", 0x7E8, 8), F(L"VadPhysicalPages", L"ULONG64", 0x7F0, 8), F(L"VadPhysicalPagesLimit", L"ULONG64", 0x7F8, 8),
        F(L"SignatureLevel", L"UCHAR", 0x878, 1, FK::Int, true), F(L"SectionSignatureLevel", L"UCHAR", 0x879, 1, FK::Int, true),
        F(L"Protection", L"_PS_PROTECTION", 0x87A, 1, FK::Int, true, L"0 = no protegido; PPL/PP para procesos protegidos"), F(L"HangCount", L"UCHAR", 0x87B, 1),
        F(L"Flags3", L"ULONG", 0x87C, 4), F(L"DeviceAsid", L"LONG", 0x880, 4), P(L"SvmData", L"PVOID", 0x888), F(L"SequenceNumber", L"ULONG64", 0x8C0, 8, FK::Int, true),
        F(L"CreateInterruptTime", L"ULONG64", 0x8C8, 8), F(L"CreateUnbiasedInterruptTime", L"ULONG64", 0x8D0, 8), F(L"TotalUnbiasedFrozenTime", L"ULONG64", 0x8D8, 8),
        F(L"LastAppStateUpdateTime", L"ULONG64", 0x8E0, 8), F(L"MitigationFlags", L"ULONG", 0x9D0, 4, FK::Int, true), F(L"MitigationFlags2", L"ULONG", 0x9D4, 4),
        P(L"PartitionObject", L"PVOID", 0x9D8), F(L"SecurityDomain", L"ULONG64", 0x9E0, 8), F(L"ParentSecurityDomain", L"ULONG64", 0x9E8, 8), P(L"CoverageSamplerContext", L"PVOID", 0x9F0),
        P(L"MmHotPatchContext", L"PVOID", 0x9F8), F(L"MitigationFlags3", L"ULONG", 0xA30, 4) });
    add(L"ETHREAD", 0x8A0, L"THREAD", L"Hilo del kernel: lo que realmente hace la llamada al sistema y espera a que el IRP se complete.", {
        F(L"Tcb.Header.Type", L"UCHAR", 0, 1, FK::Int, false, L"ThreadObject = 6"), P(L"Tcb.InitialStack", L"PVOID", 0x28, true), P(L"Tcb.StackLimit", L"PVOID", 0x30), P(L"Tcb.StackBase", L"PVOID", 0x38),
        P(L"Tcb.KernelStack", L"PVOID", 0x58, true), F(L"Tcb.Running", L"UCHAR", 0x71, 1), F(L"Tcb.Alerted", L"UCHAR[2]", 0x72, 2), P(L"Tcb.Teb", L"PVOID", 0xF0, true),
        F(L"Tcb.Priority", L"CHAR", 0xC3, 1, FK::Int, true), F(L"Tcb.State", L"UCHAR", 0x184, 1, FK::Int, true, L"Running (2) / Waiting (5)"), F(L"Tcb.WaitReason", L"UCHAR", 0x283, 1, FK::Int, true),
        F(L"Tcb.PreviousMode", L"CHAR", 0x232, 1, FK::Int, true, L"UserMode (1) al entrar por syscall"), F(L"Tcb.BasePriority", L"CHAR", 0x233, 1), P(L"Tcb.Process", L"PKPROCESS", 0x220, true),
        F(L"Tcb.KernelTime", L"ULONG", 0x28C, 4), F(L"Tcb.UserTime", L"ULONG", 0x2B8, 4),
        F(L"CreateTime", L"_LARGE_INTEGER", 0x430, 8, FK::Time, true), P(L"StartAddress", L"PVOID", 0x4A0, true), F(L"Cid.UniqueProcess", L"PVOID", 0x478, 8, FK::Int, true),
        F(L"Cid.UniqueThread", L"PVOID", 0x480, 8, FK::Int, true), F(L"ThreadListEntry", L"_LIST_ENTRY", 0x4E8, 16), F(L"RundownProtect", L"EX_RUNDOWN_REF", 0x4F8, 8),
        F(L"ThreadLock", L"EX_PUSH_LOCK", 0x500, 8), F(L"ReadClusterSize", L"ULONG", 0x508, 4), F(L"CrossThreadFlags", L"ULONG", 0x510, 4), P(L"Win32StartAddress", L"PVOID", 0x4D0, true),
        F(L"IrpList", L"_LIST_ENTRY", 0x4A8, 16, FK::Int, true, L"IRPs pendientes de este hilo"), P(L"ClientSecurity", L"_PS_CLIENT_SECURITY_CONTEXT", 0x4C0), P(L"ThreadName", L"PUNICODE_STRING", 0x610) });
    add(L"TOKEN", 0x4A0, L"TOKEN", L"Token de acceso: identidad (SIDs), privilegios e integridad. El SRM lo compara con el SECURITY_DESCRIPTOR en cada apertura.", {
        F(L"TokenSource.SourceName", L"CHAR[8]", 0, 8, FK::Str16, true), F(L"TokenSource.SourceIdentifier", L"_LUID", 8, 8), F(L"TokenId", L"_LUID", 0x10, 8, FK::Int, true),
        F(L"AuthenticationId", L"_LUID", 0x18, 8, FK::Int, true, L"Sesión de logon"), F(L"ParentTokenId", L"_LUID", 0x20, 8), F(L"ExpirationTime", L"_LARGE_INTEGER", 0x28, 8),
        P(L"TokenLock", L"PERESOURCE", 0x30), F(L"ModifiedId", L"_LUID", 0x38, 8), F(L"Privileges.Present", L"ULONG64", 0x40, 8, FK::Int, true), F(L"Privileges.Enabled", L"ULONG64", 0x48, 8, FK::Int, true),
        F(L"Privileges.EnabledByDefault", L"ULONG64", 0x50, 8), F(L"AuditPolicy", L"_SEP_AUDIT_POLICY", 0x58, 0x1E), F(L"SessionId", L"ULONG", 0x78, 4, FK::Int, true),
        F(L"UserAndGroupCount", L"ULONG", 0x7C, 4, FK::Int, true), F(L"RestrictedSidCount", L"ULONG", 0x80, 4), F(L"VariableLength", L"ULONG", 0x84, 4), F(L"DynamicCharged", L"ULONG", 0x88, 4),
        F(L"DynamicAvailable", L"ULONG", 0x8C, 4), F(L"DefaultOwnerIndex", L"ULONG", 0x90, 4), P(L"UserAndGroups", L"PSID_AND_ATTRIBUTES", 0x98, true), P(L"RestrictedSids", L"PSID_AND_ATTRIBUTES", 0xA0),
        P(L"PrimaryGroup", L"PVOID", 0xA8), P(L"DynamicPart", L"PULONG", 0xB0), P(L"DefaultDacl", L"PACL", 0xB8), F(L"TokenType", L"_TOKEN_TYPE", 0xC0, 4, FK::Int, true, L"TokenPrimary (1)"),
        F(L"ImpersonationLevel", L"_SECURITY_IMPERSONATION_LEVEL", 0xC4, 4), F(L"TokenFlags", L"ULONG", 0xC8, 4, FK::Int, true), F(L"TokenInUse", L"BOOLEAN", 0xCC, 1, FK::Bool),
        F(L"IntegrityLevelIndex", L"ULONG", 0xD0, 4, FK::Int, true), F(L"MandatoryPolicy", L"ULONG", 0xD4, 4, FK::Int, true, L"TOKEN_MANDATORY_POLICY_NO_WRITE_UP (1) | NEW_PROCESS_MIN (2)"),
        P(L"LogonSession", L"PSEP_LOGON_SESSION_REFERENCES", 0xD8), F(L"OriginatingLogonSession", L"_LUID", 0xE0, 8), F(L"SidHash", L"_SID_AND_ATTRIBUTES_HASH", 0xE8, 0x110),
        F(L"RestrictedSidHash", L"_SID_AND_ATTRIBUTES_HASH", 0x1F8, 0x110), P(L"pSecurityAttributes", L"PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION", 0x308), P(L"Package", L"PVOID", 0x310),
        P(L"Capabilities", L"PSID_AND_ATTRIBUTES", 0x318), F(L"CapabilityCount", L"ULONG", 0x320, 4), P(L"TrustLevelSid", L"PVOID", 0x438), P(L"SessionObject", L"PVOID", 0x458), P(L"VariablePart", L"ULONG64", 0x490) });
    add(L"HANDLE_TABLE", 0x80, L"HANDLE_TABLE", L"Tabla de handles del proceso (EPROCESS.ObjectTable).", {
        F(L"NextHandleNeedingPool", L"ULONG", 0, 4, FK::Int, true), F(L"ExtraInfoPages", L"LONG", 4, 4), F(L"TableCode", L"ULONG64", 8, 8, FK::Int, true, L"Bits bajos = niveles de la tabla"),
        P(L"QuotaProcess", L"PEPROCESS", 0x10, true), F(L"HandleTableList", L"_LIST_ENTRY", 0x18, 16), F(L"UniqueProcessId", L"ULONG", 0x28, 4, FK::Int, true), F(L"Flags", L"ULONG", 0x2C, 4),
        F(L"HandleContentionEvent", L"EX_PUSH_LOCK", 0x30, 8), F(L"HandleTableLock", L"EX_PUSH_LOCK", 0x38, 8), F(L"FreeLists", L"_HANDLE_TABLE_FREE_LIST[1]", 0x40, 0x40, FK::Embedded) });
    add(L"HANDLE_TABLE_ENTRY", 0x10, L"HANDLE", L"Entrada de la tabla de handles: apunta a la OBJECT_HEADER del objeto y guarda el acceso concedido.", {
        F(L"ObjectPointerBits", L"Pos 20, 44 Bits", 0, 8, FK::Int, true, L"(OBJECT_HEADER >> 4)"), F(L"Attributes", L"Pos 17, 3 Bits", 0, 8),
        F(L"GrantedAccessBits", L"Pos 0, 25 Bits", 8, 4, FK::Int, true, L"Acceso concedido por el SRM al abrir"), F(L"NoRightsUpgrade", L"Pos 25, 1 Bit", 8, 4), F(L"Spare", L"Pos 26, 6 Bits", 8, 4) });
}
}
const Schema* GetSchema(const std::wstring& n) { init(); auto it = g.find(n); return it == g.end() ? nullptr : &it->second; }
const SField* Schema::find(const std::wstring& p) const { for (auto& f : fields) if (f.path == p) return &f; return nullptr; }
int KObjSize(const std::wstring& n) { auto s = GetSchema(n); return s ? (int)s->size : 0x40; }
std::vector<const wchar_t*> KObjNames() {
    return { L"DRIVER_OBJECT", L"DEVICE_OBJECT", L"FILE_OBJECT", L"IRP", L"IO_STACK_LOCATION", L"UNICODE_STRING", L"DRIVER_EXTENSION", L"EPROCESS", L"ETHREAD",
             L"MDL", L"IO_STATUS_BLOCK", L"IO_SECURITY_CONTEXT", L"DEVOBJ_EXTENSION", L"KEVENT", L"FAST_MUTEX" };
}
}
