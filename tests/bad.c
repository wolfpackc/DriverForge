#include <ntddk.h>
#define IOCTL_DOUBLE   CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_NEITHER  CTL_CODE(FILE_DEVICE_UNKNOWN, 0x802, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_LEAK     CTL_CODE(FILE_DEVICE_UNKNOWN, 0x803, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_NOCOMP   CTL_CODE(FILE_DEVICE_UNKNOWN, 0x804, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_POOL     CTL_CODE(FILE_DEVICE_UNKNOWN, 0x805, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_SAFE     CTL_CODE(FILE_DEVICE_UNKNOWN, 0x806, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_ADMIN    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x807, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_DIRECT   CTL_CODE(FILE_DEVICE_UNKNOWN, 0x808, METHOD_OUT_DIRECT, FILE_ANY_ACCESS)
#define TAG 'daB '

NTSTATUS Dispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION st = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS status = STATUS_SUCCESS;
    ULONG_PTR info = 0;
    UNREFERENCED_PARAMETER(DeviceObject);
    if (st->MajorFunction != IRP_MJ_DEVICE_CONTROL) {
        Irp->IoStatus.Status = STATUS_SUCCESS; Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_SUCCESS;
    }
    switch (st->Parameters.DeviceIoControl.IoControlCode) {
    case IOCTL_DOUBLE:
        Irp->IoStatus.Status = STATUS_SUCCESS;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        break;
    case IOCTL_NEITHER: {
        PULONG p = (PULONG)st->Parameters.DeviceIoControl.Type3InputBuffer;
        DbgPrint("valor %lu\n", *p);
        break;
    }
    case IOCTL_SAFE: {
        PULONG p = (PULONG)st->Parameters.DeviceIoControl.Type3InputBuffer;
        __try {
            ProbeForRead(p, sizeof(ULONG), sizeof(ULONG));
            DbgPrint("valor seguro %lu\n", *p);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            status = GetExceptionCode();
            DbgPrint("excepcion capturada %08X\n", status);
        }
        break;
    }
    case IOCTL_LEAK:
        info = 64;   // devuelve más de lo que cabe
        break;
    case IOCTL_NOCOMP:
        return STATUS_SUCCESS;
    case IOCTL_POOL: {
        PUCHAR buf = (PUCHAR)ExAllocatePool2(POOL_FLAG_NON_PAGED, 16, TAG);
        RtlCopyMemory(buf, Irp->AssociatedIrp.SystemBuffer, st->Parameters.DeviceIoControl.InputBufferLength);
        ExFreePoolWithTag(buf, TAG);
        break;
    }
    case IOCTL_ADMIN:
        DbgPrint("ioctl de escritura\n");
        break;
    case IOCTL_DIRECT: {
        PUCHAR out = (PUCHAR)MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority);
        if (!out) { status = STATUS_INSUFFICIENT_RESOURCES; break; }
        RtlCopyMemory(out, "DIRECTO!", 8);
        info = 8;
        break;
    }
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
    UNICODE_STRING dev = RTL_CONSTANT_STRING(L"\\Device\\Bad");
    UNICODE_STRING sym = RTL_CONSTANT_STRING(L"\\??\\Bad");
    UNICODE_STRING sddl = RTL_CONSTANT_STRING(L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GR;;;BU)");
    PDEVICE_OBJECT d;
    NTSTATUS s;
    UNREFERENCED_PARAMETER(RegistryPath);
    s = IoCreateDeviceSecure(DriverObject, 0, &dev, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &sddl, NULL, &d);
    if (!NT_SUCCESS(s)) return s;
    s = IoCreateSymbolicLink(&sym, &dev);
    for (int i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) DriverObject->MajorFunction[i] = Dispatch;
    return STATUS_SUCCESS;
}
