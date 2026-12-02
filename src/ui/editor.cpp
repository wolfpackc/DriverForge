// DriverForge — editor de código (resaltado, diagnósticos, autocompletado, ayuda de parámetros)
#include "app.h"
#include <cmath>

namespace {
// ---------------------------------------------------------------- análisis en caché por documento
struct DocInfo { std::wstring text; std::shared_ptr<df::Unit> unit; std::vector<df::Diag> diags; std::set<std::wstring> types, funcs, macros, idents; };
std::map<std::wstring, DocInfo> g_info;
DocInfo& info(const std::wstring& id) {
    std::wstring* t = DocText(id); auto& di = g_info[id];
    if (!t || (di.unit && di.text == *t)) return di;
    di.text = *t; di.types.clear(); di.funcs.clear(); di.macros.clear(); di.idents.clear();
    if (DocIsDriver(id)) di.unit = df::ParseUnit(*t, false, A.w.shared.get(), true);
    else if (id == L"hdr") di.unit = df::ParseUnit(*t, false, nullptr, true);
    else {
        std::wstring pre = A.w.sharedHeader;
        for (auto& d : A.sc.drivers) for (auto& l : df::splitw(d.source, L'\n')) { auto x = df::trimw(l); if (df::startsw(x, L"#define") && (x.find(L"CTL_CODE") != std::wstring::npos || x.find(L"IOCTL_") != std::wstring::npos)) pre += L"\n" + x; }
        auto preU = df::ParseUnit(pre, false, A.w.shared.get(), false);
        di.unit = df::ParseUnit(*t, true, preU.get(), false);
        for (auto& m : preU->macros) di.macros.insert(m.first);
    }
    di.diags = di.unit->diags;
    for (auto& kv : di.unit->typedefs) di.types.insert(kv.first);
    for (auto& kv : di.unit->structs) di.types.insert(kv.first);
    for (auto& f : di.unit->funcs) di.funcs.insert(f->name);
    for (auto& m : di.unit->macros) di.macros.insert(m.first);
    if (A.w.shared) for (auto& m : A.w.shared->macros) di.macros.insert(m.first);
    // identificadores del documento (autocompletado)
    std::wstring cur; for (wchar_t c : *t) { if (iswalnum(c) || c == L'_') cur += c; else { if (cur.size() > 2 && !iswdigit(cur[0])) di.idents.insert(cur); cur.clear(); } }
    return di;
}
bool isKw(const std::wstring& s) {
    static const std::set<std::wstring> k = { L"if", L"else", L"for", L"while", L"do", L"switch", L"case", L"default", L"break", L"continue", L"return", L"sizeof", L"typedef", L"struct", L"union", L"enum",
        L"static", L"const", L"volatile", L"extern", L"__try", L"__except", L"__finally", L"__leave", L"goto", L"inline", L"__inline", L"register", L"unsigned", L"signed" };
    return k.count(s) > 0;
}
// ---------------------------------------------------------------- caché de líneas con color
struct LineLayout { IDWriteTextLayout* l = nullptr; };
std::unordered_map<std::wstring, IDWriteTextLayout*> g_lines;
std::map<u32, ID2D1SolidColorBrush*> g_brushes;
ID2D1RenderTarget* g_rtSeen = nullptr; float g_sizeSeen = 0; bool g_darkSeen = true;
ID2D1SolidColorBrush* brush(u32 c) {
    auto it = g_brushes.find(c); if (it != g_brushes.end()) return it->second;
    ID2D1SolidColorBrush* b = nullptr; G.rt->CreateSolidColorBrush(Col(c), &b); g_brushes[c] = b; return b;
}
void resetCaches() {
    for (auto& l : g_lines) if (l.second) l.second->Release(); g_lines.clear();
    for (auto& b : g_brushes) if (b.second) b.second->Release(); g_brushes.clear();
}
struct Span { size_t a, n; u32 c; bool bold; };
std::vector<Span> tokenize(const std::wstring& s, bool& inBlock, DocInfo& di) {
    std::vector<Span> r; size_t i = 0, n = s.size();
    auto push = [&](size_t a, size_t len, u32 c, bool b = false) { if (len) r.push_back({ a, len, c, b }); };
    if (inBlock) { size_t e = s.find(L"*/"); if (e == std::wstring::npos) { push(0, n, T.cmt); return r; } push(0, e + 2, T.cmt); i = e + 2; inBlock = false; }
    size_t fs = 0; while (fs < n && iswspace(s[fs])) fs++;
    bool pre = fs < n && s[fs] == L'#';
    while (i < n) {
        wchar_t c = s[i];
        if (c == L'/' && i + 1 < n && s[i + 1] == L'/') { push(i, n - i, T.cmt); break; }
        if (c == L'/' && i + 1 < n && s[i + 1] == L'*') { size_t e = s.find(L"*/", i + 2); if (e == std::wstring::npos) { push(i, n - i, T.cmt); inBlock = true; break; } push(i, e + 2 - i, T.cmt); i = e + 2; continue; }
        if (c == L'"' || c == L'\'' || ((c == L'L') && i + 1 < n && (s[i + 1] == L'"' || s[i + 1] == L'\''))) {
            size_t a = i; if (c == L'L') i++; wchar_t q = s[i]; i++;
            while (i < n && s[i] != q) { if (s[i] == L'\\') i++; i++; }
            if (i < n) i++;
            push(a, i - a, T.str); continue;
        }
        if (iswdigit(c)) { size_t a = i; while (i < n && (iswalnum(s[i]) || s[i] == L'.')) i++; push(a, i - a, T.num); continue; }
        if (iswalpha(c) || c == L'_') {
            size_t a = i; while (i < n && (iswalnum(s[i]) || s[i] == L'_')) i++;
            std::wstring w = s.substr(a, i - a);
            size_t j = i; while (j < n && s[j] == L' ') j++;
            bool call = j < n && s[j] == L'(';
            u32 col = T.text; bool bold = false;
            if (pre && a == fs + 1) col = T.mac;
            else if (isKw(w)) { col = T.kw; bold = true; }
            else if (df::IsKnownTypeName(w) || di.types.count(w) || w == L"VOID" || w == L"int" || w == L"char" || w == L"void") col = T.type;
            else if (di.funcs.count(w)) col = T.fn, bold = call;
            else if (FindSig(w) || df::ApiKind(w)) col = T.api;
            else { i64 v; if (df::BuiltinConstant(w, v) || di.macros.count(w) || w == L"TRUE" || w == L"FALSE" || w == L"NULL") col = T.mac; else if (call) col = T.api; }
            push(a, i - a, col, bold); continue;
        }
        if (pre && c == L'#') { push(i, 1, T.mac); i++; continue; }
        if (wcschr(L"{}()[];,", c)) { push(i, 1, T.dim); i++; continue; }
        if (wcschr(L"+-*/%=<>!&|^~?:.", c)) { push(i, 1, T.kw); i++; continue; }
        i++;
    }
    return r;
}
IDWriteTextLayout* lineLayout(const std::wstring& s, bool& inBlock, DocInfo& di, float w, float h) {
    bool startBlock = inBlock;
    std::wstring key = s; key += startBlock ? L'\x1' : L'\x2';
    auto it = g_lines.find(key);
    if (it != g_lines.end()) { tokenize(s, inBlock, di); return it->second; }
    if (g_lines.size() > 4000) { for (auto& l : g_lines) if (l.second) l.second->Release(); g_lines.clear(); }
    IDWriteTextLayout* l = nullptr;
    G.dw->CreateTextLayout(s.c_str(), (UINT32)s.size(), G.fmt[F_CODE], 20000, h, &l);
    if (l) {
        l->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING tr{ DWRITE_TRIMMING_GRANULARITY_NONE, 0, 0 }; l->SetTrimming(&tr, nullptr);
        l->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        for (auto& sp : tokenize(s, inBlock, di)) {
            DWRITE_TEXT_RANGE r{ (UINT32)sp.a, (UINT32)sp.n };
            l->SetDrawingEffect(brush(sp.c), r);
            if (sp.bold) l->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, r);
            if (sp.c == T.cmt) l->SetFontStyle(DWRITE_FONT_STYLE_ITALIC, r);
        }
    } else tokenize(s, inBlock, di);
    g_lines[key] = l;
    return l;
}
// ---------------------------------------------------------------- geometría
float g_cw = 7.5f, g_lh = 20;
D2D1_RECT_F g_text{}; std::wstring g_doc;
std::vector<size_t> lineStarts(const std::wstring& t) { std::vector<size_t> v{ 0 }; for (size_t i = 0; i < t.size(); i++) if (t[i] == L'\n') v.push_back(i + 1); return v; }
void posToLc(const std::wstring& t, size_t p, int& line, int& col) { line = 0; col = 0; for (size_t i = 0; i < p && i < t.size(); i++) { if (t[i] == L'\n') { line++; col = 0; } else col++; } }
size_t lcToPos(const std::wstring& t, int line, int col) {
    auto ls = lineStarts(t); line = std::max(0, std::min(line, (int)ls.size() - 1));
    size_t a = ls[line], e = a; while (e < t.size() && t[e] != L'\n') e++;
    return std::min(a + (size_t)std::max(0, col), e);
}
size_t posAt(const std::wstring& t, float x, float y) {
    auto& e = A.ed[g_doc];
    int line = (int)floorf((y - g_text.top + e.sy) / g_lh); int col = (int)floorf((x - g_text.left + e.sx) / g_cw + 0.5f);
    return lcToPos(t, line, col);
}
void ensureVisible(EdState& e, const std::wstring& t) {
    int l, c; posToLc(t, e.caret, l, c);
    float y = l * g_lh, vh = RHt(g_text);
    if (y < e.sy) e.sy = y; else if (y + g_lh > e.sy + vh) e.sy = y + g_lh - vh;
    float x = c * g_cw, vw = RWd(g_text);
    if (x < e.sx) e.sx = std::max(0.f, x - 40); else if (x + g_cw > e.sx + vw) e.sx = x + g_cw - vw + 40;
}
void snapshot(EdState& e, const std::wstring& t, bool force) {
    double n = A.now();
    if (force || e.undo.empty() || n - e.lastEdit > 0.9) { e.undo.push_back({ t, e.caret }); if (e.undo.size() > 300) e.undo.erase(e.undo.begin()); }
    e.redo.clear(); e.lastEdit = n;
}
void changed() { DocChanged(A.curDoc); A.ed[A.curDoc].dirty = true; }
std::wstring wordBefore(const std::wstring& t, size_t c, size_t& start) { start = c; while (start && (iswalnum(t[start - 1]) || t[start - 1] == L'_')) start--; return t.substr(start, c - start); }

