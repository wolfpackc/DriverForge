// DriverForge — utilidades portables del núcleo (sin windows.h: se prueba también en Linux)
#pragma once
#include <string>
#include <vector>
#include <map>
#include <set>
#include <memory>
#include <functional>
#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <cstring>

namespace df {
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t i64; typedef int32_t i32; typedef int16_t i16; typedef int8_t i8;

inline std::wstring W(const char* s) { std::wstring r; while (*s) r += (wchar_t)(unsigned char)*s++; return r; }
inline std::string N(const std::wstring& s) { std::string r; for (wchar_t c : s) r += (c < 128 ? (char)c : '?'); return r; }
inline std::wstring lowerw(std::wstring s) { for (auto& c : s) c = (wchar_t)towlower(c); return s; }
inline std::wstring upperw(std::wstring s) { for (auto& c : s) c = (wchar_t)towupper(c); return s; }
inline bool ieqw(const std::wstring& a, const std::wstring& b) { if (a.size() != b.size()) return false; for (size_t i = 0; i < a.size(); i++) if (towlower(a[i]) != towlower(b[i])) return false; return true; }
inline bool startsw(const std::wstring& s, const std::wstring& p) { return s.size() >= p.size() && ieqw(s.substr(0, p.size()), p); }
inline std::wstring hexw(u64 v, int digits = 0, bool prefix = true) {
    static const wchar_t* d = L"0123456789ABCDEF"; std::wstring r;
    do { r.insert(r.begin(), d[v & 0xF]); v >>= 4; } while (v);
    while ((int)r.size() < digits) r.insert(r.begin(), L'0');
    return prefix ? L"0x" + r : r;
}
inline std::wstring addrw(u64 v) { std::wstring h = hexw(v, 16, false); return h.substr(0, 8) + L"`" + h.substr(8); }
inline std::wstring decw(i64 v) { return std::to_wstring(v); }
inline std::wstring udecw(u64 v) { return std::to_wstring(v); }
inline std::wstring joinw(const std::vector<std::wstring>& v, const std::wstring& sep) { std::wstring r; for (size_t i = 0; i < v.size(); i++) { if (i) r += sep; r += v[i]; } return r; }
inline std::vector<std::wstring> splitw(const std::wstring& s, wchar_t c) { std::vector<std::wstring> r; std::wstring cur; for (wchar_t x : s) { if (x == c) { r.push_back(cur); cur.clear(); } else cur += x; } r.push_back(cur); return r; }
inline std::wstring trimw(const std::wstring& s) { size_t a = 0, b = s.size(); while (a < b && iswspace(s[a])) a++; while (b > a && iswspace(s[b - 1])) b--; return s.substr(a, b - a); }
}
