// DriverForge — código fuente de las plantillas integradas (portable)
#pragma once
static const wchar_t* kHelloDrv = LR"C(// Hello.c — driver de software mínimo (WDM, sin PnP): un dispositivo,
// un enlace simbólico y un IOCTL de eco que pasa el texto a mayúsculas.
#include <ntddk.h>

#define NOMBRE_DISPOSITIVO L"\\Device\\Hello"
#define NOMBRE_ENLACE      L"\\??\\Hello"
#define IOCTL_HELLO_ECO    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define ETIQUETA           'lleH'

typedef struct _DEVICE_EXTENSION {
    ULONG Aperturas;
    ULONG Peticiones;
} DEVICE_EXTENSION, *PDEVICE_EXTENSION;

DRIVER_UNLOAD HelloUnload;
DRIVER_DISPATCH HelloCreateClose;
DRIVER_DISPATCH HelloIoctl;

VOID HelloUnload(PDRIVER_OBJECT DriverObject)
{
    UNICODE_STRING enlace = RTL_CONSTANT_STRING(NOMBRE_ENLACE);
    IoDeleteSymbolicLink(&enlace);
    IoDeleteDevice(DriverObject->DeviceObject);
    KdPrint(("Hello: descargado\n"));
}

NTSTATUS HelloCreateClose(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PDEVICE_EXTENSION ext = (PDEVICE_EXTENSION)DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION pila = IoGetCurrentIrpStackLocation(Irp);
    if (pila->MajorFunction == IRP_MJ_CREATE) {
        ext->Aperturas++;
        KdPrint(("Hello: apertura numero %lu\n", ext->Aperturas));
    }
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

NTSTATUS HelloIoctl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PDEVICE_EXTENSION ext = (PDEVICE_EXTENSION)DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION pila = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS status = STATUS_SUCCESS;
    ULONG_PTR bytes = 0;

    switch (pila->Parameters.DeviceIoControl.IoControlCode) {
    case IOCTL_HELLO_ECO: {
        ULONG entrada = pila->Parameters.DeviceIoControl.InputBufferLength;
        ULONG salida = pila->Parameters.DeviceIoControl.OutputBufferLength;
        PUCHAR buf = (PUCHAR)Irp->AssociatedIrp.SystemBuffer;
        ULONG i;
        if (entrada == 0 || salida < entrada) {
            status = STATUS_BUFFER_TOO_SMALL;
            break;
        }
        for (i = 0; i < entrada; i++) {
            if (buf[i] >= 'a' && buf[i] <= 'z') buf[i] = buf[i] - 32;
        }
        ext->Peticiones++;
        DbgPrint("Hello: eco de %lu bytes (peticion %lu)\n", entrada, ext->Peticiones);
        bytes = entrada;
        break;
    }
    default:
        status = STATUS_INVALID_DEVICE_REQUEST;
        break;
    }
    Irp->IoStatus.Status = status;
    Irp->IoStatus.Information = bytes;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return status;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING nombre = RTL_CONSTANT_STRING(NOMBRE_DISPOSITIVO);
    UNICODE_STRING enlace = RTL_CONSTANT_STRING(NOMBRE_ENLACE);
    PDEVICE_OBJECT dispositivo = NULL;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(RegistryPath);

    status = IoCreateDevice(DriverObject, sizeof(DEVICE_EXTENSION), &nombre,
                            FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &dispositivo);
    if (!NT_SUCCESS(status)) {
        KdPrint(("Hello: IoCreateDevice fallo 0x%08X\n", status));
        return status;
    }
    status = IoCreateSymbolicLink(&enlace, &nombre);
    if (!NT_SUCCESS(status)) {
        IoDeleteDevice(dispositivo);
        return status;
    }
    dispositivo->Flags |= DO_BUFFERED_IO;

    DriverObject->MajorFunction[IRP_MJ_CREATE] = HelloCreateClose;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = HelloCreateClose;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = HelloIoctl;
    DriverObject->DriverUnload = HelloUnload;
    KdPrint(("Hello: cargado\n"));
    return STATUS_SUCCESS;
}
)C";