// ---------------------------------------------------------------- autocompletado
void updateAutocomplete(bool force) {
    std::wstring* t = DocText(A.curDoc); if (!t) { A.acOpen = false; return; }
    auto& e = A.ed[A.curDoc];
    size_t st; std::wstring w = wordBefore(*t, e.caret, st);
    if (w.size() < (force ? 0u : 2u) || (!w.empty() && iswdigit(w[0]))) { A.acOpen = false; return; }
    std::vector<std::pair<std::wstring, std::wstring>> items; std::set<std::wstring> seen;
    bool kernel = DocIsDriver(A.curDoc) || A.curDoc == L"hdr";
    auto add = [&](const std::wstring& name, const std::wstring& desc) { if (seen.count(name) || name == w) return; if (!w.empty() && !df::startsw(name, w)) return; seen.insert(name); items.push_back({ name, desc }); };
    for (auto& s : ApiSigs()) if (s.scope == 2 || (s.scope == 0) == kernel) add(s.name, s.ret + L" " + s.name + L"(…)");
    auto& di = info(A.curDoc);
    for (auto& f : di.funcs) add(f, L"función del documento");
    for (auto& m : di.macros) add(m, L"macro");
    static const wchar_t* kTypesK[] = { L"PDEVICE_OBJECT", L"PDRIVER_OBJECT", L"PIRP", L"PIO_STACK_LOCATION", L"PFILE_OBJECT", L"UNICODE_STRING", L"NTSTATUS", L"ULONG", L"ULONG_PTR", L"PVOID", L"PUCHAR", L"PULONG", L"BOOLEAN", L"KIRQL", L"KSPIN_LOCK", L"PMDL", L"SIZE_T", L"VOID", L"HANDLE", L"PEPROCESS" };
    static const wchar_t* kTypesU[] = { L"HANDLE", L"DWORD", L"BOOL", L"ULONG", L"char", L"WCHAR", L"PVOID", L"LPVOID", L"BYTE", L"SIZE_T" };
    if (kernel) for (auto x : kTypesK) add(x, L"tipo"); else for (auto x : kTypesU) add(x, L"tipo");
    static const wchar_t* prefixes[] = { L"STATUS_", L"IRP_MJ_", L"FILE_", L"METHOD_", L"GENERIC_", L"DO_", L"POOL_FLAG_", L"OPEN_", L"CREATE_", L"ERROR_", L"IO_", L"DPFLTR_", L"EXCEPTION_", L"SE_", L"INVALID_", L"MAXIMUM_", L"SYNCHRONIZE", L"READ_CONTROL", L"Normal", L"NonPaged", L"Paged" };
    for (auto p : prefixes) if (df::startsw(w, p) || df::startsw(p, w)) for (auto& n : df::ConstNamesWithPrefix(p)) { if (items.size() > 60) break; add(n, L"constante"); }
    for (auto& id : di.idents) add(id, L"");
    if (!kernel) for (auto n : { L"printf", L"GetLastError", L"INVALID_HANDLE_VALUE", L"NULL", L"TRUE", L"FALSE" }) add(n, L"");
    else for (auto n : { L"DbgPrint", L"KdPrint", L"RTL_CONSTANT_STRING", L"UNREFERENCED_PARAMETER", L"NT_SUCCESS", L"RtlZeroMemory", L"RtlCopyMemory", L"IoGetCurrentIrpStackLocation", L"NULL", L"TRUE", L"FALSE" }) add(n, L"");
    std::stable_sort(items.begin(), items.end(), [&](auto& a, auto& b) { bool ea = a.first.compare(0, w.size(), w) == 0, eb = b.first.compare(0, w.size(), w) == 0; if (ea != eb) return ea; return a.first.size() < b.first.size(); });
    if (items.size() > 14) items.resize(14);
    A.acItems = items; A.acSel = 0; A.acStart = st; A.acOpen = !items.empty();
}
void acceptAutocomplete() {
    std::wstring* t = DocText(A.curDoc); if (!t || !A.acOpen || A.acSel >= (int)A.acItems.size()) return;
    auto& e = A.ed[A.curDoc]; snapshot(e, *t, true);
    std::wstring ins = A.acItems[A.acSel].first;
    t->replace(A.acStart, e.caret - A.acStart, ins); e.caret = A.acStart + ins.size(); e.anchor = std::wstring::npos;
    if (auto s = FindSig(ins)) { if (e.caret >= t->size() || (*t)[e.caret] != L'(') { t->insert(e.caret, L"("); e.caret++; } (void)s; }
    A.acOpen = false; changed();
}
// ---------------------------------------------------------------- ayuda de parámetros
bool callContext(const std::wstring& t, size_t c, std::wstring& fn, int& param, size_t& argStart) {
    int depth = 0; param = 0; argStart = c;
    for (size_t i = c; i > 0 && c - i < 3000; i--) {
        wchar_t ch = t[i - 1];
        if (ch == L';' || ch == L'{' || ch == L'}') return false;
        if (ch == L'"') { size_t j = i - 1; while (j > 0 && !(t[j - 1] == L'"' && (j < 2 || t[j - 2] != L'\\'))) j--; if (j == 0) return false; i = j; continue; }
        if (ch == L')') depth++;
        else if (ch == L'(') {
            if (depth == 0) {
                size_t e = i - 1; while (e && t[e - 1] == L' ') e--; size_t s = e; while (s && (iswalnum(t[s - 1]) || t[s - 1] == L'_')) s--;
                fn = t.substr(s, e - s); if (fn.empty()) return false;
                if (param == 0) argStart = i;
                return true;
            }
            depth--;
        } else if (ch == L',' && depth == 0) { if (param == 0) argStart = i; param++; }
    }
    return false;
}
}

