#include "base.h"
#include <shlobj.h>

// msvcrt.dll (el CRT del sistema que usa mingw) no entiende %zu ni, en todas las versiones, %llu:
// se traducen a los modificadores de Microsoft %Iu / %I64u, que funcionan en cualquier Windows.
static std::wstring msvcrtFormat(const wchar_t* f) {
    std::wstring o; o.reserve(wcslen(f) + 8);
    for (const wchar_t* p = f; *p; p++) {
        o += *p;
        if (*p != L'%') continue;
        if (p[1] == L'%') { o += L'%'; p++; continue; }
        p++;
        while (*p && wcschr(L"-+ #0", *p)) o += *p++;
        while (*p && (iswdigit(*p) || *p == L'*' || *p == L'.')) o += *p++;
        if (p[0] == L'z') { o += L'I'; p++; }
        else if (p[0] == L'l' && p[1] == L'l') { o += L"I64"; p += 2; }
        if (!*p) break;
        o += *p;
    }
    return o;
}
std::wstring fmt(const wchar_t* f, ...) {
    va_list ap; va_start(ap, f);
    wchar_t buf[2048];
    std::wstring ff = msvcrtFormat(f);
    int n = _vsnwprintf(buf, 2047, ff.c_str(), ap);
    va_end(ap);
    if (n < 0) { buf[2047] = 0; return buf; }
    buf[n] = 0;
    return buf;
}
std::wstring hex64(u64 v) { return fmt(L"0x%016llX", (unsigned long long)v); }
std::wstring hexn(u64 v, int d) { return fmt(L"%0*llX", d, (unsigned long long)v); }
std::wstring hexs(u64 v) { return fmt(L"0x%llX", (unsigned long long)v); }

std::wstring u8w(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring r(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &r[0], n);
    return r;
}
std::wstring a2w(const char* s, size_t n) {
    if (!s) return L"";
    if (n == (size_t)-1) n = strlen(s);
    if (!n) return L"";
    int m = MultiByteToWideChar(CP_ACP, 0, s, (int)n, nullptr, 0);
    std::wstring r(m, 0);
    MultiByteToWideChar(CP_ACP, 0, s, (int)n, &r[0], m);
    return r;
}
std::string w8(const std::wstring& s) {
    if (s.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string r(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), &r[0], n, nullptr, nullptr);
    return r;
}
std::wstring lower(std::wstring s) { for (auto& c : s) c = (wchar_t)towlower(c); return s; }
std::wstring upper(std::wstring s) { for (auto& c : s) c = (wchar_t)towupper(c); return s; }
bool ieq(const std::wstring& a, const std::wstring& b) { return a.size() == b.size() && _wcsicmp(a.c_str(), b.c_str()) == 0; }
bool icontains(const std::wstring& h, const std::wstring& n) {
    if (n.empty()) return true;
    if (n.size() > h.size()) return false;
    for (size_t i = 0; i + n.size() <= h.size(); i++)
        if (_wcsnicmp(h.c_str() + i, n.c_str(), n.size()) == 0) return true;
    return false;
}
bool istarts(const std::wstring& s, const std::wstring& p) { return s.size() >= p.size() && _wcsnicmp(s.c_str(), p.c_str(), p.size()) == 0; }
bool iends(const std::wstring& s, const std::wstring& p) { return s.size() >= p.size() && _wcsicmp(s.c_str() + s.size() - p.size(), p.c_str()) == 0; }
std::wstring trim(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && iswspace(s[a])) a++;
    while (b > a && (iswspace(s[b - 1]) || s[b - 1] == 0)) b--;
    return s.substr(a, b - a);
}
std::vector<std::wstring> split(const std::wstring& s, wchar_t sep) {
    std::vector<std::wstring> r; std::wstring cur;
    for (wchar_t c : s) { if (c == sep) { r.push_back(cur); cur.clear(); } else cur += c; }
    r.push_back(cur);
    return r;
}
std::wstring join(const std::vector<std::wstring>& v, const std::wstring& sep) {
    std::wstring r;
    for (size_t i = 0; i < v.size(); i++) { if (i) r += sep; r += v[i]; }
    return r;
}
std::wstring baseName(const std::wstring& p) { size_t i = p.find_last_of(L"\\/"); return i == std::wstring::npos ? p : p.substr(i + 1); }
std::wstring dirName(const std::wstring& p) { size_t i = p.find_last_of(L"\\/"); return i == std::wstring::npos ? L"" : p.substr(0, i); }

