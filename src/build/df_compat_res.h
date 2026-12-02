// Generado a partir de df_compat.h
#pragma once
static const char* kDfCompat = R"DFCOMPAT(/* df_compat.h — compatibilidad de DriverForge para compilar drivers WDM con MinGW-w64.
 * Se incluye automáticamente (-include) SOLO al compilar con MinGW. Con WDK + MSVC no se usa.
 *  - ExAllocatePool2 / POOL_FLAG_*  : no existen en los headers de MinGW → ExAllocatePoolWithTag + RtlZeroMemory.
 *  - IoCreateDeviceSecure           : MinGW declara la función pero no trae wdmsec.lib → implementación propia
 *                                     que crea el dispositivo y le aplica una DACL construida a partir del SDDL
 *                                     (subconjunto: D:P(A;;GA|GR|GW|GX|FA|FR|FW;;;SY|BA|BU|WD|AU|LS|NS|RC)).
 *  - __try/__except                 : GCC no implementa SEH de MSVC. Se traduce a bloques normales: el código
 *                                     compila, pero las excepciones NO se capturan. Para drivers que dependan de
 *                                     __try/__except usa WDK + MSVC.
 */
#pragma once
#include <ntifs.h>
#include <wdmsec.h>
#include <ntstrsafe.h>
#include <dpfilter.h>

#ifndef POOL_FLAG_NON_PAGED
#define POOL_FLAG_REQUIRED_START          0x0000000000000001ULL
#define POOL_FLAG_USE_QUOTA               0x0000000000000001ULL
#define POOL_FLAG_UNINITIALIZED           0x0000000000000002ULL
#define POOL_FLAG_SESSION                 0x0000000000000004ULL
#define POOL_FLAG_CACHE_ALIGNED           0x0000000000000008ULL
#define POOL_FLAG_RAISE_ON_FAILURE        0x0000000000000020ULL
#define POOL_FLAG_NON_PAGED               0x0000000000000040ULL
#define POOL_FLAG_NON_PAGED_EXECUTE       0x0000000000000080ULL
#define POOL_FLAG_PAGED                   0x0000000000000100ULL
typedef ULONG64 POOL_FLAGS;
#endif
#ifndef NonPagedPoolNx
#define NonPagedPoolNx ((POOL_TYPE)512)
#endif

static __inline PVOID DfExAllocatePool2(POOL_FLAGS Flags, SIZE_T Bytes, ULONG Tag)
{
    POOL_TYPE t = (Flags & POOL_FLAG_PAGED) ? PagedPool : ((Flags & POOL_FLAG_NON_PAGED_EXECUTE) ? NonPagedPool : NonPagedPoolNx);
    PVOID p = ExAllocatePoolWithTag(t, Bytes, Tag);
    if (p && !(Flags & POOL_FLAG_UNINITIALIZED)) RtlZeroMemory(p, Bytes);
    return p;
}
#define ExAllocatePool2 DfExAllocatePool2
static __inline PVOID DfExAllocatePoolZero(POOL_TYPE Type, SIZE_T Bytes, ULONG Tag)
{
    PVOID p = ExAllocatePoolWithTag(Type, Bytes, Tag);
    if (p) RtlZeroMemory(p, Bytes);
    return p;
}
#define ExAllocatePoolZero DfExAllocatePoolZero