bool EditorFocused() { return A.focus == L"editor"; }
static bool g_ctrlHandled = false;   // evita duplicar Ctrl+C/V/X/Z/Y entre WM_KEYDOWN y WM_CHAR
void EditorCopy(bool cut) {
    std::wstring* t = DocText(A.curDoc); if (!t) return; auto& e = A.ed[A.curDoc]; e.caret = std::min(e.caret, t->size());
    size_t a, b; int line, col; posToLc(*t, e.caret, line, col);
    bool sel = e.anchor != std::wstring::npos && e.anchor != e.caret;
    if (sel) { a = std::min(e.anchor, e.caret); b = std::min(std::max(e.anchor, e.caret), t->size()); }
    else { a = lcToPos(*t, line, 0); b = std::min(t->size(), lcToPos(*t, line, 100000) + 1); }
    CopyText(t->substr(a, b - a));
    if (cut) { snapshot(e, *t, true); t->erase(a, b - a); e.caret = a; e.anchor = std::wstring::npos; changed(); }
    ToastMsg(std::wstring(cut ? L"Cortado" : L"Copiado") + (sel ? L"" : L" (línea completa)") + L": " + std::to_wstring(b - a) + L" caracteres");
}
void EditorPaste() {
    std::wstring* t = DocText(A.curDoc); if (!t) return; auto& e = A.ed[A.curDoc]; e.caret = std::min(e.caret, t->size());
    std::wstring p = PasteText(); if (p.empty()) { ToastMsg(L"El portapapeles no contiene texto", T.warn); return; }
    for (auto& ch : p) if (ch == L'\t') ch = L' ';
    snapshot(e, *t, true);
    if (e.anchor != std::wstring::npos && e.anchor != e.caret) { size_t a = std::min(e.anchor, e.caret), b = std::min(std::max(e.anchor, e.caret), t->size()); t->erase(a, b - a); e.caret = a; }
    t->insert(e.caret, p); e.caret += p.size(); e.anchor = std::wstring::npos; changed(); ensureVisible(e, *t); A.focus = L"editor";
}
void EditorUndo(bool redo) {
    std::wstring* t = DocText(A.curDoc); if (!t) return; auto& e = A.ed[A.curDoc];
    auto& from = redo ? e.redo : e.undo; auto& to = redo ? e.undo : e.redo;
    if (from.empty()) { ToastMsg(redo ? L"Nada que rehacer" : L"Nada que deshacer", T.warn); return; }
    to.push_back({ *t, e.caret }); *t = from.back().first; e.caret = std::min(from.back().second, t->size()); from.pop_back(); e.anchor = std::wstring::npos; changed();
}
void EditorSelectAll() { std::wstring* t = DocText(A.curDoc); if (!t) return; auto& e = A.ed[A.curDoc]; e.anchor = 0; e.caret = t->size(); A.focus = L"editor"; }
void EditorGotoLine(const std::wstring& doc, int line) {
    if (!DocText(doc)) return;
    SelectDoc(doc);
    auto& e = A.ed[doc]; std::wstring* t = DocText(doc);
    e.caret = lcToPos(*t, line - 1, 0); e.anchor = std::wstring::npos;
    float vh = RHt(g_text) > 10 ? RHt(g_text) : 400;
    e.sy = std::max(0.f, (line - 1) * g_lh - vh / 2);
}
void EditorInsert(const std::wstring& code0, bool atLineStart) {
    std::wstring* t = DocText(A.curDoc); if (!t) return;
    auto& e = A.ed[A.curDoc]; snapshot(e, *t, true);
    std::wstring code = code0;
    size_t pos = std::min(e.caret, t->size());
    if (atLineStart) { while (pos && (*t)[pos - 1] != L'\n') pos--; if (!code.empty() && code.back() != L'\n') code += L'\n'; }
    t->insert(pos, code); e.caret = pos + code.size(); e.anchor = std::wstring::npos;
    changed(); ensureVisible(e, *t);
    A.focus = L"editor";
}

