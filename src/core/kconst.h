#pragma once
#include "cutil.h"
namespace df {
// Constantes de las cabeceras de Windows (ntstatus.h, wdm.h, winioctl.h, winnt.h, winbase.h, winerror.h…)
bool BuiltinConstant(const std::wstring& name, i64& v);
bool PredefinedMacro(const std::wstring& name, bool kernel);
// Nombre simbólico de un valor dentro de una familia (STATUS_, ERROR_, IRP_MJ_…) o "" si no se conoce
std::wstring ConstName(const std::wstring& prefix, u64 v);
std::vector<std::wstring> ConstNamesWithPrefix(const std::wstring& prefix);
// Esquemas de objetos del kernel (definidos en schema.cpp)
int KObjSize(const std::wstring& schema);
std::vector<const wchar_t*> KObjNames();
// Errores
std::wstring NtStatusText(u32 st);                 // "STATUS_ACCESS_DENIED (0xC0000022)"
u32 NtStatusToWin32(u32 st);
std::wstring Win32ErrorText(u32 e);                // "ERROR_ACCESS_DENIED (5): Acceso denegado."
}
