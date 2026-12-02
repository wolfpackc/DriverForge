#include "cparse.h"
#include "kconst.h"
#include <deque>

namespace df {

// ======================================================================= tipos
TypeP TInt(int size, bool sign) { auto t = std::make_shared<Type>(); t->k = Type::Int; t->size = size; t->sign = sign; return t; }
TypeP TVoid() { auto t = std::make_shared<Type>(); t->k = Type::Void; t->size = 0; t->name = L"VOID"; return t; }
TypeP TPtr(TypeP b) { auto t = std::make_shared<Type>(); t->k = Type::Ptr; t->size = 8; t->sign = false; t->base = b; return t; }
TypeP TArray(TypeP b, int n) { auto t = std::make_shared<Type>(); t->k = Type::Array; t->base = b; t->count = n; t->size = TypeSize(b) * n; return t; }
TypeP TKObj(const std::wstring& s) { auto t = std::make_shared<Type>(); t->k = Type::KObj; t->name = s; t->size = KObjSize(s); return t; }
TypeP TWChar() { auto t = TInt(2, false); t->isWChar = true; t->name = L"WCHAR"; return t; }
TypeP TChar() { auto t = TInt(1, true); t->isChar = true; t->name = L"CHAR"; return t; }
int TypeSize(const TypeP& t) {
    if (!t) return 0;
    switch (t->k) {
    case Type::Void: return 1; case Type::Int: return t->size; case Type::Ptr: case Type::Func: return 8;
    case Type::Array: return TypeSize(t->base) * std::max(0, t->count);
    case Type::Struct: return t->sd ? t->sd->size : 0;
    case Type::KObj: return KObjSize(t->name);
    }
    return 0;
}
int TypeAlign(const TypeP& t) {
    if (!t) return 1;
    switch (t->k) {
    case Type::Int: return std::max(1, t->size); case Type::Ptr: case Type::Func: case Type::KObj: return 8;
    case Type::Array: return TypeAlign(t->base); case Type::Struct: return t->sd ? t->sd->align : 1;
    default: return 1;
    }
}
std::wstring Type::str() const {
    if (!name.empty() && k != Type::Ptr && k != Type::Array) return name;
    switch (k) {
    case Void: return L"void";
    case Int: return isWChar ? L"WCHAR" : isChar ? L"CHAR" : (sign ? L"INT" : L"UINT") + std::to_wstring(size * 8);
    case Ptr: return (base ? base->str() : L"void") + L"*";
    case Array: return (base ? base->str() : L"?") + L"[" + std::to_wstring(count) + L"]";
    case Struct: return L"struct " + (sd ? sd->name : L"?");
    case KObj: return name;
    case Func: return L"función";
    }
    return L"?";
}

namespace {
std::map<std::wstring, TypeP>& gTypes() { static std::map<std::wstring, TypeP> m; return m; }
#define g_types gTypes()
std::shared_ptr<StructDef> mkStruct(const std::wstring& name, std::vector<std::pair<std::wstring, TypeP>> f) {
    auto s = std::make_shared<StructDef>(); s->name = name; int off = 0, al = 1;
    for (auto& p : f) { int a = TypeAlign(p.second); off = (off + a - 1) / a * a; s->fields.push_back({ p.first, p.second, off }); off += TypeSize(p.second); al = std::max(al, a); }
    s->size = (off + al - 1) / al * al; s->align = al; s->complete = true; return s;
}
std::vector<std::shared_ptr<StructDef>>& gKeep() { static std::vector<std::shared_ptr<StructDef>> v; return v; }
#define g_keep gKeep()
void initTypes() {
    if (!g_types.empty()) return;
    auto add = [](std::initializer_list<const wchar_t*> names, TypeP t) { for (auto n : names) { auto c = std::make_shared<Type>(*t); c->name = n; g_types[n] = c; } };
    add({ L"VOID", L"void" }, TVoid());
    { auto c = TChar(); add({ L"CHAR", L"char", L"CCHAR" }, c); }
    add({ L"UCHAR", L"BYTE", L"BOOLEAN", L"byte", L"KIRQL", L"KPROCESSOR_MODE", L"UINT8", L"bool", L"_Bool" }, TInt(1, false));
    add({ L"INT8" }, TInt(1, true));
    add({ L"SHORT", L"short", L"CSHORT", L"INT16" }, TInt(2, true));
    { auto w = TWChar(); add({ L"WCHAR", L"wchar_t" }, w); }
    add({ L"USHORT", L"WORD", L"UINT16" }, TInt(2, false));
    add({ L"INT", L"int", L"LONG", L"long", L"BOOL", L"NTSTATUS", L"INT32", L"LONG32", L"HRESULT", L"POOL_TYPE", L"MM_PAGE_PRIORITY", L"LOCK_OPERATION", L"MEMORY_CACHING_TYPE",
          L"EVENT_TYPE", L"SECURITY_IMPERSONATION_LEVEL", L"TOKEN_TYPE", L"KWAIT_REASON", L"LOGICAL", L"CLONG" }, TInt(4, true));
    add({ L"UINT", L"ULONG", L"DWORD", L"unsigned", L"UINT32", L"ULONG32", L"DWORD32", L"ACCESS_MASK", L"DEVICE_TYPE", L"SECURITY_INFORMATION", L"LCID", L"COLORREF" }, TInt(4, false));
    add({ L"LONGLONG", L"LONG64", L"INT64", L"__int64", L"LONG_PTR", L"INT_PTR", L"SSIZE_T", L"LPARAM", L"intptr_t", L"ptrdiff_t" }, TInt(8, true));
    add({ L"ULONGLONG", L"ULONG64", L"DWORD64", L"UINT64", L"ULONG_PTR", L"SIZE_T", L"size_t", L"UINT_PTR", L"DWORD_PTR", L"KAFFINITY", L"KSPIN_LOCK", L"POOL_FLAGS", L"WPARAM", L"uintptr_t", L"EX_PUSH_LOCK" }, TInt(8, false));
    add({ L"HANDLE", L"PVOID", L"LPVOID", L"LPCVOID", L"PVOID64", L"HMODULE", L"HINSTANCE", L"PSECURITY_DESCRIPTOR", L"PSID", L"PACL", L"HWND", L"PKEVENT", L"PKSPIN_LOCK_QUEUE" }, TPtr(TVoid()));
    add({ L"PCHAR", L"PSTR", L"LPSTR", L"PCSTR", L"LPCSTR", L"PSZ", L"PCSZ", L"PCCH" }, TPtr(TChar()));
    add({ L"PWCHAR", L"PWSTR", L"LPWSTR", L"PCWSTR", L"LPCWSTR", L"PWCH", L"PCWCH", L"PZZWSTR", L"PCZZWSTR" }, TPtr(TWChar()));
    add({ L"PULONG", L"PDWORD", L"LPDWORD", L"PUINT32", L"PACCESS_MASK" }, TPtr(TInt(4, false)));
    add({ L"PLONG", L"PNTSTATUS", L"PINT", L"LPLONG", L"PBOOL", L"LPBOOL" }, TPtr(TInt(4, true)));
    add({ L"PUCHAR", L"PBYTE", L"LPBYTE", L"PBOOLEAN", L"PKIRQL" }, TPtr(TInt(1, false)));
    add({ L"PUSHORT", L"PWORD" }, TPtr(TInt(2, false)));
    add({ L"PULONG64", L"PULONGLONG", L"PULONG_PTR", L"PSIZE_T", L"PDWORD64", L"PKSPIN_LOCK", L"PDWORD_PTR" }, TPtr(TInt(8, false)));
    add({ L"PLONGLONG", L"PLONG64" }, TPtr(TInt(8, true)));
    add({ L"PHANDLE", L"LPHANDLE", L"PVOID*" }, TPtr(TPtr(TVoid())));
    // estructuras de valor
    auto st = [](const std::wstring& n, std::vector<std::pair<std::wstring, TypeP>> f, std::initializer_list<const wchar_t*> ptrNames) {
        auto s = mkStruct(n, f); g_keep.push_back(s);
        auto t = std::make_shared<Type>(); t->k = Type::Struct; t->sd = s.get(); t->name = n; g_types[n] = t;
        for (auto p : ptrNames) { auto pt = TPtr(t); pt->name = p; g_types[p] = pt; }
    };
    {
        auto s = std::make_shared<StructDef>(); s->name = L"LARGE_INTEGER"; s->size = 8; s->align = 8; s->complete = true;
        s->fields = { { L"QuadPart", TInt(8, true), 0 }, { L"LowPart", TInt(4, false), 0 }, { L"HighPart", TInt(4, true), 4 }, { L"u", TInt(8, true), 0 } };
        g_keep.push_back(s); auto t = std::make_shared<Type>(); t->k = Type::Struct; t->sd = s.get(); t->name = L"LARGE_INTEGER"; g_types[L"LARGE_INTEGER"] = t;
        auto ut = std::make_shared<Type>(*t); ut->name = L"ULARGE_INTEGER"; g_types[L"ULARGE_INTEGER"] = ut;
        auto pt = TPtr(t); pt->name = L"PLARGE_INTEGER"; g_types[L"PLARGE_INTEGER"] = pt;
    }
    st(L"LUID", { { L"LowPart", TInt(4, false) }, { L"HighPart", TInt(4, true) } }, { L"PLUID" });
    st(L"GUID", { { L"Data1", TInt(4, false) }, { L"Data2", TInt(2, false) }, { L"Data3", TInt(2, false) }, { L"Data4", TArray(TInt(1, false), 8) } }, { L"LPGUID", L"LPCGUID", L"PGUID", L"PCGUID" });
    st(L"OVERLAPPED", { { L"Internal", TInt(8, false) }, { L"InternalHigh", TInt(8, false) }, { L"Offset", TInt(4, false) }, { L"OffsetHigh", TInt(4, false) }, { L"hEvent", TPtr(TVoid()) } }, { L"LPOVERLAPPED" });
    st(L"SECURITY_ATTRIBUTES", { { L"nLength", TInt(4, false) }, { L"lpSecurityDescriptor", TPtr(TVoid()) }, { L"bInheritHandle", TInt(4, true) } }, { L"LPSECURITY_ATTRIBUTES", L"PSECURITY_ATTRIBUTES" });
    // objetos del kernel (esquemas simulados)
    for (auto n : KObjNames()) {
        g_types[n] = TKObj(n);
        auto pt = TPtr(TKObj(n)); pt->name = L"P" + std::wstring(n); g_types[L"P" + std::wstring(n)] = pt;
    }
    { auto pt = TPtr(TKObj(L"UNICODE_STRING")); pt->name = L"PCUNICODE_STRING"; g_types[L"PCUNICODE_STRING"] = pt; }
    for (auto n : { L"EPROCESS", L"KPROCESS" }) { auto pt = TPtr(TKObj(L"EPROCESS")); pt->name = std::wstring(L"P") + n; g_types[pt->name] = pt; }
    for (auto n : { L"ETHREAD", L"KTHREAD" }) { auto pt = TPtr(TKObj(L"ETHREAD")); pt->name = std::wstring(L"P") + n; g_types[pt->name] = pt; }
    // tipos de función (prototipos tipo DRIVER_UNLOAD DriverUnload;)
    for (auto n : { L"DRIVER_INITIALIZE", L"DRIVER_UNLOAD", L"DRIVER_DISPATCH", L"DRIVER_ADD_DEVICE", L"DRIVER_STARTIO", L"KDEFERRED_ROUTINE", L"IO_COMPLETION_ROUTINE",
                    L"DRIVER_CANCEL", L"KSTART_ROUTINE", L"PCREATE_PROCESS_NOTIFY_ROUTINE", L"WORKER_THREAD_ROUTINE" }) {
        auto t = std::make_shared<Type>(); t->k = Type::Func; t->name = n; g_types[n] = t;
        auto pt = TPtr(t); pt->name = std::wstring(L"P") + n; g_types[pt->name] = pt;
    }
}
}
TypeP BuiltinType(const std::wstring& n) { initTypes(); auto it = g_types.find(n); return it == g_types.end() ? nullptr : it->second; }
bool IsKnownTypeName(const std::wstring& n) { return BuiltinType(n) != nullptr; }

// ======================================================================= léxico
namespace {
bool isIdStart(wchar_t c) { return iswalpha(c) || c == L'_' || c == L'$'; }
bool isId(wchar_t c) { return iswalnum(c) || c == L'_' || c == L'$'; }

std::vector<Token> Lex(const std::wstring& src, std::vector<Diag>& diags) {
    std::vector<Token> out;
    size_t i = 0, n = src.size(); int line = 1, col = 1; bool bol = true;
    auto adv = [&](size_t k = 1) { for (size_t j = 0; j < k && i < n; j++, i++) { if (src[i] == L'\n') { line++; col = 1; } else col++; } };
    auto warn = [&](int sev, const std::wstring& m, const std::wstring& fix = L"") { diags.push_back({ line, col, sev, m, fix }); };
    while (i < n) {
        wchar_t c = src[i];
        if (c == L'\\' && i + 1 < n && (src[i + 1] == L'\n' || (src[i + 1] == L'\r' && i + 2 < n && src[i + 2] == L'\n'))) { adv(src[i + 1] == L'\r' ? 3 : 2); continue; }
        if (c == L'\n') { bol = true; adv(); continue; }
        if (iswspace(c)) { adv(); continue; }
        if (c == L'/' && i + 1 < n && src[i + 1] == L'/') { while (i < n && src[i] != L'\n') adv(); continue; }
        if (c == L'/' && i + 1 < n && src[i + 1] == L'*') { adv(2); while (i < n && !(src[i] == L'*' && i + 1 < n && src[i + 1] == L'/')) adv(); adv(2); continue; }
        Token t; t.line = line; t.col = col; t.bol = bol; bol = false;
        bool wide = false;
        if ((c == L'L' || c == L'u') && i + 1 < n && (src[i + 1] == L'"' || src[i + 1] == L'\'')) { wide = true; adv(); c = src[i]; }
        if (c == L'"' || c == L'\'') {
            wchar_t q = c; adv(); std::wstring s;
            while (i < n && src[i] != q && src[i] != L'\n') {
                if (src[i] == L'\\' && i + 1 < n) {
                    wchar_t e = src[i + 1]; adv(2);
                    switch (e) {
                    case L'n': s += L'\n'; break; case L't': s += L'\t'; break; case L'r': s += L'\r'; break; case L'0': s += L'\0'; break;
                    case L'\\': s += L'\\'; break; case L'"': s += L'"'; break; case L'\'': s += L'\''; break; case L'a': s += L'\a'; break;
                    case L'b': s += L'\b'; break; case L'f': s += L'\f'; break; case L'v': s += L'\v'; break; case L'?': s += L'?'; break;
                    case L'x': { u32 v = 0; int k = 0; while (i < n && iswxdigit(src[i]) && k < 8) { v = v * 16 + (iswdigit(src[i]) ? src[i] - L'0' : (towlower(src[i]) - L'a' + 10)); adv(); k++; } s += (wchar_t)v; break; }
                    default:
                        if (e >= L'1' && e <= L'7') { u32 v = e - L'0'; int k = 1; while (i < n && src[i] >= L'0' && src[i] <= L'7' && k < 3) { v = v * 8 + (src[i] - L'0'); adv(); k++; } s += (wchar_t)v; }
                        else {
                            s += e;
                            warn(1, std::wstring(L"Secuencia de escape desconocida '\\") + e + L"': C la convierte en '" + e + L"' y la barra desaparece.",
                                 L"Dentro de una cadena C la barra invertida se escribe doble: \"\\\\\\\\.\\\\" + std::wstring(1, e) + L"…\"");
                        }
                    }
                } else { s += src[i]; adv(); }
            }
            if (i >= n || src[i] != q) warn(2, q == L'"' ? L"Cadena sin cerrar" : L"Carácter sin cerrar");
            else adv();
            if (q == L'"') { t.k = Tk::Str; t.s = s; t.wide = wide; }
            else { t.k = Tk::Chr; t.s = s; t.wide = wide; u64 v = 0; for (wchar_t x : s) v = (v << (wide ? 16 : 8)) | (u64)(x & (wide ? 0xFFFF : 0xFF)); t.num = v; }
            out.push_back(t); continue;
        }
        if (isIdStart(c)) { std::wstring s; while (i < n && isId(src[i])) { s += src[i]; adv(); } t.k = Tk::Ident; t.s = s; out.push_back(t); continue; }
        if (iswdigit(c) || (c == L'.' && i + 1 < n && iswdigit(src[i + 1]))) {
            std::wstring s; u64 v = 0;
            if (c == L'0' && i + 1 < n && (src[i + 1] == L'x' || src[i + 1] == L'X')) {
                adv(2); s = L"0x";
                while (i < n && (iswxdigit(src[i]) || src[i] == L'\'')) { if (src[i] != L'\'') { v = v * 16 + (iswdigit(src[i]) ? src[i] - L'0' : (towlower(src[i]) - L'a' + 10)); s += src[i]; } adv(); }
            } else {
                bool isFloat = false; bool oct = c == L'0';
                while (i < n && (iswdigit(src[i]) || src[i] == L'.' || src[i] == L'\'')) { if (src[i] == L'.') isFloat = true; if (src[i] != L'\'') s += src[i]; adv(); }
                if (isFloat) { warn(1, L"Números en coma flotante no se simulan (y no deben usarse en el kernel sin KeSaveExtendedProcessorState); se truncan."); v = (u64)std::wcstod(s.c_str(), nullptr); }
                else if (oct && s.size() > 1) { for (wchar_t d : s) v = v * 8 + (d - L'0'); }
                else for (wchar_t d : s) v = v * 10 + (d - L'0');
            }
            while (i < n && (src[i] == L'u' || src[i] == L'U' || src[i] == L'l' || src[i] == L'L' || src[i] == L'f' || src[i] == L'F' || src[i] == L'i')) {
                if (src[i] == L'u' || src[i] == L'U') t.isUnsigned = true;
                if (src[i] == L'i' && i + 2 < n && src[i + 1] == L'6' && src[i + 2] == L'4') { t.isLong64 = true; adv(3); continue; }
                if ((src[i] == L'l' || src[i] == L'L') && i + 1 < n && (src[i + 1] == L'l' || src[i + 1] == L'L')) { t.isLong64 = true; adv(2); continue; }
                adv();
            }
            if (v > 0xFFFFFFFFull) t.isLong64 = true;
            t.k = Tk::Num; t.num = v; t.s = s; out.push_back(t); continue;
        }
        static const wchar_t* ops[] = { L">>=", L"<<=", L"...", L"->", L"++", L"--", L"<<", L">>", L"<=", L">=", L"==", L"!=", L"&&", L"||", L"+=", L"-=", L"*=", L"/=", L"%=", L"&=", L"|=", L"^=", L"##" };
        bool done = false;
        for (auto op : ops) { size_t L = wcslen(op); if (src.compare(i, L, op) == 0) { t.k = Tk::Punct; t.s = op; adv(L); out.push_back(t); done = true; break; } }
        if (done) continue;
        if (wcschr(L"+-*/%&|^~!=<>?:;,.()[]{}#", c)) { t.k = Tk::Punct; t.s = std::wstring(1, c); adv(); out.push_back(t); continue; }
        warn(2, std::wstring(L"Carácter inesperado '") + c + L"'"); adv();
    }
    Token e; e.k = Tk::End; e.line = line; e.bol = true; out.push_back(e);
    return out;
}

// ======================================================================= preprocesador
struct PP {
    Unit& u; std::vector<Token> in; size_t i = 0; std::deque<Token> pend; std::vector<Token> out;
    struct Cond { bool active, taken, parentActive; };
    std::vector<Cond> conds;
    bool kernel;
    PP(Unit& uu, std::vector<Token> t, bool k) : u(uu), in(std::move(t)), kernel(k) {}
    bool active() const { return conds.empty() || conds.back().active; }
    void diag(const Token& t, int sev, const std::wstring& m, const std::wstring& fix = L"") { u.diags.push_back({ t.line, t.col, sev, m, fix }); }