static const wchar_t* kHelloCli = LR"C(// cliente.exe — cada línea es una sentencia: pulsa ▶ para ejecutarlas una a una.
// (Al compilarlo de verdad, DriverForge lo envuelve en main().)
HANDLE h = CreateFileW(L"\\\\.\\Hello", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
if (h == INVALID_HANDLE_VALUE) {
    printf("CreateFile fallo: %lu\n", GetLastError());
}
char mensaje[32] = "hola desde modo usuario";
char respuesta[32] = { 0 };
DWORD recibidos = 0;
BOOL ok = DeviceIoControl(h, IOCTL_HELLO_ECO, mensaje, sizeof(mensaje), respuesta, sizeof(respuesta), &recibidos, NULL);
printf("ok=%d, %lu bytes: %s\n", ok, recibidos, respuesta);
CloseHandle(h);
)C";

static const wchar_t* kRwDrv = LR"C(// Buzon.c — ReadFile/WriteFile con DO_BUFFERED_IO: el driver guarda el último mensaje.
#include <ntddk.h>

#define TAM_BUZON 64

typedef struct _DEVICE_EXTENSION {
    CHAR Mensaje[TAM_BUZON];
    ULONG Longitud;
} DEVICE_EXTENSION, *PDEVICE_EXTENSION;

VOID BuzonUnload(PDRIVER_OBJECT DriverObject)
{
    UNICODE_STRING enlace = RTL_CONSTANT_STRING(L"\\??\\Buzon");
    IoDeleteSymbolicLink(&enlace);
    IoDeleteDevice(DriverObject->DeviceObject);
}

NTSTATUS Completar(PIRP Irp, NTSTATUS status, ULONG_PTR info)
{
    Irp->IoStatus.Status = status;
    Irp->IoStatus.Information = info;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return status;
}

NTSTATUS BuzonCreateClose(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    return Completar(Irp, STATUS_SUCCESS, 0);
}

NTSTATUS BuzonWrite(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PDEVICE_EXTENSION ext = (PDEVICE_EXTENSION)DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION pila = IoGetCurrentIrpStackLocation(Irp);
    ULONG len = pila->Parameters.Write.Length;
    if (len > TAM_BUZON) return Completar(Irp, STATUS_BUFFER_OVERFLOW, 0);
    RtlCopyMemory(ext->Mensaje, Irp->AssociatedIrp.SystemBuffer, len);
    ext->Longitud = len;
    DbgPrint("Buzon: guardados %lu bytes\n", len);
    return Completar(Irp, STATUS_SUCCESS, len);
}

NTSTATUS BuzonRead(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PDEVICE_EXTENSION ext = (PDEVICE_EXTENSION)DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION pila = IoGetCurrentIrpStackLocation(Irp);
    ULONG len = pila->Parameters.Read.Length;
    if (len < ext->Longitud) return Completar(Irp, STATUS_BUFFER_TOO_SMALL, 0);
    RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, ext->Mensaje, ext->Longitud);
    return Completar(Irp, STATUS_SUCCESS, ext->Longitud);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING nombre = RTL_CONSTANT_STRING(L"\\Device\\Buzon");
    UNICODE_STRING enlace = RTL_CONSTANT_STRING(L"\\??\\Buzon");
    PDEVICE_OBJECT dev;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(RegistryPath);
    status = IoCreateDevice(DriverObject, sizeof(DEVICE_EXTENSION), &nombre, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &dev);
    if (!NT_SUCCESS(status)) return status;
    status = IoCreateSymbolicLink(&enlace, &nombre);
    if (!NT_SUCCESS(status)) { IoDeleteDevice(dev); return status; }
    dev->Flags |= DO_BUFFERED_IO;
    DriverObject->MajorFunction[IRP_MJ_CREATE] = BuzonCreateClose;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = BuzonCreateClose;
    DriverObject->MajorFunction[IRP_MJ_WRITE] = BuzonWrite;
    DriverObject->MajorFunction[IRP_MJ_READ] = BuzonRead;
    DriverObject->DriverUnload = BuzonUnload;
    return STATUS_SUCCESS;
}
)C";
static const wchar_t* kRwCli = LR"C(HANDLE h = CreateFileW(L"\\\\.\\Buzon", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
char texto[] = "mensaje en el buzon";
DWORD escritos = 0, leidos = 0;
WriteFile(h, texto, sizeof(texto), &escritos, NULL);
char leido[64] = { 0 };
ReadFile(h, leido, sizeof(leido), &leidos, NULL);
printf("escritos=%lu leidos=%lu -> %s\n", escritos, leidos, leido);
CloseHandle(h);
)C";