// ---------------------------------------------------------------- teclado
void EditorKey(WPARAM k) {
    std::wstring* t = DocText(A.curDoc); if (!t) return;
    auto& e = A.ed[A.curDoc]; e.caret = std::min(e.caret, t->size());
    bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    auto hasSel = [&] { return e.anchor != std::wstring::npos && e.anchor != e.caret; };
    auto selRange = [&](size_t& a, size_t& b) { a = std::min(e.anchor, e.caret); b = std::min(std::max(e.anchor, e.caret), t->size()); };
    auto delSel = [&] { size_t a, b; selRange(a, b); t->erase(a, b - a); e.caret = a; e.anchor = std::wstring::npos; };
    auto move = [&](size_t nc) { if (shift) { if (e.anchor == std::wstring::npos) e.anchor = e.caret; } else e.anchor = std::wstring::npos; e.caret = std::min(nc, t->size()); A.acOpen = false; };
    int line, col; posToLc(*t, e.caret, line, col);
    if (A.acOpen) {
        if (k == VK_DOWN) { A.acSel = (A.acSel + 1) % (int)A.acItems.size(); return; }
        if (k == VK_UP) { A.acSel = (A.acSel + (int)A.acItems.size() - 1) % (int)A.acItems.size(); return; }
        if (k == VK_RETURN || k == VK_TAB) { acceptAutocomplete(); return; }
    }
    switch (k) {
    case VK_LEFT: { size_t p = e.caret; if (ctrl) { while (p && !iswalnum((*t)[p - 1]) && (*t)[p - 1] != L'_') p--; while (p && (iswalnum((*t)[p - 1]) || (*t)[p - 1] == L'_')) p--; } else if (hasSel() && !shift) p = std::min(e.anchor, e.caret); else if (p) p--; move(p); break; }
    case VK_RIGHT: { size_t p = e.caret; if (ctrl) { while (p < t->size() && (iswalnum((*t)[p]) || (*t)[p] == L'_')) p++; while (p < t->size() && !iswalnum((*t)[p]) && (*t)[p] != L'_') p++; } else if (hasSel() && !shift) p = std::max(e.anchor, e.caret); else if (p < t->size()) p++; move(p); break; }
    case VK_UP: if (ctrl) { e.sy = std::max(0.f, e.sy - g_lh); return; } move(lcToPos(*t, line - 1, col)); break;
    case VK_DOWN: if (ctrl) { e.sy += g_lh; return; } move(lcToPos(*t, line + 1, col)); break;
    case VK_PRIOR: move(lcToPos(*t, line - (int)(RHt(g_text) / g_lh), col)); break;
    case VK_NEXT: move(lcToPos(*t, line + (int)(RHt(g_text) / g_lh), col)); break;
    case VK_HOME: { size_t s = lcToPos(*t, line, 0), f = s; while (f < t->size() && ((*t)[f] == L' ' || (*t)[f] == L'\t')) f++; move(ctrl ? 0 : (e.caret == f ? s : f)); break; }
    case VK_END: move(ctrl ? t->size() : lcToPos(*t, line, 100000)); break;
    case VK_BACK:
        snapshot(*&e, *t, false);
        if (hasSel()) delSel();
        else if (e.caret) {
            size_t s = e.caret - 1;
            if (ctrl) { while (s && !iswalnum((*t)[s - 1]) && (*t)[s - 1] != L'_' && (*t)[s - 1] != L'\n') s--; while (s && (iswalnum((*t)[s - 1]) || (*t)[s - 1] == L'_')) s--; }
            else if (col >= 4) { bool sp = true; size_t ls = lcToPos(*t, line, 0); for (size_t q = ls; q < e.caret; q++) if ((*t)[q] != L' ') sp = false; if (sp) s = e.caret - ((col % 4) ? col % 4 : 4); }
            t->erase(s, e.caret - s); e.caret = s;
        }
        e.anchor = std::wstring::npos; changed(); updateAutocomplete(false); break;
    case VK_DELETE: snapshot(e, *t, false); if (hasSel()) delSel(); else if (e.caret < t->size()) t->erase(e.caret, 1); changed(); A.acOpen = false; break;
    case VK_TAB: {
        snapshot(e, *t, true);
        if (hasSel()) {
            size_t a, b; selRange(a, b); int la, ca, lb, cb; posToLc(*t, a, la, ca); posToLc(*t, b, lb, cb); if (cb == 0 && lb > la) lb--;
            for (int l = lb; l >= la; l--) { size_t p = lcToPos(*t, l, 0); if (shift) { int n = 0; while (n < 4 && p < t->size() && (*t)[p] == L' ') { t->erase(p, 1); n++; } } else t->insert(p, L"    "); }
            e.anchor = lcToPos(*t, la, 0); e.caret = lcToPos(*t, lb, 100000);
        } else if (shift) { size_t p = lcToPos(*t, line, 0); int n = 0; while (n < 4 && p < t->size() && (*t)[p] == L' ') { t->erase(p, 1); n++; } e.caret = e.caret >= (size_t)n ? e.caret - n : 0; }
        else { int n = 4 - (col % 4); t->insert(e.caret, std::wstring(n, L' ')); e.caret += n; }
        changed(); break;
    }
    case VK_RETURN: {
        snapshot(e, *t, true);
        if (hasSel()) delSel();
        size_t ls = lcToPos(*t, line, 0); std::wstring ind; for (size_t q = ls; q < t->size() && (*t)[q] == L' '; q++) ind += L' ';
        size_t p = e.caret; while (p > ls && (*t)[p - 1] == L' ') p--;
        bool open = p > ls && (*t)[p - 1] == L'{', close = e.caret < t->size() && (*t)[e.caret] == L'}';
        std::wstring ins = L"\n" + ind + (open ? L"    " : L"");
        size_t caretAfter = e.caret + ins.size();
        if (open && close) ins += L"\n" + ind;
        t->insert(e.caret, ins); e.caret = caretAfter; e.anchor = std::wstring::npos; changed(); A.acOpen = false; break;
    }
    case VK_SPACE: if (ctrl) { updateAutocomplete(true); return; } break;
    case 'A': if (ctrl) { EditorSelectAll(); g_ctrlHandled = true; } break;
    case 'C': if (ctrl) { EditorCopy(false); g_ctrlHandled = true; } return;
    case 'X': if (ctrl) { EditorCopy(true); g_ctrlHandled = true; } break;
    case 'V': if (ctrl) { EditorPaste(); g_ctrlHandled = true; } return;
    case 'Z': if (ctrl) { EditorUndo(false); g_ctrlHandled = true; } break;
    case 'Y': if (ctrl) { EditorUndo(true); g_ctrlHandled = true; } break;
    case 'F': if (ctrl && shift) { extern void EditorReindent(); EditorReindent(); g_ctrlHandled = true; return; } break;
    case 'D': if (ctrl) { snapshot(e, *t, true); size_t a = lcToPos(*t, line, 0), b = lcToPos(*t, line, 100000); std::wstring l = t->substr(a, b - a); t->insert(b, L"\n" + l); e.caret += l.size() + 1; changed(); } break;
    case VK_OEM_2: if (ctrl) { snapshot(e, *t, true); size_t a = lcToPos(*t, line, 0), f = a; while (f < t->size() && (*t)[f] == L' ') f++; if (t->compare(f, 3, L"// ") == 0) { t->erase(f, 3); if (e.caret >= f + 3) e.caret -= 3; } else if (t->compare(f, 2, L"//") == 0) { t->erase(f, 2); if (e.caret >= f + 2) e.caret -= 2; } else { t->insert(f, L"// "); e.caret += 3; } changed(); } break;
    default: return;
    }
    ensureVisible(e, *t);
}
void EditorChar(wchar_t ch) {
    std::wstring* t = DocText(A.curDoc); if (!t) return;
    if (ch == L'\r' || ch == L'\t' || ch == 8) return;
    if (ch < 32) {
        if (!g_ctrlHandled) { if (ch == 3) EditorCopy(false); else if (ch == 0x16) EditorPaste(); else if (ch == 0x18) EditorCopy(true); else if (ch == 0x1A) EditorUndo(false); else if (ch == 0x19) EditorUndo(true); else if (ch == 1) EditorSelectAll(); }
        g_ctrlHandled = false; return;
    }
    g_ctrlHandled = false;
    if (GetKeyState(VK_CONTROL) < 0 && !(GetKeyState(VK_MENU) < 0)) return;
    auto& e = A.ed[A.curDoc]; e.caret = std::min(e.caret, t->size());
    snapshot(e, *t, !(iswalnum(ch) || ch == L'_'));
    if (e.anchor != std::wstring::npos && e.anchor != e.caret) { size_t a = std::min(e.anchor, e.caret), b = std::max(e.anchor, e.caret); t->erase(a, b - a); e.caret = a; }
    e.anchor = std::wstring::npos;
    // cierre automático
    if (ch == L'}' ) { size_t ls = e.caret; while (ls && (*t)[ls - 1] != L'\n') ls--; bool blank = true; for (size_t q = ls; q < e.caret; q++) if ((*t)[q] != L' ') blank = false; if (blank && e.caret - ls >= 4) { t->erase(e.caret - 4, 4); e.caret -= 4; } }
    if ((ch == L')' || ch == L']' || ch == L'"') && e.caret < t->size() && (*t)[e.caret] == ch) { e.caret++; changed(); ensureVisible(e, *t); return; }
    t->insert(t->begin() + e.caret, ch); e.caret++;
    if (ch == L'(') { t->insert(e.caret, L")"); }
    else if (ch == L'[') t->insert(e.caret, L"]");
    else if (ch == L'"' && (e.caret < 2 || (*t)[e.caret - 2] != L'\\')) { size_t q = 0; for (size_t i = lcToPos(*t, 0, 0); i < e.caret; i++) if ((*t)[i] == L'"') q++; if (q % 2 == 1) t->insert(e.caret, L"\""); }
    changed(); ensureVisible(e, *t);
    if (iswalnum(ch) || ch == L'_') updateAutocomplete(false); else A.acOpen = false;
}