    std::vector<Token> lineTokens() { // tokens hasta el siguiente comienzo de línea
        std::vector<Token> r;
        while (i < in.size() && !in[i].bol && in[i].k != Tk::End) r.push_back(in[i++]);
        return r;
    }
    void run() {
        while (i < in.size() && in[i].k != Tk::End) {
            Token t = in[i];
            if (t.bol && t.k == Tk::Punct && t.s == L"#") { i++; directive(t); continue; }
            i++;
            if (!active()) continue;
            pend.push_back(t);
            drain();
        }
        drain();
        if (!conds.empty()) diag(in.back(), 2, L"Falta #endif");
        Token e; e.k = Tk::End; e.line = in.empty() ? 0 : in.back().line; out.push_back(e);
    }
    // obtiene el siguiente token disponible (pendientes, luego entrada sin cruzar directivas)
    bool peekNext(Token& t) {
        if (!pend.empty()) { t = pend.front(); return true; }
        if (i < in.size() && in[i].k != Tk::End && !(in[i].bol && in[i].k == Tk::Punct && in[i].s == L"#")) { t = in[i]; return true; }
        return false;
    }
    Token takeNext() { if (!pend.empty()) { Token t = pend.front(); pend.pop_front(); return t; } return in[i++]; }
    void drain() {
        while (!pend.empty()) {
            Token t = pend.front(); pend.pop_front();
            if (t.k == Tk::Ident) {
                if (t.s == L"__LINE__") { t.k = Tk::Num; t.num = t.line; out.push_back(t); continue; }
                if (t.s == L"__FILE__") { t.k = Tk::Str; t.s = L"driver.c"; out.push_back(t); continue; }
                if ((t.s == L"TEXT" || t.s == L"_T" || t.s == L"__TEXT" || t.s == L"_TEXT") && !u.macros.count(t.s)) {
                    Token nx; if (peekNext(nx) && nx.s == L"(") {
                        auto args = collectArgs(t); if (args.size() == 1) { for (auto& a : args[0]) { if (a.k == Tk::Str || a.k == Tk::Chr) a.wide = true; } for (auto it = args[0].rbegin(); it != args[0].rend(); ++it) pend.push_front(*it); }
                        continue;
                    }
                }
                auto m = u.macros.find(t.s);
                if (m != u.macros.end() && !t.hide.count(t.s)) {
                    const Macro& mac = m->second;
                    if (!mac.fn) {
                        std::vector<Token> body = mac.body;
                        for (auto& b : body) { b.line = t.line; b.col = t.col; b.bol = false; b.hide = t.hide; b.hide.insert(t.s); }
                        for (auto it = body.rbegin(); it != body.rend(); ++it) pend.push_front(*it);
                        continue;
                    }
                    Token nx;
                    if (peekNext(nx) && nx.k == Tk::Punct && nx.s == L"(") {
                        auto args = collectArgs(t);
                        auto res = substitute(mac, args, t);
                        for (auto it = res.rbegin(); it != res.rend(); ++it) pend.push_front(*it);
                        continue;
                    }
                }
            }
            if (t.k == Tk::Str && !out.empty() && out.back().k == Tk::Str) { out.back().s += t.s; out.back().wide = out.back().wide || t.wide; continue; }
            out.push_back(t);
        }
    }
    std::vector<std::vector<Token>> collectArgs(const Token& at) {
        std::vector<std::vector<Token>> args; takeNext(); // '('
        int depth = 0; std::vector<Token> cur; bool any = false;
        for (;;) {
            Token x; if (!peekNext(x)) { diag(at, 2, L"Llamada a macro sin cerrar: " + at.s); break; }
            takeNext();
            if (x.k == Tk::Punct && (x.s == L"(" || x.s == L"[" || x.s == L"{")) depth++;
            if (x.k == Tk::Punct && (x.s == L")" || x.s == L"]" || x.s == L"}")) { if (depth == 0) { if (any || !cur.empty()) args.push_back(cur); break; } depth--; }
            if (x.k == Tk::Punct && x.s == L"," && depth == 0) { args.push_back(cur); cur.clear(); any = true; continue; }
            cur.push_back(x);
        }
        return args;
    }
    std::vector<Token> expandList(std::vector<Token> toks) {
        PP sub(u, {}, kernel); sub.conds.clear();
        for (auto& t : toks) sub.pend.push_back(t);
        sub.drain();
        return sub.out;
    }
    std::vector<Token> substitute(const Macro& m, std::vector<std::vector<Token>>& args, const Token& at) {
        if (!m.variadic && args.size() != m.params.size() && !(m.params.empty() && args.size() <= 1))
            diag(at, 2, L"La macro " + m.name + L" espera " + std::to_wstring(m.params.size()) + L" argumento(s) y recibe " + std::to_wstring(args.size()));
        auto argIndex = [&](const std::wstring& n) -> int { for (size_t k = 0; k < m.params.size(); k++) if (m.params[k] == n) return (int)k; if (m.variadic && n == L"__VA_ARGS__") return (int)m.params.size(); return -1; };
        auto argToks = [&](int k) -> std::vector<Token> {
            if (m.variadic && k == (int)m.params.size()) { std::vector<Token> r; for (size_t j = m.params.size(); j < args.size(); j++) { if (j > m.params.size()) { Token c; c.k = Tk::Punct; c.s = L","; r.push_back(c); } r.insert(r.end(), args[j].begin(), args[j].end()); } return r; }
            return k < (int)args.size() ? args[k] : std::vector<Token>();
        };
        std::vector<Token> r;
        for (size_t k = 0; k < m.body.size(); k++) {
            const Token& b = m.body[k];
            if (b.k == Tk::Punct && b.s == L"#" && k + 1 < m.body.size() && argIndex(m.body[k + 1].s) >= 0) {
                std::wstring s; for (auto& a : argToks(argIndex(m.body[k + 1].s))) { if (!s.empty()) s += L" "; s += a.k == Tk::Str ? L"\"" + a.s + L"\"" : a.s.empty() ? std::to_wstring(a.num) : a.s; }
                Token st; st.k = Tk::Str; st.s = s; r.push_back(st); k++; continue;
            }
            if (b.k == Tk::Punct && b.s == L"##" && !r.empty() && k + 1 < m.body.size()) {
                const Token& nb = m.body[k + 1]; int ai = argIndex(nb.s);
                std::wstring rhs = ai >= 0 ? (argToks(ai).empty() ? L"" : argToks(ai)[0].s) : nb.s;
                if (r.back().k == Tk::Ident) r.back().s += rhs;
                k++; continue;
            }
            int ai = b.k == Tk::Ident ? argIndex(b.s) : -1;
            bool nextIsPaste = k + 1 < m.body.size() && m.body[k + 1].s == L"##";
            if (ai >= 0) { auto at2 = nextIsPaste ? argToks(ai) : expandList(argToks(ai)); r.insert(r.end(), at2.begin(), at2.end()); }
            else r.push_back(b);
        }
        for (auto& x : r) { x.line = at.line; x.col = at.col; x.bol = false; x.hide.insert(at.hide.begin(), at.hide.end()); x.hide.insert(m.name); }
        return r;
    }
    i64 evalCond(std::vector<Token> toks) {
        std::vector<Token> t2;
        for (size_t k = 0; k < toks.size(); k++) {
            if (toks[k].k == Tk::Ident && toks[k].s == L"defined") {
                std::wstring name; bool par = k + 1 < toks.size() && toks[k + 1].s == L"(";
                if (par && k + 2 < toks.size()) { name = toks[k + 2].s; k += 3; } else if (k + 1 < toks.size()) { name = toks[k + 1].s; k += 1; }
                Token n; n.k = Tk::Num; n.num = (u.macros.count(name) || PredefinedMacro(name, kernel)) ? 1 : 0; t2.push_back(n); continue;
            }
            t2.push_back(toks[k]);
        }
        auto ex = expandList(t2);
        size_t p = 0;
        std::function<i64(int)> expr;
        std::function<i64()> unary = [&]() -> i64 {
            if (p >= ex.size()) return 0;
            Token& t = ex[p];
            if (t.s == L"!") { p++; return !unary(); }
            if (t.s == L"-") { p++; return -unary(); }
            if (t.s == L"~") { p++; return ~unary(); }
            if (t.s == L"(") { p++; i64 v = expr(0); if (p < ex.size() && ex[p].s == L")") p++; return v; }
            p++;
            if (t.k == Tk::Num || t.k == Tk::Chr) return (i64)t.num;
            i64 v; if (t.k == Tk::Ident && BuiltinConstant(t.s, v)) return v;
            return 0;
        };
        auto prec = [](const std::wstring& o) -> int {
            if (o == L"||") return 1; if (o == L"&&") return 2; if (o == L"|") return 3; if (o == L"^") return 4; if (o == L"&") return 5;
            if (o == L"==" || o == L"!=") return 6; if (o == L"<" || o == L">" || o == L"<=" || o == L">=") return 7; if (o == L"<<" || o == L">>") return 8;
            if (o == L"+" || o == L"-") return 9; if (o == L"*" || o == L"/" || o == L"%") return 10; return -1;
        };
        expr = [&](int minp) -> i64 {
            i64 l = unary();
            for (;;) {
                if (p >= ex.size()) break;
                if (ex[p].s == L"?" && minp == 0) { p++; i64 a = expr(0); if (p < ex.size() && ex[p].s == L":") p++; i64 b = expr(0); l = l ? a : b; continue; }
                int pr = prec(ex[p].s); if (pr < 0 || pr <= minp - 1 || pr < minp) break;
                std::wstring o = ex[p++].s; i64 r = expr(pr + 1);
                if (o == L"||") l = l || r; else if (o == L"&&") l = l && r; else if (o == L"|") l |= r; else if (o == L"^") l ^= r; else if (o == L"&") l &= r;
                else if (o == L"==") l = l == r; else if (o == L"!=") l = l != r; else if (o == L"<") l = l < r; else if (o == L">") l = l > r; else if (o == L"<=") l = l <= r; else if (o == L">=") l = l >= r;
                else if (o == L"<<") l <<= r; else if (o == L">>") l >>= r; else if (o == L"+") l += r; else if (o == L"-") l -= r; else if (o == L"*") l *= r;
                else if (o == L"/") l = r ? l / r : 0; else if (o == L"%") l = r ? l % r : 0;
            }
            return l;
        };
        return expr(0);
    }
    void directive(const Token& hash) {
        auto toks = lineTokens();
        if (toks.empty()) return;
        std::wstring d = toks[0].s;
        std::vector<Token> rest(toks.begin() + 1, toks.end());
        if (d == L"ifdef" || d == L"ifndef") {
            bool def = !rest.empty() && (u.macros.count(rest[0].s) || PredefinedMacro(rest[0].s, kernel));
            bool cond = d == L"ifdef" ? def : !def; bool pa = active();
            conds.push_back({ pa && cond, cond, pa }); return;
        }
        if (d == L"if") { bool pa = active(); bool cond = pa ? evalCond(rest) != 0 : false; conds.push_back({ pa && cond, cond, pa }); return; }
        if (d == L"elif") { if (conds.empty()) { diag(hash, 2, L"#elif sin #if"); return; } auto& c = conds.back(); bool cond = !c.taken && c.parentActive && evalCond(rest) != 0; c.active = cond; c.taken = c.taken || cond; return; }
        if (d == L"else") { if (conds.empty()) { diag(hash, 2, L"#else sin #if"); return; } auto& c = conds.back(); c.active = c.parentActive && !c.taken; c.taken = true; return; }
        if (d == L"endif") { if (conds.empty()) diag(hash, 2, L"#endif sin #if"); else conds.pop_back(); return; }
        if (!active()) return;
        if (d == L"define") {
            if (rest.empty() || rest[0].k != Tk::Ident) { diag(hash, 2, L"#define sin nombre"); return; }
            Macro m; m.name = rest[0].s; m.line = hash.line; size_t k = 1;
            if (k < rest.size() && rest[k].s == L"(" && rest[k].col == rest[0].col + (int)rest[0].s.size()) {
                m.fn = true; k++;
                while (k < rest.size() && rest[k].s != L")") {
                    if (rest[k].s == L"...") m.variadic = true; else if (rest[k].k == Tk::Ident) m.params.push_back(rest[k].s);
                    k++;
                }
                k++;
            }
            m.body.assign(rest.begin() + std::min(k, rest.size()), rest.end());
            if (u.macros.count(m.name)) diag(hash, 1, L"Redefinición de la macro " + m.name);
            u.macros[m.name] = m; return;
        }
        if (d == L"undef") { if (!rest.empty()) u.macros.erase(rest[0].s); return; }
        if (d == L"include") {
            std::wstring h; for (auto& t : rest) h += t.k == Tk::Str ? t.s : t.s;
            if (!h.empty() && h.front() == L'<') h = h.substr(1);
            if (!h.empty() && h.back() == L'>') h.pop_back();
            u.includes.push_back(h);
            static const wchar_t* known[] = { L"ntddk.h", L"wdm.h", L"ntifs.h", L"ntstrsafe.h", L"wdmsec.h", L"windows.h", L"stdio.h", L"winioctl.h", L"stdlib.h", L"string.h", L"ntdef.h", L"wchar.h", L"stdint.h", L"tchar.h", L"strsafe.h", L"intrin.h", L"ntintsafe.h", L"winternl.h" };
            std::wstring base = h; size_t sl = base.find_last_of(L"/\\"); if (sl != std::wstring::npos) base = base.substr(sl + 1);
            bool ok = false; for (auto k2 : known) if (ieqw(base, k2)) ok = true;
            if (!ok && h.find(L".h") != std::wstring::npos) diag(hash, 0, L"#include \"" + h + L"\": en la simulación los documentos del escenario comparten definiciones (cabecera común); en la compilación real se busca junto al .c.");
            if (kernel && (ieqw(base, L"windows.h"))) diag(hash, 2, L"windows.h es de modo usuario: un driver debe incluir <ntddk.h> o <wdm.h>.", L"#include <ntddk.h>");
            if (!kernel && (ieqw(base, L"ntddk.h") || ieqw(base, L"wdm.h"))) diag(hash, 2, L"ntddk.h/wdm.h son de modo kernel: un programa de usuario incluye <windows.h> y <winioctl.h>.", L"#include <windows.h>");
            return;
        }
        if (d == L"pragma" || d == L"line") return;
        if (d == L"error") { std::wstring m; for (auto& t : rest) m += t.s + L" "; diag(hash, 2, L"#error " + m); return; }
        if (d == L"warning") { std::wstring m; for (auto& t : rest) m += t.s + L" "; diag(hash, 1, L"#warning " + m); return; }
        diag(hash, 1, L"Directiva no reconocida: #" + d);
    }
};

// ======================================================================= parser
struct Parser {
    Unit& u; std::vector<Token> t; size_t p = 0; bool kernel;
    int anonCount = 0;
    Parser(Unit& uu, std::vector<Token> tt, bool k) : u(uu), t(std::move(tt)), kernel(k) {}
    const Token& cur() const { return t[std::min(p, t.size() - 1)]; }
    const Token& at(size_t k) const { return t[std::min(p + k, t.size() - 1)]; }
    bool is(const wchar_t* s) const { return (cur().k == Tk::Punct || cur().k == Tk::Ident) && cur().s == s; }
    bool atEnd() const { return cur().k == Tk::End; }
    bool accept(const wchar_t* s) { if (is(s)) { p++; return true; } return false; }
    struct ParseError {};
    void err(const std::wstring& m, const std::wstring& fix = L"") { u.diags.push_back({ cur().line, cur().col, 2, m, fix }); throw ParseError(); }
    void warn(const std::wstring& m, int sev = 1, const std::wstring& fix = L"") { u.diags.push_back({ cur().line, cur().col, sev, m, fix }); }
    void expect(const wchar_t* s, const std::wstring& ctx = L"") {
        if (!accept(s)) {
            std::wstring fix; if (std::wstring(s) == L";") fix = L"Añade ';' al final de la sentencia anterior.";
            err(L"Se esperaba '" + std::wstring(s) + L"'" + (ctx.empty() ? L"" : L" " + ctx) + L" y se encontró '" + (cur().k == Tk::End ? L"fin del archivo" : cur().s.empty() ? std::to_wstring(cur().num) : cur().s) + L"'", fix);
        }
    }
    void skipBalanced() { int d = 0; do { if (is(L"(")) d++; else if (is(L")")) d--; p++; } while (d > 0 && !atEnd()); }
    static bool isAnnotation(const std::wstring& s) {
        if (s.size() >= 3 && s[0] == L'_' && iswupper(s[1]) && s.back() == L'_') return true;
        if (s.rfind(L"__drv_", 0) == 0 || s.rfind(L"_IRQL_", 0) == 0) return true;
        static const std::set<std::wstring> sk = { L"IN", L"OUT", L"OPTIONAL", L"NTAPI", L"WINAPI", L"__stdcall", L"__cdecl", L"__fastcall", L"CALLBACK", L"APIENTRY", L"NTKERNELAPI",
            L"NTSYSAPI", L"NTSYSCALLAPI", L"DECLSPEC_NOINLINE", L"__declspec", L"FORCEINLINE", L"__forceinline", L"__inline", L"inline", L"_inline", L"register", L"volatile", L"__restrict", L"restrict",
            L"__unaligned", L"UNALIGNED", L"POINTER_64", L"__ptr64", L"EXTERN_C", L"DECLSPEC_IMPORT", L"_Use_decl_annotations_", L"PAGED_CODE_SEG", L"INIT_CODE_SEG", L"CONST" };
        return sk.count(s) > 0;
    }
    void skipAnn() {
        while (cur().k == Tk::Ident && isAnnotation(cur().s)) { p++; if (is(L"(")) skipBalanced(); }
    }
    bool isTypeName(const std::wstring& s) const {
        if (u.typedefs.count(s) || IsKnownTypeName(s)) return true;
        static const std::set<std::wstring> kw = { L"struct", L"union", L"enum", L"const", L"unsigned", L"signed", L"static", L"extern", L"typedef", L"long", L"short" };
        return kw.count(s) > 0;
    }
    bool typeStart() {
        size_t save = p; skipAnn(); bool r = cur().k == Tk::Ident && isTypeName(cur().s);
        // "Nombre Nombre" con un nombre de tipo desconocido seguido de identificador → probable tipo mal escrito
        p = save; return r;
    }
    TypeP lookup(const std::wstring& n) { auto it = u.typedefs.find(n); if (it != u.typedefs.end()) return it->second; return BuiltinType(n); }