static const wchar_t* kSecDrv = LR"C(// Guardian.c — seguridad del dispositivo: IoCreateDeviceSecure (SDDL) + IOCTL que exige escritura.
#include <ntddk.h>
#include <wdmsec.h>
#include "comun.h"

VOID GuardianUnload(PDRIVER_OBJECT DriverObject)
{
    UNICODE_STRING enlace = RTL_CONSTANT_STRING(L"\\??\\Guardian");
    IoDeleteSymbolicLink(&enlace);
    IoDeleteDevice(DriverObject->DeviceObject);
}

NTSTATUS GuardianDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION pila = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS status = STATUS_SUCCESS;
    UNREFERENCED_PARAMETER(DeviceObject);
    if (pila->MajorFunction == IRP_MJ_DEVICE_CONTROL) {
        if (pila->Parameters.DeviceIoControl.IoControlCode == IOCTL_GUARDIAN_CONFIGURAR) {
            DbgPrint("Guardian: configuracion cambiada por el PID %lu\n", (ULONG)(ULONG_PTR)PsGetCurrentProcessId());
        } else if (pila->Parameters.DeviceIoControl.IoControlCode == IOCTL_GUARDIAN_CONSULTAR) {
            DbgPrint("Guardian: consulta\n");
        } else {
            status = STATUS_INVALID_DEVICE_REQUEST;
        }
    }
    Irp->IoStatus.Status = status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return status;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING nombre = RTL_CONSTANT_STRING(L"\\Device\\Guardian");
    UNICODE_STRING enlace = RTL_CONSTANT_STRING(L"\\??\\Guardian");
    // SYSTEM y Administradores: todo. Usuarios (BU): solo lectura.
    UNICODE_STRING sddl = RTL_CONSTANT_STRING(L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GR;;;BU)");
    PDEVICE_OBJECT dev;
    NTSTATUS status;
    int i;
    UNREFERENCED_PARAMETER(RegistryPath);
    status = IoCreateDeviceSecure(DriverObject, 0, &nombre, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &sddl, NULL, &dev);
    if (!NT_SUCCESS(status)) return status;
    status = IoCreateSymbolicLink(&enlace, &nombre);
    if (!NT_SUCCESS(status)) { IoDeleteDevice(dev); return status; }
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) DriverObject->MajorFunction[i] = GuardianDispatch;
    DriverObject->DriverUnload = GuardianUnload;
    return STATUS_SUCCESS;
}
)C";
static const wchar_t* kSecHdr = LR"C(// comun.h — cabecera compartida entre el driver y los programas de usuario
#pragma once
#define IOCTL_GUARDIAN_CONSULTAR   CTL_CODE(FILE_DEVICE_UNKNOWN, 0x900, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_GUARDIAN_CONFIGURAR  CTL_CODE(FILE_DEVICE_UNKNOWN, 0x901, METHOD_BUFFERED, FILE_WRITE_ACCESS)
)C";
static const wchar_t* kSecUser = LR"C(// Usuario estándar (integridad media): el SDDL solo le da lectura.
HANDLE rw = CreateFileW(L"\\\\.\\Guardian", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
printf("lectura+escritura: %p (error %lu)\n", rw, GetLastError());
HANDLE r = CreateFileW(L"\\\\.\\Guardian", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
DWORD n = 0;
BOOL consulta = DeviceIoControl(r, IOCTL_GUARDIAN_CONSULTAR, NULL, 0, NULL, 0, &n, NULL);
BOOL config = DeviceIoControl(r, IOCTL_GUARDIAN_CONFIGURAR, NULL, 0, NULL, 0, &n, NULL);
printf("consultar=%d configurar=%d (error %lu)\n", consulta, config, GetLastError());
CloseHandle(r);
)C";
static const wchar_t* kSecAdmin = LR"C(// Administrador elevado (integridad alta): BUILTIN\Administradores habilitado en el token.
HANDLE h = CreateFileW(L"\\\\.\\Guardian", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
DWORD n = 0;
BOOL config = DeviceIoControl(h, IOCTL_GUARDIAN_CONFIGURAR, NULL, 0, NULL, 0, &n, NULL);
printf("configurar=%d\n", config);
CloseHandle(h);
)C";
static const wchar_t* kSecLow = LR"C(// Proceso en sandbox (integridad BAJA): aunque el SDDL le diera escritura, NO_WRITE_UP la bloquea.
HANDLE h = CreateFileW(L"\\\\.\\Guardian", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
printf("low rw: %p error %lu\n", h, GetLastError());
HANDLE r = CreateFileW(L"\\\\.\\Guardian", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
printf("low r: %p\n", r);
)C";

static const wchar_t* kNeitherDrv = LR"C(// Lector.c — METHOD_NEITHER: el driver recibe punteros de USUARIO sin validar.
#include <ntddk.h>

#define IOCTL_LEER_INSEGURO CTL_CODE(FILE_DEVICE_UNKNOWN, 0xA00, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_LEER_SEGURO   CTL_CODE(FILE_DEVICE_UNKNOWN, 0xA01, METHOD_NEITHER, FILE_ANY_ACCESS)

VOID LectorUnload(PDRIVER_OBJECT DriverObject)
{
    UNICODE_STRING enlace = RTL_CONSTANT_STRING(L"\\??\\Lector");
    IoDeleteSymbolicLink(&enlace);
    IoDeleteDevice(DriverObject->DeviceObject);
}

NTSTATUS LectorDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION pila = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS status = STATUS_SUCCESS;
    PULONG p = (PULONG)pila->Parameters.DeviceIoControl.Type3InputBuffer;
    ULONG valor = 0;
    UNREFERENCED_PARAMETER(DeviceObject);

    if (pila->MajorFunction == IRP_MJ_DEVICE_CONTROL) {
        switch (pila->Parameters.DeviceIoControl.IoControlCode) {
        case IOCTL_LEER_INSEGURO:
            // MAL: se desreferencia un puntero del usuario sin __try ni ProbeForRead
            valor = *p;
            DbgPrint("Lector (inseguro): %lu\n", valor);
            break;
        case IOCTL_LEER_SEGURO:
            __try {
                ProbeForRead(p, sizeof(ULONG), sizeof(ULONG));
                valor = *p;
                DbgPrint("Lector (seguro): %lu\n", valor);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                status = GetExceptionCode();
                DbgPrint("Lector: puntero invalido, excepcion 0x%08X capturada\n", status);
            }
            break;
        default:
            status = STATUS_INVALID_DEVICE_REQUEST;
        }
    }
    Irp->IoStatus.Status = status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return status;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING nombre = RTL_CONSTANT_STRING(L"\\Device\\Lector");
    UNICODE_STRING enlace = RTL_CONSTANT_STRING(L"\\??\\Lector");
    PDEVICE_OBJECT dev;
    NTSTATUS status;
    int i;
    UNREFERENCED_PARAMETER(RegistryPath);
    status = IoCreateDevice(DriverObject, 0, &nombre, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &dev);
    if (!NT_SUCCESS(status)) return status;
    IoCreateSymbolicLink(&enlace, &nombre);
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) DriverObject->MajorFunction[i] = LectorDispatch;
    DriverObject->DriverUnload = LectorUnload;
    return STATUS_SUCCESS;
}
)C";
static const wchar_t* kNeitherCli = LR"C(HANDLE h = CreateFileW(L"\\\\.\\Lector", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
ULONG numero = 1234;
DWORD n = 0;
// 1) Puntero válido: funciona (pero el driver inseguro sigue siendo peligroso)
DeviceIoControl(h, IOCTL_LEER_INSEGURO, &numero, sizeof(numero), NULL, 0, &n, NULL);
// 2) Puntero basura contra la versión segura: el driver captura la excepción
BOOL ok = DeviceIoControl(h, IOCTL_LEER_SEGURO, (PVOID)0x41414140, 4, NULL, 0, &n, NULL);
printf("seguro con puntero basura: ok=%d error=%lu\n", ok, GetLastError());
// 3) El mismo puntero basura contra la versión insegura: pantallazo azul
DeviceIoControl(h, IOCTL_LEER_INSEGURO, (PVOID)0x41414140, 4, NULL, 0, &n, NULL);
)C";