std::wstring winErr(DWORD e) {
    wchar_t* msg = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, e, 0, (LPWSTR)&msg, 0, nullptr);
    std::wstring r = fmt(L"Error %lu (0x%08lX)", e, e);
    if (msg) { r += L": " + trim(msg); LocalFree(msg); }
    return r;
}
std::wstring ntErr(LONG st) {
    wchar_t* msg = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS, GetModuleHandleW(L"ntdll.dll"), (DWORD)st, 0, (LPWSTR)&msg, 0, nullptr);
    std::wstring r = fmt(L"NTSTATUS 0x%08lX", (unsigned long)st);
    if (msg) { r += L": " + trim(msg); LocalFree(msg); }
    return r;
}
std::wstring fileTimeStr(const FILETIME& ft) {
    if (!ft.dwHighDateTime && !ft.dwLowDateTime) return L"—";
    FILETIME lft; SYSTEMTIME st;
    FileTimeToLocalFileTime(&ft, &lft); FileTimeToSystemTime(&lft, &st);
    return fmt(L"%04u-%02u-%02u %02u:%02u:%02u", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
}
std::wstring fileTimeStr(u64 v) { FILETIME ft; ft.dwLowDateTime = (DWORD)v; ft.dwHighDateTime = (DWORD)(v >> 32); return fileTimeStr(ft); }
std::wstring nowStr(bool ms) {
    SYSTEMTIME st; GetLocalTime(&st);
    if (ms) return fmt(L"%02u:%02u:%02u.%03u", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    return fmt(L"%04u%02u%02u-%02u%02u%02u", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
}
std::wstring sizeStr(u64 b) {
    if (b < 1024) return fmt(L"%llu B", (unsigned long long)b);
    if (b < 1024 * 1024) return fmt(L"%.1f KB", b / 1024.0);
    if (b < 1024ull * 1024 * 1024) return fmt(L"%.1f MB", b / 1048576.0);
    return fmt(L"%.2f GB", b / 1073741824.0);
}
std::wstring guidStr(const GUID& g) {
    return fmt(L"{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", g.Data1, g.Data2, g.Data3, g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
}

std::wstring appDataDir() {
    static std::wstring cached;
    if (!cached.empty()) return cached;
    wchar_t* p = nullptr;
    std::wstring base;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p)) && p) { base = p; CoTaskMemFree(p); }
    else base = L".";
    cached = base + L"\\DriverForge";
    CreateDirectoryW(cached.c_str(), nullptr);
    return cached;
}
std::wstring subDir(const wchar_t* name) {
    std::wstring d = appDataDir() + L"\\" + name;
    SHCreateDirectoryExW(nullptr, d.c_str(), nullptr);
    return d;
}
std::wstring sysDir() { wchar_t b[MAX_PATH]; GetSystemDirectoryW(b, MAX_PATH); return b; }
std::wstring winDir() { wchar_t b[MAX_PATH]; GetWindowsDirectoryW(b, MAX_PATH); return b; }
std::wstring exePath() { wchar_t b[MAX_PATH * 2]; GetModuleFileNameW(nullptr, b, MAX_PATH * 2); return b; }
bool fileExists(const std::wstring& p) { DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
bool dirExists(const std::wstring& p) { DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
bool readFileBytes(const std::wstring& p, std::vector<u8>& out, size_t maxBytes) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz; GetFileSizeEx(h, &sz);
    if ((u64)sz.QuadPart > maxBytes) { CloseHandle(h); return false; }
    out.resize((size_t)sz.QuadPart);
    size_t done = 0;
    while (done < out.size()) {
        DWORD rd = 0, want = (DWORD)std::min<size_t>(out.size() - done, 16u << 20);
        if (!ReadFile(h, out.data() + done, want, &rd, nullptr) || !rd) break;
        done += rd;
    }
    CloseHandle(h);
    out.resize(done);
    return true;
}
bool writeFileBytes(const std::wstring& p, const void* data, size_t n) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0; BOOL ok = WriteFile(h, data, (DWORD)n, &wr, nullptr);
    CloseHandle(h);
    return ok && wr == n;
}
bool writeFileUtf8(const std::wstring& p, const std::wstring& text, bool bom) {
    std::string s = w8(text);
    if (bom) s = "\xEF\xBB\xBF" + s;
    return writeFileBytes(p, s.data(), s.size());
}
std::wstring expandEnv(const std::wstring& s) {
    wchar_t b[4096]; DWORD n = ExpandEnvironmentStringsW(s.c_str(), b, 4096);
    return (n && n < 4096) ? std::wstring(b) : s;
}
std::wstring normalizeImagePath(const std::wstring& raw) {
    std::wstring s = trim(raw);
    if (s.empty()) return s;
    if (s[0] == L'"') { size_t e = s.find(L'"', 1); s = s.substr(1, e == std::wstring::npos ? std::wstring::npos : e - 1); }
    s = expandEnv(s);
    std::wstring wd = winDir();
    if (istarts(s, L"\\SystemRoot\\")) return wd + s.substr(11);
    if (istarts(s, L"SystemRoot\\")) return wd + L"\\" + s.substr(11);
    if (istarts(s, L"\\??\\")) return s.substr(4);
    if (istarts(s, L"\\\\?\\")) return s.substr(4);
    if (istarts(s, L"System32\\") || istarts(s, L"SysWOW64\\")) return wd + L"\\" + s;
    if (istarts(s, L"\\Windows\\")) return wd.substr(0, 2) + s;
    return s;
}

std::string jsonEsc(const std::wstring& ws) {
    std::string s = w8(ws), r; r.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
        case '"': r += "\\\""; break; case '\\': r += "\\\\"; break;
        case '\n': r += "\\n"; break; case '\r': r += "\\r"; break; case '\t': r += "\\t"; break;
        default: if (c < 0x20) { char b[8]; sprintf(b, "\\u%04x", c); r += b; } else r += (char)c;
        }
    }
    return r;
}