// ---------------------------------------------------------------- dibujo
void DrawEditor(const D2D1_RECT_F& r) {
    if (G.rt != g_rtSeen || G.codeSize != g_sizeSeen || T.dark != g_darkSeen) { resetCaches(); g_rtSeen = G.rt; g_sizeSeen = G.codeSize; g_darkSeen = T.dark; }
    G.fill(r, T.panel);
    std::wstring* t = DocText(A.curDoc);
    // cabecera
    auto hr = RC(r.left, r.top, r.right, r.top + 40);
    G.fill(hr, T.bg2); G.line(hr.left, hr.bottom - 0.5f, hr.right, hr.bottom - 0.5f, T.border);
    if (!t) { EmptyState(RC(r.left, r.top + 40, r.right, r.bottom), IC_CODE, L"Sin documento", L"Añade un driver o un proceso desde el panel izquierdo."); return; }
    bool drv = DocIsDriver(A.curDoc), hdr = A.curDoc == L"hdr";
    df::Drv* d = drv ? DocDriver(A.curDoc) : nullptr; df::Proc* p = (!drv && !hdr) ? DocProc(A.curDoc) : nullptr;
    u32 kc = drv ? 0xFF4D6D : hdr ? 0x9AA8BD : 0xA970FF;
    G.icon(drv ? IC_DRIVER : hdr ? IC_HEADER : IC_PROC, RW(hr.left + 8, hr.top, 22, 40), kc);
    G.text(DocTitle(A.curDoc), RW(hr.left + 34, hr.top + 3, std::max(80.f, RWd(hr) - 430), 20), F_SANS_B, T.textHi);
    std::wstring sub;
    if (drv) sub = d && d->loaded ? (d->source != d->unit->source ? L"cargado · el código ha cambiado: descárgalo y vuelve a cargarlo" : L"cargado en el kernel simulado") : L"driver (modo kernel) · no cargado";
    else if (hdr) sub = L"cabecera común: la ven el driver y los procesos (IOCTLs, estructuras)";
    else if (p) sub = std::wstring(L"PID ") + std::to_wstring(p->pid) + L" · " + p->tok.user + L" · " + df::IntegrityName(p->tok.integrity) + (p->finished ? L" · terminado" : p->crashed ? L" · cerrado por excepción" : p->hung ? L" · colgado" : L"");
    G.text(sub, RW(hr.left + 34, hr.top + 21, std::max(80.f, RWd(hr) - 430), 16), F_SANS_S, d && d->loaded && d->source != d->unit->source ? T.warn : T.dim);
    float bx = hr.right - 8;
    auto hb = [&](wchar_t ic, const std::wstring& id, std::function<void()> f, const std::wstring& tip, bool en = true, u32 col = 0) { bx -= 30; IconButton(RW(bx, hr.top + 6, 28, 28), id, ic, f, tip, false, col, en); };
    hb(IC_LAYOUT, L"ed:reindent", [] { EditorReindent(); }, L"Reformatear la sangría del documento (Ctrl+Mayús+F)");
    hb(IC_PAGE, L"ed:paste", [] { EditorPaste(); }, L"Pegar (Ctrl+V)");
    hb(IC_COPY, L"ed:copy", [] { EditorCopy(false); }, L"Copiar la selección o la línea actual (Ctrl+C)");
    hb(IC_UNDO, L"ed:undo", [] { EditorUndo(false); }, L"Deshacer (Ctrl+Z)");
    bx -= 8;
    if (drv) {
        int di = _wtoi(A.curDoc.c_str() + 4);
        hb(IC_CERT, L"ed:build", [di] { ActBuild(di); }, L"Compilar y firmar de verdad (.sys) · Ctrl+B", !A.building);
        hb(IC_STOP, L"ed:unload", [di] { ActUnloadDriver(di); }, L"sc stop (DriverUnload)", d && d->loaded);
        hb(IC_PLAY, L"ed:load", [di] { ActLoadDriver(di); }, L"sc start (DriverEntry)", d && !d->loaded, T.ok);
    } else if (p) {
        int pi = _wtoi(A.curDoc.c_str() + 5);
        hb(IC_BUILD, L"ed:buildc", [pi] { ActBuildClient(pi); }, L"Compilar este cliente como .exe real (lo envuelve en main())", !A.building);
        hb(IC_KEY, L"ed:token", [pi] { A.modal = Modal::Token; A.ni.kind = pi; }, L"Token del proceso: usuario, administrador elevado, integridad baja, SYSTEM…");
        hb(IC_RESET, L"ed:reset", [pi] { ActResetProc(pi); }, L"Reiniciar este proceso (cierra sus handles y vuelve a la primera sentencia)");
        hb(IC_RUNALL, L"ed:all", [pi] { A.runProc = pi; ActRunAll(pi); }, L"Ejecutar todas las sentencias restantes", !p->finished && !p->crashed && !p->hung);
        hb(IC_PLAY, L"ed:step", [pi] { A.runProc = pi; ActStep(pi); }, L"Ejecutar la siguiente sentencia (F10)", !p->finished && !p->crashed && !p->hung, T.ok);
    }
    // métricas
    g_cw = G.measure(L"MMMMMMMMMM", F_CODE, 4000) / 10.f; if (g_cw < 3) g_cw = 7.5f;
    g_lh = floorf(G.codeSize * 1.55f);
    auto& e = A.ed[A.curDoc]; e.caret = std::min(e.caret, t->size());
    auto ls = lineStarts(*t); int nLines = (int)ls.size();
    float gutter = 18 + G.measure(std::to_wstring(nLines), F_CODE) + 26;
    auto body = RC(r.left, hr.bottom, r.right, r.bottom);
    g_text = RC(body.left + gutter, body.top + 4, body.right - 12, body.bottom - 4); g_doc = A.curDoc;
    float contentH = nLines * g_lh + RHt(g_text) * 0.5f;
    e.sy = clampv(e.sy, 0.f, std::max(0.f, contentH - RHt(g_text)));
    auto& di = info(A.curDoc);
    // marcas por línea: diagnósticos, sentencias del script, pasos del flujo
    std::map<int, std::pair<int, std::wstring>> diag;
    for (auto& dg : di.diags) { auto& x = diag[dg.line]; if (dg.sev >= x.first) { x.first = std::max(x.first, dg.sev + 1); x.second += std::wstring(x.second.empty() ? L"" : L"\n") + dg.msg + (dg.fix.empty() ? L"" : L"\n→ " + dg.fix); } }
    if (d) for (auto& dg : d->runtimeDiags) { auto& x = diag[dg.line]; x.first = std::max(x.first, 2); x.second += std::wstring(x.second.empty() ? L"" : L"\n") + L"(en ejecución) " + dg.msg + (dg.fix.empty() ? L"" : L"\n→ " + dg.fix); }
    std::map<int, std::wstring> stmt; int nextLine = 0;
    if (p && p->unit) { for (size_t i = 0; i < p->unit->scriptLines.size() && i < p->stmtStatus.size(); i++) if (!p->stmtStatus[i].empty()) stmt[p->unit->scriptLines[i]] = p->stmtStatus[i]; if (p->pc < p->unit->scriptLines.size() && !p->finished && !p->crashed && !p->hung) nextLine = p->unit->scriptLines[p->pc]; }
    std::wstring docKey = drv ? L"drv:" + A.sc.drivers[_wtoi(A.curDoc.c_str() + 4)].name : p ? L"proc:" + p->name : L"";
    std::set<int> flowLines; int selLine = 0; int errLine = 0;
    if (A.flowOp >= 0 && A.flowOp < (int)A.w.ops.size()) {
        auto& op = A.w.ops[A.flowOp]; int shown = A.flowAnimating ? A.flowStepsShown : (int)op.steps.size();
        for (int i = 0; i < shown && i < (int)op.steps.size(); i++) { auto& s = op.steps[i]; if (s.doc == docKey && s.line) { flowLines.insert(s.line); if (s.kind >= 3) errLine = s.line; } }
        if (A.flowSel >= 0 && A.flowSel < (int)op.steps.size() && op.steps[A.flowSel].doc == docKey) selLine = op.steps[A.flowSel].line;
    }
    G.push(body);
    G.fill(RC(body.left, body.top, body.left + gutter - 6, body.bottom), T.bg2, 0.6f);
    int first = std::max(0, (int)(e.sy / g_lh)), last = std::min(nLines - 1, (int)((e.sy + RHt(g_text)) / g_lh) + 1);
    int caretLine, caretCol; posToLc(*t, e.caret, caretLine, caretCol);
    size_t sa = e.anchor == std::wstring::npos ? e.caret : std::min(e.anchor, e.caret), sb = e.anchor == std::wstring::npos ? e.caret : std::max(e.anchor, e.caret);
    bool inBlock = false;
    for (int i = 0; i < first; i++) { size_t a = ls[i], b = i + 1 < nLines ? ls[i + 1] - 1 : t->size(); std::wstring s = t->substr(a, b - a); size_t q = 0; while (true) { if (inBlock) { size_t e2 = s.find(L"*/", q); if (e2 == std::wstring::npos) break; inBlock = false; q = e2 + 2; } else { size_t c1 = s.find(L"/*", q), c2 = s.find(L"//", q); if (c1 == std::wstring::npos || (c2 != std::wstring::npos && c2 < c1)) break; inBlock = true; q = c1 + 2; } } }
    for (int i = first; i <= last; i++) {
        float y = g_text.top + i * g_lh - e.sy;
        size_t a = ls[i], b = i + 1 < nLines ? ls[i + 1] - 1 : t->size();
        std::wstring s = t->substr(a, b - a);
        int ln = i + 1;
        auto lr = RC(body.left + gutter - 6, y, body.right, y + g_lh);
        if (ln == selLine) G.fill(lr, T.accent, 0.22f);
        else if (ln == errLine) G.fill(lr, T.danger, 0.13f);
        else if (ln == nextLine) G.fill(lr, T.ok, 0.10f);
        else if (flowLines.count(ln)) G.fill(lr, T.accent, 0.07f);
        else if (i == caretLine && A.focus == L"editor") G.fill(lr, T.raised, 0.6f);
        // selección
        if (sa != sb && sb > a && sa <= b) {
            size_t x0 = std::max(sa, a) - a, x1 = std::min(sb, b) - a;
            G.fill(RW(g_text.left + x0 * g_cw - e.sx, y, std::max(4.f, (x1 - x0) * g_cw + (sb > b ? g_cw * 0.5f : 0)), g_lh), T.accent, 0.25f);
        }
        // número y marcas
        G.text(std::to_wstring(ln), RC(body.left + 4, y, body.left + gutter - 14, y + g_lh), F_CODE, ln == caretLine + 1 ? T.text : T.faint, 1, AL_RIGHT);
        auto st = stmt.find(ln);
        if (ln == nextLine) G.icon(IC_PLAY, RW(body.left + gutter - 16, y, 12, g_lh), T.ok, 1, F_ICON_S);
        else if (st != stmt.end()) G.circle(body.left + gutter - 10, y + g_lh / 2, 3.2f, st->second == L"ok" ? T.ok : st->second == L"error" ? T.danger : T.warn);
        auto dg = diag.find(ln);
        if (dg != diag.end()) {
            u32 c = dg->second.first >= 3 ? T.danger : dg->second.first == 2 ? T.warn : T.link;
            G.fill(RW(body.left, y + 2, 3, g_lh - 4), c);
            // subrayado ondulado bajo el texto no blanco
            size_t f = 0; while (f < s.size() && s[f] == L' ') f++;
            float x0 = g_text.left + f * g_cw - e.sx, x1 = g_text.left + std::max(f + 1, s.size()) * g_cw - e.sx;
            for (float x = x0; x < x1; x += 4) G.line(x, y + g_lh - 2, x + 2, y + g_lh - 4, c, 0.9f, 1), G.line(x + 2, y + g_lh - 4, x + 4, y + g_lh - 2, c, 0.9f, 1);
            HitAt(RW(body.left, y, gutter - 6, g_lh), L"ed:diag:" + std::to_wstring(ln), nullptr, dg->second.second, 0);
            if (Hovered(L"ed:txt") && A.my >= y && A.my < y + g_lh) A.tipText = dg->second.second;
        }
        if (!s.empty()) {
            auto l = lineLayout(s, inBlock, di, 20000, g_lh);
            if (l) { G.push(g_text); G.rt->DrawTextLayout(D2D1::Point2F(g_text.left - e.sx, y), l, brush(T.text), D2D1_DRAW_TEXT_OPTIONS_NONE); G.pop(); }
        } else { bool tmp = inBlock; tokenize(s, tmp, di); inBlock = tmp; }
    }
    // cursor
    if (A.focus == L"editor" && fmod(A.now(), 1.0) < 0.6) {
        float cx = g_text.left + caretCol * g_cw - e.sx, cy = g_text.top + caretLine * g_lh - e.sy;
        G.line(cx, cy + 2, cx, cy + g_lh - 2, T.accent, 1, 2);
    }
    // interacción con el texto
    {
        std::wstring docId = A.curDoc;
        Hit& h = HitAt(RC(body.left + gutter - 6, body.top, body.right - 10, body.bottom), L"ed:txt", [docId] {
            std::wstring* tt = DocText(docId); if (!tt) return;
            auto& ee = A.ed[docId]; size_t pos = posAt(*tt, A.mx, A.my);
            if (GetKeyState(VK_SHIFT) < 0) { if (ee.anchor == std::wstring::npos) ee.anchor = ee.caret; } else ee.anchor = pos;
            ee.caret = pos; A.focus = L"editor"; A.acOpen = false;
        }, L"", 3);
        h.drag = [docId](float, float) { std::wstring* tt = DocText(docId); if (!tt) return; auto& ee = A.ed[docId]; if (ee.anchor == std::wstring::npos) ee.anchor = ee.caret; ee.caret = posAt(*tt, A.mx, A.my);
            if (A.my > g_text.bottom - 10) ee.sy += g_lh * 0.5f; if (A.my < g_text.top + 10) ee.sy = std::max(0.f, ee.sy - g_lh * 0.5f); };
        h.dbl = [docId] { std::wstring* tt = DocText(docId); if (!tt) return; auto& ee = A.ed[docId]; size_t p0 = posAt(*tt, A.mx, A.my), a = p0, b = p0;
            while (a && (iswalnum((*tt)[a - 1]) || (*tt)[a - 1] == L'_')) a--; while (b < tt->size() && (iswalnum((*tt)[b]) || (*tt)[b] == L'_')) b++; ee.anchor = a; ee.caret = b; };
        h.wheel = [docId](float d) { auto& ee = A.ed[docId]; if (GetKeyState(VK_SHIFT) < 0) ee.sx = std::max(0.f, ee.sx - d * 60); else ee.sy = std::max(0.f, ee.sy - d * g_lh * 3); };
        h.drop = [docId](const std::wstring& snip) {
            int idx = _wtoi(snip.c_str()); auto& sn = Snippets(); if (idx < 0 || idx >= (int)sn.size()) return;
            std::wstring* tt = DocText(docId); if (!tt) return; auto& ee = A.ed[docId];
            ee.caret = posAt(*tt, A.mx, A.my); A.curDoc = docId; EditorInsert(sn[idx].code, true);
            ToastMsg(L"Fragmento insertado: " + sn[idx].title);
        };
        h.rclick = [docId] {
            A.ctx.clear();
            A.ctx.push_back({ L"Cortar (Ctrl+X)", IC_COPY, [] { EditorCopy(true); } });
            A.ctx.push_back({ L"Copiar (Ctrl+C)", IC_COPY, [] { EditorCopy(false); } });
            A.ctx.push_back({ L"Pegar (Ctrl+V)", IC_PAGE, [] { EditorPaste(); } });
            A.ctx.push_back({ L"Seleccionar todo (Ctrl+A)", IC_LIST, [] { EditorSelectAll(); } });
            A.ctx.push_back({ L"Deshacer (Ctrl+Z)", IC_UNDO, [] { EditorUndo(false); } });
            A.ctx.push_back({ L"Rehacer (Ctrl+Y)", IC_REFRESH, [] { EditorUndo(true); } });
            A.ctx.push_back({ L"Reformatear sangría", IC_LAYOUT, [] { extern void EditorReindent(); EditorReindent(); } });
            A.ctx.push_back({ L"Autocompletar (Ctrl+Espacio)", IC_MAGIC, [] { A.focus = L"editor"; updateAutocomplete(true); } });
            A.ctx.push_back({ L"Comentar / descomentar línea (Ctrl+/)", IC_CODE, [] { A.focus = L"editor"; EditorKey(VK_OEM_2); } });
            A.modal = Modal::Context;
        };
    }
    Scrollbar(RC(body.right - 12, body.top, body.right, body.bottom), L"ed:sb", e.sy, contentH, RHt(g_text));
    G.pop();
    // autocompletado
    float cx = g_text.left + caretCol * g_cw - e.sx, cy = g_text.top + (caretLine + 1) * g_lh - e.sy;
    if (A.acOpen && A.focus == L"editor" && !A.acItems.empty()) {
        float w = 0; for (auto& it : A.acItems) w = std::max(w, G.measure(it.first, F_CODE) + G.measure(it.second, F_SANS_S) + 40);
        w = std::min(w, 520.f); float h = A.acItems.size() * 24.f + 8;
        float x = std::min(cx - 8, r.right - w - 8), y = cy + 2; if (y + h > r.bottom) y = cy - g_lh - h - 2;
        auto pr = RW(x, y, w, h);
        G.rfill(RW(x + 3, y + 4, w, h), 8, T.shadow, 0.4f); G.rfill(pr, 8, T.raised); G.rstroke(pr, 8, T.accent, 0.5f);
        for (int i = 0; i < (int)A.acItems.size(); i++) {
            auto rr = RW(x + 4, y + 4 + i * 24.f, w - 8, 24); std::wstring id = L"ac:" + std::to_wstring(i);
            if (i == A.acSel || Hovered(id)) G.rfill(rr, 5, T.accent, i == A.acSel ? 0.22f : 0.1f);
            G.text(A.acItems[i].first, RC(rr.left + 8, rr.top, rr.right - 8, rr.bottom), F_CODE, T.textHi);
            G.text(A.acItems[i].second, RC(rr.left + 8, rr.top, rr.right - 8, rr.bottom), F_SANS_S, T.dim, 1, AL_RIGHT);
            HitAt(rr, id, [i] { A.acSel = i; acceptAutocomplete(); A.focus = L"editor"; });
        }
    }
    // ayuda de parámetros con sugerencias
    std::wstring fn; int param; size_t argStart;
    if (A.focus == L"editor" && !A.acOpen && callContext(*t, e.caret, fn, param, argStart)) {
        if (const ApiSig* s = FindSig(fn)) {
            std::wstring sig = s->ret + L" " + s->name + L"(";
            float x0 = 0; std::wstring cur;
            for (size_t i = 0; i < s->params.size(); i++) { if (i) sig += L", "; std::wstring ps = s->params[i].first + (s->params[i].second.empty() ? L"" : L" " + s->params[i].second); if ((int)i == param) cur = ps; sig += ps; }
            sig += L")"; (void)x0;
            std::vector<std::wstring> sug; if (param < (int)s->sugg.size()) sug = s->sugg[param];
            float w = std::min(RWd(r) - 20, std::max(G.measure(sig, F_MONO_S) + 24, 360.f));
            float h = 26 + 18 + (sug.empty() ? 0 : 30);
            float x = clampv(cx - 40, r.left + 8, r.right - w - 8), y = cy - g_lh - h - 4; if (y < body.top) y = cy + 4;
            auto pr = RW(x, y, w, h);
            G.rfill(RW(x + 3, y + 4, w, h), 8, T.shadow, 0.35f); G.rfill(pr, 8, T.raised); G.rstroke(pr, 8, T.border);
            G.text(sig, RC(x + 10, y + 4, x + w - 8, y + 24), F_MONO_S, T.dim);
            G.text((cur.empty() ? L"" : L"▸ " + cur + L" — ") + s->desc, RC(x + 10, y + 24, x + w - 8, y + 42), F_SANS_S, T.textHi);
            if (!sug.empty()) {
                float sx = x + 10;
                for (size_t i = 0; i < sug.size(); i++) {
                    std::wstring val = sug[i]; size_t as = argStart;
                    float cw = Chip(sx, y + h - 27, L"sg:" + std::to_wstring(i), val, T.accent, false, [val, as] {
                        std::wstring* tt = DocText(A.curDoc); if (!tt) return; auto& ee = A.ed[A.curDoc]; snapshot(ee, *tt, true);
                        size_t a = as; while (a < tt->size() && (*tt)[a] == L' ') a++;
                        size_t b = a; int dep = 0; while (b < tt->size()) { wchar_t c2 = (*tt)[b]; if (c2 == L'(') dep++; else if (c2 == L')') { if (dep == 0) break; dep--; } else if (c2 == L',' && dep == 0) break; b++; }
                        while (b > a && (*tt)[b - 1] == L' ') b--;
                        std::wstring ins = (as > 0 && (*tt)[as - 1] == L',' && (a == as) ? L" " : L"") + val;
                        tt->replace(a, b - a, ins); ee.caret = a + ins.size(); ee.anchor = std::wstring::npos; changed(); A.focus = L"editor";
                    }, L"Insertar «" + val + L"» como " + (param < (int)s->params.size() ? s->params[param].second : std::wstring(L"argumento")));
                    sx += cw + 6; if (sx > x + w - 60) break;
                }
            }
        }
    }
}