static const wchar_t* kBugsDrv = LR"C(// Errores.c — un IOCTL por cada error clásico. Ejecuta el cliente sentencia a sentencia.
#include <ntddk.h>
#include "comun.h"

VOID ErroresUnload(PDRIVER_OBJECT DriverObject)
{
    UNICODE_STRING enlace = RTL_CONSTANT_STRING(L"\\??\\Errores");
    IoDeleteSymbolicLink(&enlace);
    IoDeleteDevice(DriverObject->DeviceObject);
}

NTSTATUS ErroresDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION pila = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS status = STATUS_SUCCESS;
    ULONG_PTR info = 0;
    UNREFERENCED_PARAMETER(DeviceObject);
    if (pila->MajorFunction != IRP_MJ_DEVICE_CONTROL) {
        Irp->IoStatus.Status = STATUS_SUCCESS;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_SUCCESS;
    }
    switch (pila->Parameters.DeviceIoControl.IoControlCode) {
    case IOCTL_FUGA_INFO:
        // Information mayor que el búfer de salida: el I/O manager copia de más
        info = 64;
        break;
    case IOCTL_SIN_COMPLETAR:
        // se olvida IoCompleteRequest: el IRP queda colgado en el hilo
        return STATUS_SUCCESS;
    case IOCTL_DESBORDAR_POOL: {
        PUCHAR copia = (PUCHAR)ExAllocatePool2(POOL_FLAG_NON_PAGED, 8, 'rrEE');
        if (!copia) { status = STATUS_INSUFFICIENT_RESOURCES; break; }
        // sin comprobar el tamaño de la entrada: si es > 8 bytes se corrompe el pool
        RtlCopyMemory(copia, Irp->AssociatedIrp.SystemBuffer, pila->Parameters.DeviceIoControl.InputBufferLength);
        ExFreePoolWithTag(copia, 'rrEE');
        break;
    }
    case IOCTL_DOBLE_COMPLETADO:
        Irp->IoStatus.Status = STATUS_SUCCESS;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        break;   // ...y se vuelve a completar abajo
    default:
        status = STATUS_INVALID_DEVICE_REQUEST;
    }
    Irp->IoStatus.Status = status;
    Irp->IoStatus.Information = info;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return status;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING nombre = RTL_CONSTANT_STRING(L"\\Device\\Errores");
    UNICODE_STRING enlace = RTL_CONSTANT_STRING(L"\\??\\Errores");
    PDEVICE_OBJECT dev;
    NTSTATUS status;
    int i;
    UNREFERENCED_PARAMETER(RegistryPath);
    status = IoCreateDevice(DriverObject, 0, &nombre, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &dev);
    if (!NT_SUCCESS(status)) return status;
    IoCreateSymbolicLink(&enlace, &nombre);
    dev->Flags |= DO_BUFFERED_IO;
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) DriverObject->MajorFunction[i] = ErroresDispatch;
    DriverObject->DriverUnload = ErroresUnload;
    return STATUS_SUCCESS;
}
)C";
static const wchar_t* kBugsHdr = LR"C(#pragma once
#define IOCTL_FUGA_INFO         CTL_CODE(FILE_DEVICE_UNKNOWN, 0xB00, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_SIN_COMPLETAR     CTL_CODE(FILE_DEVICE_UNKNOWN, 0xB01, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_DESBORDAR_POOL    CTL_CODE(FILE_DEVICE_UNKNOWN, 0xB02, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_DOBLE_COMPLETADO  CTL_CODE(FILE_DEVICE_UNKNOWN, 0xB03, METHOD_BUFFERED, FILE_ANY_ACCESS)
)C";
static const wchar_t* kBugsCli = LR"C(// Ejecuta paso a paso y observa cada fallo en el flujo y en el lienzo.
HANDLE h = CreateFileW(L"\\\\.\\Errores", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
char salida[16];
HANDLE copiaDelHandle = h;   // declarada DESPUÉS: queda por debajo de 'salida' en la pila
DWORD n = 0;
// 1) Information = 64 con un búfer de 16: se pisan las variables vecinas de la pila
DeviceIoControl(h, IOCTL_FUGA_INFO, NULL, 0, salida, sizeof(salida), &n, NULL);
printf("h antes=%p ahora=%p (n=%lu)\n", copiaDelHandle, h, n);
// 2) IRP sin completar: el proceso no podrá terminar
DeviceIoControl(copiaDelHandle, IOCTL_SIN_COMPLETAR, NULL, 0, NULL, 0, &n, NULL);
// 3) Entrada de 32 bytes copiada en una reserva de 8: BAD_POOL_HEADER
char grande[32] = "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";
DeviceIoControl(copiaDelHandle, IOCTL_DESBORDAR_POOL, grande, sizeof(grande), NULL, 0, &n, NULL);
)C";