const JVal* JVal::get(const wchar_t* k) const { for (auto& p : o) if (p.first == k) return &p.second; return nullptr; }
std::wstring JVal::str(const wchar_t* k, const std::wstring& d) const { auto v = get(k); return (v && v->t == Str) ? v->s : d; }
double JVal::num(const wchar_t* k, double d) const { auto v = get(k); return (v && v->t == Num) ? v->n : d; }
bool JVal::boolean(const wchar_t* k, bool d) const { auto v = get(k); return (v && v->t == Bool) ? v->b : d; }

namespace {
struct JP {
    const char* p; const char* e;
    void ws() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; }
    bool str(std::wstring& out) {
        if (p >= e || *p != '"') return false; p++;
        std::string acc;
        while (p < e && *p != '"') {
            if (*p == '\\' && p + 1 < e) {
                p++;
                char c = *p++;
                if (c == 'n') acc += '\n'; else if (c == 't') acc += '\t'; else if (c == 'r') acc += '\r';
                else if (c == 'b') acc += '\b'; else if (c == 'f') acc += '\f';
                else if (c == 'u' && p + 4 <= e) {
                    unsigned cp = strtoul(std::string(p, 4).c_str(), nullptr, 16); p += 4;
                    wchar_t wc = (wchar_t)cp; acc += w8(std::wstring(1, wc));
                } else acc += c;
            } else acc += *p++;
        }
        if (p >= e) return false; p++;
        out = u8w(acc); return true;
    }
    bool val(JVal& v) {
        ws(); if (p >= e) return false;
        if (*p == '{') {
            v.t = JVal::Obj; p++; ws();
            if (p < e && *p == '}') { p++; return true; }
            while (p < e) {
                ws(); std::wstring k; if (!str(k)) return false; ws();
                if (p >= e || *p != ':') return false; p++;
                JVal c; if (!val(c)) return false; v.o.emplace_back(k, std::move(c)); ws();
                if (p < e && *p == ',') { p++; continue; }
                if (p < e && *p == '}') { p++; return true; }
                return false;
            }
            return false;
        }
        if (*p == '[') {
            v.t = JVal::Arr; p++; ws();
            if (p < e && *p == ']') { p++; return true; }
            while (p < e) {
                JVal c; if (!val(c)) return false; v.a.push_back(std::move(c)); ws();
                if (p < e && *p == ',') { p++; continue; }
                if (p < e && *p == ']') { p++; return true; }
                return false;
            }
            return false;
        }
        if (*p == '"') { v.t = JVal::Str; return str(v.s); }
        if (!strncmp(p, "true", 4)) { v.t = JVal::Bool; v.b = true; p += 4; return true; }
        if (!strncmp(p, "false", 5)) { v.t = JVal::Bool; v.b = false; p += 5; return true; }
        if (!strncmp(p, "null", 4)) { v.t = JVal::Null; p += 4; return true; }
        char* end = nullptr; v.n = strtod(p, &end); if (end == p) return false; v.t = JVal::Num; p = end; return true;
    }
};
}
bool jsonParse(const std::string& text, JVal& out) {
    JP jp{ text.data(), text.data() + text.size() };
    if (text.size() >= 3 && (u8)text[0] == 0xEF) jp.p += 3;
    return jp.val(out);
}

void dbg(const wchar_t* f, ...) {
    va_list ap; va_start(ap, f);
    wchar_t buf[2048]; std::wstring ff = msvcrtFormat(f); _vsnwprintf(buf, 2047, ff.c_str(), ap); buf[2047] = 0;
    va_end(ap);
    OutputDebugStringW(buf); OutputDebugStringW(L"\n");
}