// Reformatear la sangría según las llaves (estilo K&R de las plantillas: 4 espacios, case al nivel del switch)
void EditorReindent() {
    std::wstring* t = DocText(A.curDoc); if (!t) return;
    auto& e = A.ed[A.curDoc]; snapshot(e, *t, true);
    auto lines = df::splitw(*t, L'\n');
    std::wstring out; int depth = 0; bool inBlock = false; int caretLine, caretCol; posToLc(*t, e.caret, caretLine, caretCol);
    for (size_t i = 0; i < lines.size(); i++) {
        std::wstring l = lines[i]; size_t f = 0; while (f < l.size() && (l[f] == L' ' || l[f] == L'\t')) f++;
        std::wstring body = l.substr(f);
        int ind = depth;
        if (inBlock) ind = -1;
        else if (!body.empty() && body[0] == L'#') ind = 0;
        else {
            if (!body.empty() && body[0] == L'}') ind = depth - 1;
            if (df::startsw(body, L"case ") || df::startsw(body, L"default:") || df::startsw(body, L"default :")) ind = depth - 1;
        }
        if (ind >= 0) l = std::wstring((size_t)std::max(0, ind) * 4, L' ') + body;
        out += l; if (i + 1 < lines.size()) out += L'\n';
        // contar llaves fuera de cadenas y comentarios
        bool str = false; wchar_t q = 0;
        for (size_t k = 0; k < body.size(); k++) {
            wchar_t c = body[k];
            if (inBlock) { if (c == L'*' && k + 1 < body.size() && body[k + 1] == L'/') { inBlock = false; k++; } continue; }
            if (str) { if (c == L'\\') k++; else if (c == q) str = false; continue; }
            if (c == L'"' || c == L'\'') { str = true; q = c; continue; }
            if (c == L'/' && k + 1 < body.size() && body[k + 1] == L'/') break;
            if (c == L'/' && k + 1 < body.size() && body[k + 1] == L'*') { inBlock = true; k++; continue; }
            if (c == L'{') depth++; else if (c == L'}') depth = std::max(0, depth - 1);
        }
    }
    *t = out; e.caret = lcToPos(*t, caretLine, 0); e.anchor = std::wstring::npos; changed();
    ToastMsg(L"Sangría reformateada");
}