static const wchar_t* kCtxDrv = LR"C(// Contador.c — contexto por apertura en FILE_OBJECT->FsContext; se libera en IRP_MJ_CLOSE.
#include <ntddk.h>

#define IOCTL_CONTADOR_INCREMENTAR CTL_CODE(FILE_DEVICE_UNKNOWN, 0xC00, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define ETIQUETA 'tnoC'

typedef struct _CONTEXTO_APERTURA {
    ULONG Llamadas;
    ULONG Pid;
} CONTEXTO_APERTURA, *PCONTEXTO_APERTURA;

VOID ContadorUnload(PDRIVER_OBJECT DriverObject)
{
    UNICODE_STRING enlace = RTL_CONSTANT_STRING(L"\\??\\Contador");
    IoDeleteSymbolicLink(&enlace);
    IoDeleteDevice(DriverObject->DeviceObject);
}

NTSTATUS ContadorDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION pila = IoGetCurrentIrpStackLocation(Irp);
    PCONTEXTO_APERTURA ctx = (PCONTEXTO_APERTURA)pila->FileObject->FsContext;
    NTSTATUS status = STATUS_SUCCESS;
    ULONG_PTR info = 0;
    UNREFERENCED_PARAMETER(DeviceObject);

    switch (pila->MajorFunction) {
    case IRP_MJ_CREATE:
        ctx = (PCONTEXTO_APERTURA)ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(CONTEXTO_APERTURA), ETIQUETA);
        if (!ctx) { status = STATUS_INSUFFICIENT_RESOURCES; break; }
        ctx->Pid = (ULONG)(ULONG_PTR)PsGetCurrentProcessId();
        pila->FileObject->FsContext = ctx;
        DbgPrint("Contador: nueva apertura del PID %lu\n", ctx->Pid);
        break;
    case IRP_MJ_DEVICE_CONTROL:
        if (pila->Parameters.DeviceIoControl.IoControlCode == IOCTL_CONTADOR_INCREMENTAR &&
            pila->Parameters.DeviceIoControl.OutputBufferLength >= sizeof(ULONG)) {
            ctx->Llamadas++;
            *(PULONG)Irp->AssociatedIrp.SystemBuffer = ctx->Llamadas;
            info = sizeof(ULONG);
        } else status = STATUS_INVALID_PARAMETER;
        break;
    case IRP_MJ_CLEANUP:
        DbgPrint("Contador: CLEANUP (llamadas en esta apertura: %lu)\n", ctx->Llamadas);
        break;
    case IRP_MJ_CLOSE:
        if (ctx) ExFreePoolWithTag(ctx, ETIQUETA);
        pila->FileObject->FsContext = NULL;
        break;
    }
    Irp->IoStatus.Status = status;
    Irp->IoStatus.Information = info;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return status;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING nombre = RTL_CONSTANT_STRING(L"\\Device\\Contador");
    UNICODE_STRING enlace = RTL_CONSTANT_STRING(L"\\??\\Contador");
    PDEVICE_OBJECT dev;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(RegistryPath);
    status = IoCreateDevice(DriverObject, 0, &nombre, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &dev);
    if (!NT_SUCCESS(status)) return status;
    IoCreateSymbolicLink(&enlace, &nombre);
    dev->Flags |= DO_BUFFERED_IO;
    DriverObject->MajorFunction[IRP_MJ_CREATE] = ContadorDispatch;
    DriverObject->MajorFunction[IRP_MJ_CLEANUP] = ContadorDispatch;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = ContadorDispatch;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = ContadorDispatch;
    DriverObject->DriverUnload = ContadorUnload;
    return STATUS_SUCCESS;
}
)C";
static const wchar_t* kCtxCli = LR"C(// Dos aperturas = dos FILE_OBJECT con contadores independientes.
HANDLE a = CreateFileW(L"\\\\.\\Contador", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
HANDLE b = CreateFileW(L"\\\\.\\Contador", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
ULONG valor = 0;
DWORD n = 0;
DeviceIoControl(a, IOCTL_CONTADOR_INCREMENTAR, NULL, 0, &valor, sizeof(valor), &n, NULL);
DeviceIoControl(a, IOCTL_CONTADOR_INCREMENTAR, NULL, 0, &valor, sizeof(valor), &n, NULL);
printf("handle a: %lu llamadas\n", valor);
DeviceIoControl(b, IOCTL_CONTADOR_INCREMENTAR, NULL, 0, &valor, sizeof(valor), &n, NULL);
printf("handle b: %lu llamadas\n", valor);
CloseHandle(a);
CloseHandle(b);
)C";

static const wchar_t* kMdlDrv = LR"C(// Espejo.c — METHOD_OUT_DIRECT: el driver escribe en las páginas del usuario a través de un MDL.
#include <ntddk.h>

#define IOCTL_ESPEJO_RELLENAR CTL_CODE(FILE_DEVICE_UNKNOWN, 0xD00, METHOD_OUT_DIRECT, FILE_ANY_ACCESS)

VOID EspejoUnload(PDRIVER_OBJECT DriverObject)
{
    UNICODE_STRING enlace = RTL_CONSTANT_STRING(L"\\??\\Espejo");
    IoDeleteSymbolicLink(&enlace);
    IoDeleteDevice(DriverObject->DeviceObject);
}

NTSTATUS EspejoDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION pila = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS status = STATUS_SUCCESS;
    ULONG_PTR info = 0;
    UNREFERENCED_PARAMETER(DeviceObject);
    if (pila->MajorFunction == IRP_MJ_DEVICE_CONTROL &&
        pila->Parameters.DeviceIoControl.IoControlCode == IOCTL_ESPEJO_RELLENAR) {
        ULONG len = pila->Parameters.DeviceIoControl.OutputBufferLength;
        PUCHAR destino = NULL;
        ULONG i;
        if (Irp->MdlAddress == NULL) status = STATUS_INVALID_PARAMETER;
        else destino = (PUCHAR)MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority);
        if (NT_SUCCESS(status) && destino == NULL) status = STATUS_INSUFFICIENT_RESOURCES;
        if (NT_SUCCESS(status)) {
            for (i = 0; i < len; i++) destino[i] = (UCHAR)('a' + (i % 26));
            info = len;
        }
    }
    Irp->IoStatus.Status = status;
    Irp->IoStatus.Information = info;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return status;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING nombre = RTL_CONSTANT_STRING(L"\\Device\\Espejo");
    UNICODE_STRING enlace = RTL_CONSTANT_STRING(L"\\??\\Espejo");
    PDEVICE_OBJECT dev;
    NTSTATUS status;
    int i;
    UNREFERENCED_PARAMETER(RegistryPath);
    status = IoCreateDevice(DriverObject, 0, &nombre, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &dev);
    if (!NT_SUCCESS(status)) return status;
    IoCreateSymbolicLink(&enlace, &nombre);
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) DriverObject->MajorFunction[i] = EspejoDispatch;
    DriverObject->DriverUnload = EspejoUnload;
    return STATUS_SUCCESS;
}
)C";
static const wchar_t* kMdlCli = LR"C(HANDLE h = CreateFileW(L"\\\\.\\Espejo", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
char pagina[27] = { 0 };
DWORD n = 0;
DeviceIoControl(h, IOCTL_ESPEJO_RELLENAR, NULL, 0, pagina, 26, &n, NULL);
printf("%lu bytes escritos por el driver directamente en mi memoria: %s\n", n, pagina);
CloseHandle(h);
)C";