/* ---- IoCreateDeviceSecure (subconjunto de SDDL) ---- */
static __inline int DfSddlSid(const WCHAR* a, PSID sid)
{
    static UCHAR sy[] = { 1, 1, 0, 0, 0, 0, 0, 5, 18, 0, 0, 0 };
    static UCHAR ls[] = { 1, 1, 0, 0, 0, 0, 0, 5, 19, 0, 0, 0 };
    static UCHAR ns[] = { 1, 1, 0, 0, 0, 0, 0, 5, 20, 0, 0, 0 };
    static UCHAR au[] = { 1, 1, 0, 0, 0, 0, 0, 5, 11, 0, 0, 0 };
    static UCHAR rc[] = { 1, 1, 0, 0, 0, 0, 0, 5, 12, 0, 0, 0 };
    static UCHAR wd[] = { 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0 };
    static UCHAR ba[] = { 1, 2, 0, 0, 0, 0, 0, 5, 32, 0, 0, 0, 0x20, 2, 0, 0 };
    static UCHAR bu[] = { 1, 2, 0, 0, 0, 0, 0, 5, 32, 0, 0, 0, 0x21, 2, 0, 0 };
    const UCHAR* s = 0; ULONG n = 12;
    if (a[0] == L'S' && a[1] == L'Y') s = sy; else if (a[0] == L'L' && a[1] == L'S') s = ls; else if (a[0] == L'N' && a[1] == L'S') s = ns;
    else if (a[0] == L'A' && a[1] == L'U') s = au; else if (a[0] == L'R' && a[1] == L'C') s = rc; else if (a[0] == L'W' && a[1] == L'D') s = wd;
    else if (a[0] == L'B' && a[1] == L'A') { s = ba; n = 16; } else if (a[0] == L'B' && a[1] == L'U') { s = bu; n = 16; }
    if (!s) return 0;
    RtlCopyMemory(sid, s, n);
    return (int)n;
}
static __inline ACCESS_MASK DfSddlRights(const WCHAR* r, ULONG len)
{
    ACCESS_MASK m = 0; ULONG i;
    for (i = 0; i + 1 < len + 1 && i < len; i += 2) {
        WCHAR a = r[i], b = r[i + 1];
        if (a == L'G' && b == L'A') m |= FILE_ALL_ACCESS;
        else if (a == L'G' && b == L'R') m |= FILE_GENERIC_READ;
        else if (a == L'G' && b == L'W') m |= FILE_GENERIC_WRITE;
        else if (a == L'G' && b == L'X') m |= FILE_GENERIC_EXECUTE;
        else if (a == L'F' && b == L'A') m |= FILE_ALL_ACCESS;
        else if (a == L'F' && b == L'R') m |= FILE_GENERIC_READ;
        else if (a == L'F' && b == L'W') m |= FILE_GENERIC_WRITE;
        else if (a == L'F' && b == L'X') m |= FILE_GENERIC_EXECUTE;
        else if (a == L'R' && b == L'C') m |= READ_CONTROL;
        else if (a == L'W' && b == L'D') m |= WRITE_DAC;
        else if (a == L'W' && b == L'O') m |= WRITE_OWNER;
        else if (a == L'S' && b == L'D') m |= DELETE;
    }
    return m;
}
static __inline NTSTATUS DfApplySddl(PDEVICE_OBJECT dev, PCUNICODE_STRING sddl)
{
    UCHAR aclBuf[512]; SECURITY_DESCRIPTOR sd; PACL acl = (PACL)aclBuf; HANDLE h = NULL; NTSTATUS st;
    const WCHAR* s = sddl->Buffer; ULONG n = sddl->Length / sizeof(WCHAR), i = 0;
    st = RtlCreateAcl(acl, sizeof(aclBuf), ACL_REVISION); if (!NT_SUCCESS(st)) return st;
    while (i < n && s[i] != L'(') i++;
    while (i < n && s[i] == L'(') {
        ULONG f[6], k = 0, j = i + 1; UCHAR sid[16]; ACCESS_MASK m;
        f[0] = j;
        while (j < n && s[j] != L')') { if (s[j] == L';' && k < 5) f[++k] = j + 1; j++; }
        if (j >= n || k != 5 || s[f[0]] != L'A') return STATUS_INVALID_PARAMETER;
        m = DfSddlRights(&s[f[2]], f[3] - 1 - f[2]);
        if (!DfSddlSid(&s[f[5]], (PSID)sid)) return STATUS_INVALID_PARAMETER;
        st = RtlAddAccessAllowedAce(acl, ACL_REVISION, m, (PSID)sid); if (!NT_SUCCESS(st)) return st;
        i = j + 1;
    }
    st = RtlCreateSecurityDescriptor(&sd, SECURITY_DESCRIPTOR_REVISION); if (!NT_SUCCESS(st)) return st;
    st = RtlSetDaclSecurityDescriptor(&sd, TRUE, acl, FALSE); if (!NT_SUCCESS(st)) return st;
    st = ObOpenObjectByPointer(dev, OBJ_KERNEL_HANDLE, NULL, WRITE_DAC, NULL, KernelMode, &h);
    if (!NT_SUCCESS(st)) return st;
    st = ZwSetSecurityObject(h, DACL_SECURITY_INFORMATION, &sd);
    ZwClose(h);
    return st;
}
static __inline NTSTATUS DfIoCreateDeviceSecure(PDRIVER_OBJECT DriverObject, ULONG ExtSize, PUNICODE_STRING Name, DEVICE_TYPE Type, ULONG Chars, BOOLEAN Excl,
                                                PCUNICODE_STRING Sddl, LPCGUID Guid, PDEVICE_OBJECT* Out)
{
    NTSTATUS st = IoCreateDevice(DriverObject, ExtSize, Name, Type, Chars, Excl, Out);
    (void)Guid;
    if (!NT_SUCCESS(st)) return st;
    st = DfApplySddl(*Out, Sddl);
    if (!NT_SUCCESS(st)) { IoDeleteDevice(*Out); *Out = NULL; }
    return st;
}
#undef IoCreateDeviceSecure
#define IoCreateDeviceSecure DfIoCreateDeviceSecure

/* ---- SEH: GCC no lo implementa (ver arriba) ---- */
#ifndef __DF_NO_SEH_SHIM
#define __try        if (1)
#define __except(x)  else if (((void)(x), 0))
#define __finally    if (1)
#define __leave      do {} while (0)
#undef GetExceptionCode
#define GetExceptionCode() ((NTSTATUS)STATUS_UNSUCCESSFUL)
#endif
#ifndef EXCEPTION_EXECUTE_HANDLER
#define EXCEPTION_EXECUTE_HANDLER 1
#endif
)DFCOMPAT";