    // ---- especificadores de tipo
    TypeP parseSpecifiers(bool* isStatic = nullptr, bool* isTypedef = nullptr) {
        TypeP base; bool uns = false, sig = false; int longs = 0; bool sh = false, cnst = false;
        for (;;) {
            skipAnn();
            if (cur().k != Tk::Ident) break;
            const std::wstring s = cur().s;
            if (s == L"const") { cnst = true; p++; continue; }
            if (s == L"static") { if (isStatic) *isStatic = true; p++; continue; }
            if (s == L"extern") { p++; if (cur().k == Tk::Str) { p++; if (accept(L"{")) {} } continue; }
            if (s == L"typedef") { if (isTypedef) *isTypedef = true; p++; continue; }
            if (s == L"unsigned") { uns = true; p++; continue; }
            if (s == L"signed") { sig = true; p++; continue; }
            if (s == L"long") { longs++; p++; continue; }
            if (s == L"short") { sh = true; p++; continue; }
            if (s == L"struct" || s == L"union") { if (base) break; base = parseStruct(s == L"union"); continue; }
            if (s == L"enum") { if (base) break; base = parseEnum(); continue; }
            if (!base && (s == L"int" || s == L"char")) { base = s == L"char" ? TChar() : TInt(4, true); p++; continue; }
            if (!base && !uns && !sig && !longs && !sh) { TypeP lt = lookup(s); if (lt) { base = lt; p++; continue; } }
            break;
        }
        if (!base) {
            if (uns || sig || longs || sh) base = TInt(4, true);
            else return nullptr;
        }
        if (base->k == Type::Int && (uns || sig || longs || sh)) {
            int size = base->size; if (sh) size = 2; if (longs >= 2) size = 8; else if (longs == 1 && size < 4) size = 4;
            auto nb = std::make_shared<Type>(*base); nb->size = size; nb->sign = !uns; nb->name.clear(); nb->isChar = base->isChar && size == 1; base = nb;
        }
        if (cnst) { auto nb = std::make_shared<Type>(*base); nb->isConst = true; base = nb; }
        return base;
    }
    TypeP parseStruct(bool isUnion) {
        p++; skipAnn();
        std::wstring tag; if (cur().k == Tk::Ident && !is(L"{")) { tag = cur().s; p++; }
        std::shared_ptr<StructDef> sd;
        if (!tag.empty() && u.structs.count(tag)) sd = u.structs[tag];
        else { sd = std::make_shared<StructDef>(); sd->name = tag.empty() ? L"<anónima " + std::to_wstring(++anonCount) + L">" : tag; if (!tag.empty()) u.structs[tag] = sd; else u.structs[sd->name] = sd; }
        if (accept(L"{")) {
            int off = 0, al = 1, maxSize = 0;
            while (!is(L"}") && !atEnd()) {
                TypeP bt = parseSpecifiers();
                if (!bt) err(L"Tipo desconocido en el campo de la estructura: '" + cur().s + L"'", L"Define el tipo con typedef antes de usarlo o usa un tipo de Windows (ULONG, WCHAR…).");
                do {
                    std::wstring name; TypeP ft = parseDeclarator(bt, name);
                    if (accept(L":")) { parseConstExpr(); warn(L"Los campos de bits se simulan como el tipo completo."); }
                    int a = TypeAlign(ft); int sz = TypeSize(ft);
                    if (isUnion) { sd->fields.push_back({ name, ft, 0 }); maxSize = std::max(maxSize, sz); }
                    else { off = (off + a - 1) / a * a; sd->fields.push_back({ name, ft, off }); off += sz; }
                    al = std::max(al, a);
                } while (accept(L","));
                expect(L";", L"tras el campo");
            }
            expect(L"}");
            int total = isUnion ? maxSize : off;
            sd->size = (total + al - 1) / al * al; sd->align = al; sd->complete = true;
        }
        auto ty = std::make_shared<Type>(); ty->k = Type::Struct; ty->sd = sd.get(); ty->name = tag.empty() ? L"" : tag; return ty;
    }
    TypeP parseEnum() {
        p++; if (cur().k == Tk::Ident && !is(L"{")) p++;
        if (accept(L"{")) {
            i64 v = 0;
            while (!is(L"}") && !atEnd()) {
                if (cur().k != Tk::Ident) err(L"Se esperaba un nombre en el enum");
                std::wstring n = cur().s; p++;
                if (accept(L"=")) v = parseConstExpr();
                u.enums[n] = v++;
                if (!accept(L",")) break;
            }
            expect(L"}");
        }
        return TInt(4, true);
    }
    // declarador: punteros, nombre, sufijos; devuelve el tipo final
    TypeP parseDeclarator(TypeP base, std::wstring& name, std::vector<std::pair<std::wstring, TypeP>>* params = nullptr, bool* isFunc = nullptr) {
        TypeP ty = base;
        for (;;) { skipAnn(); if (accept(L"*")) { ty = TPtr(ty); while (is(L"const") || is(L"volatile") || is(L"__restrict")) p++; continue; } break; }
        skipAnn();
        if (is(L"(") && at(1).s == L"*") { // puntero a función: (*name)(params)
            p += 2; skipAnn(); if (cur().k == Tk::Ident) { name = cur().s; p++; } expect(L")");
            if (is(L"(")) skipBalanced();
            auto f = std::make_shared<Type>(); f->k = Type::Func; return TPtr(f);
        }
        if (cur().k == Tk::Ident && !isTypeName(cur().s)) { name = cur().s; p++; }
        else if (cur().k == Tk::Ident && u.typedefs.count(cur().s) == 0 && IsKnownTypeName(cur().s)) {
            // variable con el mismo nombre que un tipo conocido (raro): se acepta como nombre
        }
        for (;;) {
            if (accept(L"[")) {
                int n = 0; if (!is(L"]")) n = (int)parseConstExpr(); expect(L"]");
                ty = TArray(ty, n); continue;
            }
            if (is(L"(")) {
                p++;
                std::vector<std::pair<std::wstring, TypeP>> ps;
                skipAnn();
                if (is(L"VOID") || is(L"void")) { if (at(1).s == L")") p++; }
                while (!is(L")") && !atEnd()) {
                    if (accept(L"...")) continue;
                    skipAnn();
                    TypeP pt = parseSpecifiers();
                    if (!pt) err(L"Tipo de parámetro desconocido: '" + cur().s + L"'", L"Comprueba la ortografía (p. ej. PDRIVER_OBJECT, PUNICODE_STRING, PDEVICE_OBJECT, PIRP).");
                    std::wstring pn; TypeP full = parseDeclarator(pt, pn);
                    if (full->k == Type::Array) full = TPtr(full->base);
                    ps.push_back({ pn, full });
                    skipAnn();
                    if (!accept(L",")) break;
                }
                expect(L")", L"al cerrar la lista de parámetros");
                if (params) *params = ps;
                if (isFunc) *isFunc = true;
                auto f = std::make_shared<Type>(); f->k = Type::Func; f->base = ty; ty = f;
                continue;
            }
            break;
        }
        return ty;
    }
    i64 parseConstExpr() {
        ExprP e = parseCond();
        i64 v = 0; if (!constEval(e.get(), v)) warn(L"Expresión no constante; se usa 0");
        return v;
    }
    bool constEval(const Expr* e, i64& v) {
        if (!e) return false;
        switch (e->k) {
        case EK::Num: v = (i64)e->num; return true;
        case EK::Ident: { auto it = u.enums.find(e->name); if (it != u.enums.end()) { v = it->second; return true; } return BuiltinConstant(e->name, v); }
        case EK::SizeofT: v = TypeSize(e->type); return true;
        case EK::Cast: return constEval(e->a[0].get(), v);
        case EK::Unary: { i64 a; if (!constEval(e->a[0].get(), a)) return false; v = e->op == L"-" ? -a : e->op == L"~" ? ~a : e->op == L"!" ? !a : a; return true; }
        case EK::Binary: {
            i64 a, b; if (!constEval(e->a[0].get(), a) || !constEval(e->a[1].get(), b)) return false;
            const auto& o = e->op;
            if (o == L"+") v = a + b; else if (o == L"-") v = a - b; else if (o == L"*") v = a * b; else if (o == L"/") v = b ? a / b : 0; else if (o == L"%") v = b ? a % b : 0;
            else if (o == L"<<") v = a << b; else if (o == L">>") v = a >> b; else if (o == L"|") v = a | b; else if (o == L"&") v = a & b; else if (o == L"^") v = a ^ b; else return false;
            return true;
        }
        case EK::Call:
            if (e->a[0]->k == EK::Ident && e->a[0]->name == L"CTL_CODE" && e->a.size() == 5) {
                i64 d, f, m, ac; if (!constEval(e->a[1].get(), d) || !constEval(e->a[2].get(), f) || !constEval(e->a[3].get(), m) || !constEval(e->a[4].get(), ac)) return false;
                v = (d << 16) | (ac << 14) | (f << 2) | m; return true;
            }
            return false;
        default: return false;
        }
    }
    // ---- expresiones
    ExprP mk(EK k) { auto e = std::make_shared<Expr>(); e->k = k; e->line = cur().line; e->col = cur().col; return e; }
    ExprP parseExpr() { ExprP l = parseAssign(); while (is(L",")) { auto c = mk(EK::Comma); p++; c->a = { l, parseAssign() }; l = c; } return l; }
    ExprP parseAssign() {
        ExprP l = parseCond();
        static const std::set<std::wstring> ops = { L"=", L"+=", L"-=", L"*=", L"/=", L"%=", L"&=", L"|=", L"^=", L"<<=", L">>=" };
        if (cur().k == Tk::Punct && ops.count(cur().s)) { auto e = mk(EK::Assign); e->op = cur().s; p++; e->a = { l, parseAssign() }; return e; }
        return l;
    }
    ExprP parseCond() {
        ExprP c = parseBin(1);
        if (is(L"?")) { auto e = mk(EK::Cond); p++; ExprP a = parseExpr(); expect(L":", L"en el operador ?:"); ExprP b = parseCond(); e->a = { c, a, b }; return e; }
        return c;
    }
    static int binPrec(const std::wstring& o) {
        if (o == L"||") return 1; if (o == L"&&") return 2; if (o == L"|") return 3; if (o == L"^") return 4; if (o == L"&") return 5;
        if (o == L"==" || o == L"!=") return 6; if (o == L"<" || o == L">" || o == L"<=" || o == L">=") return 7; if (o == L"<<" || o == L">>") return 8;
        if (o == L"+" || o == L"-") return 9; if (o == L"*" || o == L"/" || o == L"%") return 10; return -1;
    }
    ExprP parseBin(int minp) {
        ExprP l = parseUnary();
        for (;;) {
            if (cur().k != Tk::Punct) break;
            int pr = binPrec(cur().s); if (pr < minp) break;
            auto e = mk(EK::Binary); e->op = cur().s; p++;
            ExprP r = parseBin(pr + 1); e->a = { l, r }; l = e;
        }
        return l;
    }
    bool castAhead() {
        if (!is(L"(")) return false;
        size_t save = p; p++; skipAnn();
        bool r = cur().k == Tk::Ident && isTypeName(cur().s) && !(at(1).s == L"(" && false);
        // excluir casos (Nombre) donde Nombre es también variable: comprobamos que tras el tipo venga * o )
        p = save; return r;
    }
    TypeP parseTypeName() {
        TypeP b = parseSpecifiers(); if (!b) err(L"Tipo desconocido: '" + cur().s + L"'");
        std::wstring dummy; return parseDeclarator(b, dummy);
    }
    ExprP parseUnary() {
        if (cur().k == Tk::Punct) {
            const std::wstring o = cur().s;
            if (o == L"++" || o == L"--") { auto e = mk(o == L"++" ? EK::PreInc : EK::PreDec); p++; e->a = { parseUnary() }; return e; }
            if (o == L"&") { auto e = mk(EK::AddrOf); p++; e->a = { parseUnary() }; return e; }
            if (o == L"*") { auto e = mk(EK::Deref); p++; e->a = { parseUnary() }; return e; }
            if (o == L"-" || o == L"+" || o == L"!" || o == L"~") { auto e = mk(EK::Unary); e->op = o; p++; e->a = { parseUnary() }; return e; }
            if (o == L"(" && castAhead()) {
                auto e = mk(EK::Cast); p++; e->type = parseTypeName(); expect(L")", L"al cerrar la conversión de tipo");
                if (is(L"{")) { e->a = { parseInitList() }; return e; }
                e->a = { parseUnary() }; return e;
            }
        }
        if (is(L"sizeof")) {
            p++;
            if (is(L"(") && castAhead()) { auto e = mk(EK::SizeofT); p++; e->type = parseTypeName(); expect(L")"); return e; }
            auto e = mk(EK::SizeofE); e->a = { parseUnary() }; return e;
        }
        return parsePostfix(parsePrimary());
    }
    ExprP parseInitList() {
        auto e = mk(EK::InitList); expect(L"{");
        while (!is(L"}") && !atEnd()) {
            if (accept(L".")) { // inicializador designado .Campo = valor
                auto d = mk(EK::Assign); d->op = L"."; d->name = cur().s; p++; expect(L"="); d->a = { is(L"{") ? parseInitList() : parseAssign() }; e->a.push_back(d);
            } else e->a.push_back(is(L"{") ? parseInitList() : parseAssign());
            if (!accept(L",")) break;
        }
        expect(L"}", L"al cerrar la lista de inicialización");
        return e;
    }
    ExprP parsePrimary() {
        const Token& tk = cur();
        if (tk.k == Tk::Num || tk.k == Tk::Chr) { auto e = mk(EK::Num); e->num = tk.num; e->isUnsigned = tk.isUnsigned; e->isLong64 = tk.isLong64; if (tk.k == Tk::Chr && tk.s.size() > 1) e->str = tk.s; p++; return e; }
        if (tk.k == Tk::Str) { auto e = mk(EK::Str); e->str = tk.s; e->wide = tk.wide; p++; while (cur().k == Tk::Str) { e->str += cur().s; e->wide = e->wide || cur().wide; p++; } return e; }
        if (tk.k == Tk::Ident) {
            // KdPrint((fmt, ...)) / KdPrintEx((...)) → DbgPrint / DbgPrintEx
            if ((tk.s == L"KdPrint" || tk.s == L"KdPrintEx") && at(1).s == L"(" && at(2).s == L"(") {
                auto e = mk(EK::Call); auto fn = mk(EK::Ident); fn->name = tk.s == L"KdPrint" ? L"DbgPrint" : L"DbgPrintEx"; e->a.push_back(fn);
                p += 3;
                while (!is(L")") && !atEnd()) { e->a.push_back(parseAssign()); if (!accept(L",")) break; }
                expect(L")"); expect(L")"); return e;
            }
            auto e = mk(EK::Ident); e->name = tk.s; p++; return e;
        }
        if (accept(L"(")) { ExprP e = parseExpr(); expect(L")", L"al cerrar el paréntesis"); return e; }
        if (is(L"{")) return parseInitList();
        err(L"Expresión no válida: '" + (tk.k == Tk::End ? std::wstring(L"fin del archivo") : tk.s) + L"'");
        return nullptr;
    }
    ExprP parsePostfix(ExprP e) {
        for (;;) {
            if (is(L"(")) {
                auto c = mk(EK::Call); p++; c->a.push_back(e);
                while (!is(L")") && !atEnd()) { c->a.push_back(parseAssign()); if (!accept(L",")) break; }
                expect(L")", L"al cerrar los argumentos de " + ExprText(e.get())); e = c; continue;
            }
            if (is(L"[")) { auto ix = mk(EK::Index); p++; ix->a = { e, parseExpr() }; expect(L"]"); e = ix; continue; }
            if (is(L".") || is(L"->")) {
                auto m = mk(EK::Member); m->arrow = is(L"->"); p++;
                if (cur().k != Tk::Ident) err(L"Se esperaba el nombre de un campo tras '" + std::wstring(m->arrow ? L"->" : L".") + L"'");
                m->name = cur().s; p++; m->a = { e }; e = m; continue;
            }
            if (is(L"++")) { auto x = mk(EK::PostInc); p++; x->a = { e }; e = x; continue; }
            if (is(L"--")) { auto x = mk(EK::PostDec); p++; x->a = { e }; e = x; continue; }
            break;
        }
        return e;
    }
    // ---- sentencias
    StmtP mks(SK k) { auto s = std::make_shared<Stmt>(); s->k = k; s->line = cur().line; return s; }
    bool declAhead() {
        size_t save = p; skipAnn();
        bool r = false;
        if (cur().k == Tk::Ident && isTypeName(cur().s)) {
            r = true;
            // "Tipo(...)" con paréntesis inmediato no es declaración (llamada con nombre de tipo, raro)
        } else if (cur().k == Tk::Ident && at(1).k == Tk::Ident && !isAnnotation(at(1).s) && (at(2).s == L";" || at(2).s == L"=" || at(2).s == L"," || at(2).s == L"[")) {
            // "Desconocido nombre;" → casi seguro un tipo mal escrito
            u.diags.push_back({ cur().line, cur().col, 2, L"Tipo desconocido '" + cur().s + L"'", L"Comprueba la ortografía o define el tipo (typedef) antes de usarlo." });
            r = true;
        }
        p = save; return r;
    }
    StmtP parseDeclStmt() {
        auto s = mks(SK::Decl);
        bool st = false;
        TypeP base = parseSpecifiers(&st);
        if (!base) { p++; base = TInt(4, true); }
        do {
            Decl d; d.isStatic = st; d.line = cur().line;
            d.t = parseDeclarator(base, d.name);
            if (d.name.empty()) err(L"Falta el nombre de la variable");
            if (accept(L"=")) d.init = is(L"{") ? parseInitList() : parseAssign();
            if (d.t->k == Type::Array && d.t->count == 0 && d.init) {
                if (d.init->k == EK::Str) d.t = TArray(d.t->base, (int)d.init->str.size() + 1);
                else if (d.init->k == EK::InitList) d.t = TArray(d.t->base, (int)d.init->a.size());
            }
            s->decls.push_back(d);
        } while (accept(L","));
        expect(L";", L"al final de la declaración");
        return s;
    }
    StmtP parseStmt() {
        skipAnn();
        if (is(L"{")) return parseBlock();
        if (is(L";")) { auto s = mks(SK::Empty); p++; return s; }
        if (is(L"if")) {
            auto s = mks(SK::If); p++; expect(L"(", L"tras if"); s->e = parseExpr(); expect(L")", L"al cerrar la condición del if");
            s->s1 = parseStmt(); if (accept(L"else")) s->s2 = parseStmt(); return s;
        }
        if (is(L"while")) { auto s = mks(SK::While); p++; expect(L"("); s->e = parseExpr(); expect(L")"); s->s1 = parseStmt(); return s; }
        if (is(L"do")) { auto s = mks(SK::DoWhile); p++; s->s1 = parseStmt(); expect(L"while"); expect(L"("); s->e = parseExpr(); expect(L")"); expect(L";"); return s; }
        if (is(L"for")) {
            auto s = mks(SK::For); p++; expect(L"(");
            if (!is(L";")) { if (declAhead()) s->s2 = parseDeclStmt(); else { s->e = parseExpr(); expect(L";"); } } else p++;
            if (!is(L";")) s->e2 = parseExpr(); expect(L";");
            if (!is(L")")) s->e3 = parseExpr(); expect(L")");
            s->s1 = parseStmt(); return s;
        }
        if (is(L"switch")) { auto s = mks(SK::Switch); p++; expect(L"("); s->e = parseExpr(); expect(L")"); s->s1 = parseStmt(); return s; }
        if (is(L"case")) { auto s = mks(SK::Case); p++; s->caseExpr = parseCond(); expect(L":", L"tras el valor del case"); return s; }
        if (is(L"default")) { auto s = mks(SK::Default); p++; expect(L":"); return s; }
        if (is(L"break")) { auto s = mks(SK::Break); p++; expect(L";"); return s; }
        if (is(L"continue")) { auto s = mks(SK::Continue); p++; expect(L";"); return s; }
        if (is(L"__leave")) { auto s = mks(SK::Leave); p++; expect(L";"); return s; }
        if (is(L"return")) { auto s = mks(SK::Return); p++; if (!is(L";")) s->e = parseExpr(); expect(L";", L"tras return"); return s; }
        if (is(L"goto")) err(L"goto no está soportado en la simulación", L"Reestructura con if/else o una función auxiliar.");
        if (is(L"__try") || is(L"try")) {
            auto s = mks(SK::Try); p++; s->s1 = parseBlock();
            if (accept(L"__except") || accept(L"except")) { expect(L"("); s->exceptFilter = parseExpr(); expect(L")"); s->s2 = parseBlock(); }
            else if (accept(L"__finally") || accept(L"finally")) { s->isFinally = true; s->s2 = parseBlock(); }
            else err(L"Se esperaba __except o __finally tras __try");
            return s;
        }
        if (declAhead()) return parseDeclStmt();
        auto s = mks(SK::Expr); s->e = parseExpr(); expect(L";", L"al final de la sentencia"); return s;
    }
    StmtP parseBlock() {
        auto s = mks(SK::Block); expect(L"{");
        while (!is(L"}") && !atEnd()) {
            try { s->body.push_back(parseStmt()); }
            catch (ParseError&) { recoverStmt(); }
        }
        s->endLine = cur().line;
        expect(L"}", L"al cerrar el bloque");
        return s;
    }
    void recoverStmt() { while (!atEnd() && !is(L";") && !is(L"}")) { if (is(L"{")) { int d = 0; do { if (is(L"{")) d++; else if (is(L"}")) d--; p++; } while (d > 0 && !atEnd()); continue; } p++; } if (is(L";")) p++; }
    // ---- nivel superior
    void parseTop() {
        while (!atEnd()) {
            size_t start = p;
            try {
                skipAnn();
                if (accept(L";")) continue;
                if (is(L"}")) { p++; continue; } // cierre de extern "C" {
                if (is(L"typedef")) { parseTypedef(); continue; }
                if (!declAhead() && u.scriptMode) { auto s = parseStmt(); u.script.push_back(s); u.scriptLines.push_back(s->line); continue; }
                if (!declAhead()) {
                    err(L"Se esperaba una declaración o una función en el nivel superior y se encontró '" + cur().s + L"'",
                        u.scriptMode ? L"" : L"En un driver el código va dentro de funciones (DriverEntry, rutinas de despacho…).");
                }
                parseExternalDecl();
            } catch (ParseError&) {
                if (p == start) p++;
                // recuperar hasta ; o } de nivel superior
                int depth = 0;
                while (!atEnd()) { if (is(L"{")) depth++; else if (is(L"}")) { depth--; if (depth <= 0) { p++; break; } } else if (is(L";") && depth == 0) { p++; break; } p++; }
            }
        }
    }
    void parseTypedef() {
        p++;
        TypeP base = parseSpecifiers();
        if (!base) err(L"Tipo desconocido en typedef: '" + cur().s + L"'");
        do {
            std::wstring name; TypeP t = parseDeclarator(base, name);
            if (!name.empty()) {
                auto c = std::make_shared<Type>(*t); if (c->k == Type::Struct || c->k == Type::Int) c->name = name;
                if (c->k == Type::Ptr && c->name.empty()) c->name = name;
                u.typedefs[name] = c;
            }
        } while (accept(L","));
        expect(L";", L"al final del typedef");
    }
    void parseExternalDecl() {
        bool st = false, td = false;
        int line = cur().line;
        TypeP base = parseSpecifiers(&st, &td);
        if (!base) err(L"Tipo desconocido: '" + cur().s + L"'");
        if (accept(L";")) return; // struct X {...};
        for (;;) {
            std::wstring name; std::vector<std::pair<std::wstring, TypeP>> params; bool isFunc = false;
            int nline = cur().line;
            TypeP t = parseDeclarator(base, name, &params, &isFunc);
            skipAnn();
            if (base->k == Type::Func && !isFunc) return expectSemi(); // DRIVER_UNLOAD Unload;
            if (isFunc && is(L"{")) {
                auto f = std::make_shared<FuncDef>(); f->name = name; f->ret = t->base ? t->base : TVoid(); f->params = params; f->line = line; f->isStatic = st;
                if (u.func(name)) u.diags.push_back({ nline, 1, 2, L"La función " + name + L" ya está definida" });
                f->body = parseBlock(); f->endLine = f->body->endLine;
                u.funcs.push_back(f);
                return;
            }
            if (!isFunc) {
                Decl d; d.name = name; d.t = t; d.isStatic = st; d.line = nline;
                if (accept(L"=")) d.init = is(L"{") ? parseInitList() : parseAssign();
                if (d.t->k == Type::Array && d.t->count == 0 && d.init && d.init->k == EK::Str) d.t = TArray(d.t->base, (int)d.init->str.size() + 1);
                if (u.scriptMode) { auto s = std::make_shared<Stmt>(); s->k = SK::Decl; s->line = s->endLine = nline; s->decls.push_back(d); u.script.push_back(s); u.scriptLines.push_back(nline); }
                else u.globals.push_back(d);
            }
            if (accept(L",")) continue;
            expectSemi(); return;
        }
    }
    void expectSemi() { expect(L";", L"al final de la declaración"); }
};
} // namespace

std::wstring ExprText(const Expr* e) {
    if (!e) return L"";
    switch (e->k) {
    case EK::Num: return e->str.size() > 1 ? L"'" + e->str + L"'" : (e->num > 9 ? hexw(e->num) : std::to_wstring(e->num));
    case EK::Str: return (e->wide ? L"L\"" : L"\"") + e->str + L"\"";
    case EK::Ident: return e->name;
    case EK::Unary: return e->op + ExprText(e->a[0].get());
    case EK::AddrOf: return L"&" + ExprText(e->a[0].get());
    case EK::Deref: return L"*" + ExprText(e->a[0].get());
    case EK::Binary: return ExprText(e->a[0].get()) + L" " + e->op + L" " + ExprText(e->a[1].get());
    case EK::Assign: return ExprText(e->a[0].get()) + L" " + e->op + L" " + ExprText(e->a[1].get());
    case EK::Cond: return ExprText(e->a[0].get()) + L" ? " + ExprText(e->a[1].get()) + L" : " + ExprText(e->a[2].get());
    case EK::Call: { std::wstring s = ExprText(e->a[0].get()) + L"("; for (size_t i = 1; i < e->a.size(); i++) { if (i > 1) s += L", "; s += ExprText(e->a[i].get()); } return s + L")"; }
    case EK::Member: return ExprText(e->a[0].get()) + (e->arrow ? L"->" : L".") + e->name;
    case EK::Index: return ExprText(e->a[0].get()) + L"[" + ExprText(e->a[1].get()) + L"]";
    case EK::Cast: return L"(" + (e->type ? e->type->str() : L"?") + L")" + ExprText(e->a[0].get());
    case EK::SizeofT: return L"sizeof(" + (e->type ? e->type->str() : L"?") + L")";
    case EK::SizeofE: return L"sizeof " + ExprText(e->a[0].get());
    case EK::PreInc: return L"++" + ExprText(e->a[0].get()); case EK::PreDec: return L"--" + ExprText(e->a[0].get());
    case EK::PostInc: return ExprText(e->a[0].get()) + L"++"; case EK::PostDec: return ExprText(e->a[0].get()) + L"--";
    case EK::Comma: return ExprText(e->a[0].get()) + L", " + ExprText(e->a[1].get());
    case EK::InitList: { std::wstring s = L"{ "; for (size_t i = 0; i < e->a.size(); i++) { if (i) s += L", "; s += ExprText(e->a[i].get()); } return s + L" }"; }
    }
    return L"?";
}

std::shared_ptr<Unit> ParseUnit(const std::wstring& src, bool scriptMode, const Unit* shared, bool kernel) {
    auto u = std::make_shared<Unit>(); u->source = src; u->scriptMode = scriptMode;
    u->lines = splitw(src, L'\n');
    if (shared) { u->macros = shared->macros; u->typedefs = shared->typedefs; u->structs = shared->structs; u->enums = shared->enums; }
    auto toks = Lex(src, u->diags);
    PP pp(*u, toks, kernel); pp.run();
    Parser ps(*u, pp.out, kernel);
    ps.parseTop();
    std::stable_sort(u->diags.begin(), u->diags.end(), [](const Diag& a, const Diag& b) { return a.line < b.line; });
    return u;
}
}