static const wchar_t* kNoLinkDrv = LR"C(// Olvido.c — crea el dispositivo pero OLVIDA el enlace simbólico.
#include <ntddk.h>

VOID OlvidoUnload(PDRIVER_OBJECT DriverObject)
{
    IoDeleteDevice(DriverObject->DeviceObject);
}

NTSTATUS OlvidoCreateClose(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING nombre = RTL_CONSTANT_STRING(L"\\Device\\Olvido");
    PDEVICE_OBJECT dev;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(RegistryPath);
    status = IoCreateDevice(DriverObject, 0, &nombre, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &dev);
    if (!NT_SUCCESS(status)) return status;
    // falta: IoCreateSymbolicLink(&enlace, &nombre);
    DriverObject->MajorFunction[IRP_MJ_CREATE] = OlvidoCreateClose;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = OlvidoCreateClose;
    DriverObject->DriverUnload = OlvidoUnload;
    return STATUS_SUCCESS;
}
)C";
static const wchar_t* kNoLinkCli = LR"C(// 1) Falla: no existe \GLOBAL??\Olvido. Usa el arreglo rápido del panel de flujo.
HANDLE h = CreateFileW(L"\\\\.\\Olvido", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
printf("por enlace: %p error %lu\n", h, GetLastError());
// 2) Error típico: una sola barra es una ruta de DISCO, no del Object Manager
HANDLE d = CreateFileW(L"\\Device\\Olvido", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
// 3) Correcto sin enlace: pasar por GLOBALROOT
HANDLE g = CreateFileW(L"\\\\.\\GLOBALROOT\\Device\\Olvido", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
printf("por GLOBALROOT: %p\n", g);
CloseHandle(g);
)C";

static const wchar_t* kBlankDrv = LR"C(#include <ntddk.h>

VOID MiUnload(PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    DriverObject->DriverUnload = MiUnload;
    DbgPrint("MiDriver: hola desde DriverEntry\n");
    return STATUS_SUCCESS;
}
)C";

