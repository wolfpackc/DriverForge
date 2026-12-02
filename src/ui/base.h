// DriverForge - utilidades base (Win32)
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <winternl.h>
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <set>
#include <functional>
#include <memory>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cwchar>
#include <cwctype>

#include "../core/cutil.h"
using df::u8; using df::u16; using df::u32; using df::u64; using df::i64; using df::i32;


#define APP_NAME L"DriverForge"
#define APP_VERSION L"1.0.2"

// ---------- sincronización ----------
struct SRW {
    SRWLOCK l = SRWLOCK_INIT;
    void lock() { AcquireSRWLockExclusive(&l); }
    void unlock() { ReleaseSRWLockExclusive(&l); }
};
struct Guard {
    SRW& s;
    explicit Guard(SRW& x) : s(x) { s.lock(); }
    ~Guard() { s.unlock(); }
    Guard(const Guard&) = delete;
};

// ---------- cadenas ----------
std::wstring fmt(const wchar_t* f, ...);
std::wstring hex64(u64 v);              // 0xFFFF...
std::wstring hexn(u64 v, int digits);   // sin prefijo, relleno
std::wstring hexs(u64 v);               // 0x..., mínimo
std::wstring u8w(const std::string& s); // UTF-8 -> UTF-16
std::wstring a2w(const char* s, size_t n = (size_t)-1); // ANSI -> UTF-16
std::string  w8(const std::wstring& s); // UTF-16 -> UTF-8
std::wstring lower(std::wstring s);
std::wstring upper(std::wstring s);
bool ieq(const std::wstring& a, const std::wstring& b);
bool icontains(const std::wstring& hay, const std::wstring& needle);
bool istarts(const std::wstring& s, const std::wstring& p);
bool iends(const std::wstring& s, const std::wstring& p);
std::wstring trim(const std::wstring& s);
std::vector<std::wstring> split(const std::wstring& s, wchar_t sep);
std::wstring join(const std::vector<std::wstring>& v, const std::wstring& sep);
std::wstring baseName(const std::wstring& p);
std::wstring dirName(const std::wstring& p);
std::wstring winErr(DWORD e);
std::wstring ntErr(LONG st);
std::wstring fileTimeStr(const FILETIME& ft);
std::wstring fileTimeStr(u64 ft100ns);
std::wstring nowStr(bool withMs = true);
std::wstring sizeStr(u64 bytes);
std::wstring guidStr(const GUID& g);

// ---------- rutas ----------
std::wstring appDataDir();               // %LOCALAPPDATA%\DriverForge (creada)
std::wstring subDir(const wchar_t* name); // appDataDir()\name (creada)
std::wstring sysDir();                   // C:\Windows\System32
std::wstring winDir();                   // C:\Windows
std::wstring exePath();
bool fileExists(const std::wstring& p);
bool dirExists(const std::wstring& p);
bool readFileBytes(const std::wstring& p, std::vector<u8>& out, size_t maxBytes = 512u << 20);
bool writeFileBytes(const std::wstring& p, const void* data, size_t n);
bool writeFileUtf8(const std::wstring& p, const std::wstring& text, bool bom = false);
std::wstring expandEnv(const std::wstring& s);
std::wstring normalizeImagePath(const std::wstring& raw); // \SystemRoot\..., System32\..., \??\ -> ruta Win32

// ---------- JSON mínimo ----------
std::string jsonEsc(const std::wstring& s);

struct JVal {
    enum T { Null, Bool, Num, Str, Arr, Obj } t = Null;
    bool b = false; double n = 0; std::wstring s;
    std::vector<JVal> a; std::vector<std::pair<std::wstring, JVal>> o;
    const JVal* get(const wchar_t* k) const;
    std::wstring str(const wchar_t* k, const std::wstring& d = L"") const;
    double num(const wchar_t* k, double d = 0) const;
    bool boolean(const wchar_t* k, bool d = false) const;
};
bool jsonParse(const std::string& text, JVal& out);

// ---------- log de depuración interno ----------
void dbg(const wchar_t* f, ...);

template <class T> inline T clampv(T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }
