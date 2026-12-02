// DriverForge — ventana, bucle de mensajes, widgets y disposición general
#include "app.h"
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>
#include <cmath>

App A;
static const UINT WM_APP_RUN = WM_APP + 7;
static HCURSOR curArrow, curHand, curMove, curIBeam, curWE, curNS, curNo;

// ---------------------------------------------------------------- infraestructura
void UI(std::function<void()> f) { if (A.hwnd) PostMessageW(A.hwnd, WM_APP_RUN, 0, (LPARAM) new std::function<void()>(std::move(f))); }
namespace {
SRW g_bgMx; std::vector<std::function<void()>> g_bgQ; HANDLE g_bgEv = nullptr;
DWORD WINAPI bgThread(void*) {
    for (;;) {
        WaitForSingleObject(g_bgEv, INFINITE);
        for (;;) {
            std::function<void()> f;
            { Guard g(g_bgMx); if (g_bgQ.empty()) break; f = std::move(g_bgQ.front()); g_bgQ.erase(g_bgQ.begin()); }
            try { f(); } catch (...) {}
        }
        if (A.quit) break;
    }
    return 0;
}
}
void Bg(std::function<void()> f) {
    if (!g_bgEv) { g_bgEv = CreateEventW(nullptr, FALSE, FALSE, nullptr); CloseHandle(CreateThread(nullptr, 8 << 20, bgThread, nullptr, 0, nullptr)); }
    { Guard g(g_bgMx); g_bgQ.push_back(std::move(f)); }
    SetEvent(g_bgEv);
}
void Invalidate() { if (A.hwnd) InvalidateRect(A.hwnd, nullptr, FALSE); }
void ToastMsg(const std::wstring& t, u32 c, const std::wstring& path) { A.toasts.push_back({ t, path, A.now(), c ? c : T.accent }); if (A.toasts.size() > 5) A.toasts.erase(A.toasts.begin()); Invalidate(); }
void CopyText(const std::wstring& s) {
    if (!OpenClipboard(A.hwnd)) return;
    EmptyClipboard();
    std::wstring t; for (wchar_t c : s) { if (c == L'\n') t += L'\r'; t += c; }
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (t.size() + 1) * 2);
    if (h) { memcpy(GlobalLock(h), t.c_str(), (t.size() + 1) * 2); GlobalUnlock(h); SetClipboardData(CF_UNICODETEXT, h); }
    CloseClipboard();
}
std::wstring PasteText() {
    std::wstring r; if (!OpenClipboard(A.hwnd)) return r;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) { if (auto p = (const wchar_t*)GlobalLock(h)) { r = p; GlobalUnlock(h); } }
    CloseClipboard(); r.erase(std::remove(r.begin(), r.end(), L'\r'), r.end()); return r;
}
void OpenFolderSelect(const std::wstring& path) { ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"/select,\"" + path + L"\"").c_str(), nullptr, SW_SHOWNORMAL); }
std::wstring DocsDir() {
    if (!A.st.outDir.empty()) { SHCreateDirectoryExW(nullptr, A.st.outDir.c_str(), nullptr); return A.st.outDir; }
    wchar_t* p = nullptr; std::wstring base;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &p)) && p) { base = p; CoTaskMemFree(p); } else base = appDataDir();
    std::wstring d = base + L"\\DriverForge";
    SHCreateDirectoryExW(nullptr, d.c_str(), nullptr);
    return d;
}
std::wstring TemplatesDir() { return subDir(L"plantillas"); }

void Settings::load() {
    std::vector<u8> b; if (!readFileBytes(appDataDir() + L"\\settings.json", b)) return;
    JVal v; if (!jsonParse(std::string(b.begin(), b.end()), v)) return;
    dark = v.boolean(L"dark", dark); codeSize = (float)clampv(v.num(L"codeSize", codeSize), 9.0, 22.0); animSpeed = (float)clampv(v.num(L"animSpeed", animSpeed), 0.25, 4.0);
    showHeaders = v.boolean(L"showHeaders", showHeaders); showDead = v.boolean(L"showDead", showDead); showSystem = v.boolean(L"showSystem", showSystem);
    showDriverExt = v.boolean(L"showDriverExt", showDriverExt); autoFollow = v.boolean(L"autoFollow", autoFollow); addToRoot = v.boolean(L"addToRoot", addToRoot);
    sideW = (float)v.num(L"sideW", sideW); editorW = (float)v.num(L"editorW", editorW); flowW = (float)v.num(L"flowW", flowW); bottomH = (float)v.num(L"bottomH", bottomH);
    defaultPreset = v.str(L"defaultPreset", defaultPreset); toolchain = v.str(L"toolchain", toolchain); mingwDir = v.str(L"mingwDir", mingwDir); signer = v.str(L"signer", signer); outDir = v.str(L"outDir", outDir);
}
void Settings::save() {
    std::string s = "{\n";
    auto b = [&](const char* k, bool x) { s += std::string("  \"") + k + "\": " + (x ? "true" : "false") + ",\n"; };
    auto n = [&](const char* k, double x) { char t[64]; snprintf(t, 64, "%.3f", x); s += std::string("  \"") + k + "\": " + t + ",\n"; };
    auto t = [&](const char* k, const std::wstring& x) { s += std::string("  \"") + k + "\": \"" + jsonEsc(x) + "\",\n"; };
    b("dark", dark); n("codeSize", codeSize); n("animSpeed", animSpeed); b("showHeaders", showHeaders); b("showDead", showDead); b("showSystem", showSystem); b("showDriverExt", showDriverExt);
    b("autoFollow", autoFollow); b("addToRoot", addToRoot); n("sideW", sideW); n("editorW", editorW); n("flowW", flowW); n("bottomH", bottomH);
    t("defaultPreset", defaultPreset); t("toolchain", toolchain); t("mingwDir", mingwDir); t("signer", signer); t("outDir", outDir);
    s += "  \"v\": 1\n}\n";
    writeFileBytes(appDataDir() + L"\\settings.json", s.data(), s.size());
}

// ---------------------------------------------------------------- widgets
void AddHit(const Hit& h) { A.hits.push_back(h); }
Hit& HitAt(const D2D1_RECT_F& r, const std::wstring& id, std::function<void()> click, const std::wstring& tip, int cursor) {
    Hit h; h.r = r; h.id = id; h.click = std::move(click); h.tip = tip; h.cursor = cursor; A.hits.push_back(std::move(h)); return A.hits.back();
}
bool Hovered(const std::wstring& id) { return A.hoverId == id; }
bool Button(const D2D1_RECT_F& r, const std::wstring& id, const std::wstring& label, wchar_t ic, std::function<void()> click, const std::wstring& tip, int style, bool enabled, bool active) {
    bool hv = enabled && Hovered(id), pr = hv && A.down && A.pressId == id;
    u32 bg = style == 1 ? T.accent : style == 2 ? T.danger : style == 3 ? T.ok : T.raised;
    u32 fg = style == 1 ? (T.dark ? 0x1A0E02 : 0xFFFFFF) : style == 2 || style == 3 ? (T.dark ? 0x05100A : 0xFFFFFF) : (active ? T.accent : T.text);
    float a = !enabled ? 0.35f : pr ? 0.8f : hv ? 1.f : (style ? 0.92f : 0.85f);
    G.rfill(r, 6, style ? bg : (active ? T.sel : bg), a);
    G.rstroke(r, 6, active ? T.accent : hv ? T.borderHi : T.border, style ? 0.f : 1.f);
    float tw = label.empty() ? 0 : G.measure(label, F_SANS_B);
    float total = (ic ? 16 : 0) + (ic && !label.empty() ? 6 : 0) + tw;
    float x = r.left + std::max(6.f, (RWd(r) - total) / 2);
    if (ic) { G.icon(ic, RW(x, r.top, 16, RHt(r)), fg, enabled ? 1 : 0.5f); x += 22; }
    if (!label.empty()) G.text(label, RC(x, r.top, r.right - 4, r.bottom), F_SANS_B, fg, enabled ? 1 : 0.5f);
    if (enabled) HitAt(r, id, click, tip);
    else if (!tip.empty()) HitAt(r, id, nullptr, tip, 0);
    return hv;
}
void IconButton(const D2D1_RECT_F& r, const std::wstring& id, wchar_t ic, std::function<void()> click, const std::wstring& tip, bool active, u32 color, bool enabled) {
    bool hv = enabled && Hovered(id);
    if (hv || active) G.rfill(r, 6, active ? T.sel : T.raised, 1);
    G.icon(ic, r, color ? color : active ? T.accent : hv ? T.textHi : T.dim, enabled ? 1.f : 0.35f);
    HitAt(r, id, enabled ? click : nullptr, tip, enabled ? 1 : 0);
}
float Chip(float x, float y, const std::wstring& id, const std::wstring& label, u32 c, bool active, std::function<void()> click, const std::wstring& tip) {
    float w = G.measure(label, F_SANS_S) + 18; auto r = RW(x, y, w, 22);
    bool hv = Hovered(id);
    G.rfill(r, 11, c, active ? 0.28f : hv ? 0.14f : 0.07f);
    G.rstroke(r, 11, c, active ? 0.9f : 0.35f);
    G.text(label, RC(r.left + 9, r.top, r.right - 4, r.bottom), F_SANS_S, active ? Mix(c, T.textHi, T.dark ? 0.35f : 0) : Mix(c, T.text, 0.4f));
    HitAt(r, id, click, tip);
    return w;
}
void Pill(const D2D1_RECT_F& r, const std::wstring& t, u32 c, bool filled) {
    G.rfill(r, RHt(r) / 2, c, filled ? 0.9f : 0.16f);
    if (!filled) G.rstroke(r, RHt(r) / 2, c, 0.55f);
    G.text(t, r, F_SANS_S, filled ? (T.dark ? 0x05100A : 0xFFFFFF) : Mix(c, T.textHi, T.dark ? 0.25f : 0), 1, AL_CENTER);
}
void Input(const D2D1_RECT_F& r, const std::wstring& id, std::wstring& text, const std::wstring& ph, wchar_t ic, bool multi) {
    bool f = A.focus == id, hv = Hovered(id);
    G.rfill(r, 7, T.bg2, 1);
    G.rstroke(r, 7, f ? T.accent : hv ? T.borderHi : T.border, 1, f ? 1.5f : 1.f);
    float x = r.left + 10;
    if (ic) { G.icon(ic, RW(r.left + 6, r.top, 20, multi ? 28 : RHt(r)), f ? T.accent : T.dim); x = r.left + 30; }
    auto tr = multi ? RC(x, r.top + 6, r.right - 8, r.bottom - 6) : RC(x, r.top, r.right - 8, r.bottom);
    if (text.empty()) G.text(ph, tr, multi ? F_WRAP : F_SANS, T.faint, f ? 0.6f : 1, AL_LEFT, !multi);
    if (!text.empty() || f) {
        Font fnt = multi ? F_WRAP : F_SANS;
        size_t c = std::min(A.caret[id], text.size());
        auto l = G.layout(text, fnt, RWd(tr), RHt(tr));
        if (l) { l->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING); l->SetParagraphAlignment(multi ? DWRITE_PARAGRAPH_ALIGNMENT_NEAR : DWRITE_PARAGRAPH_ALIGNMENT_CENTER); }
        if (f && A.selAnchor != std::wstring::npos && A.selAnchor != c && l) {
            UINT32 a = (UINT32)std::min(A.selAnchor, c), b = (UINT32)std::min(std::max(A.selAnchor, c), text.size());
            UINT32 cnt = 0; l->HitTestTextRange(a, b - a, 0, 0, nullptr, 0, &cnt);
            std::vector<DWRITE_HIT_TEST_METRICS> ms(cnt + 1);
            if (cnt && SUCCEEDED(l->HitTestTextRange(a, b - a, 0, 0, ms.data(), cnt, &cnt)))
                for (UINT32 i = 0; i < cnt; i++) G.fill(RW(tr.left + ms[i].left, tr.top + ms[i].top, ms[i].width, ms[i].height), T.accent, 0.28f);
        }
        G.text(text, tr, fnt, T.textHi, 1, AL_LEFT, !multi);
        if (f && fmod(A.now(), 1.0) < 0.6 && l) {
            DWRITE_HIT_TEST_METRICS m{}; float px = 0, py = 0;
            l->HitTestTextPosition((UINT32)c, FALSE, &px, &py, &m);
            float h = m.height ? m.height : 16;
            G.line(tr.left + px, tr.top + py, tr.left + px, tr.top + py + h, T.accent, 1, 1.5f);
        }
    }
    HitAt(r, id, [id, &text, tr, multi] {
        bool was = A.focus == id;
        A.focus = id; A.selAnchor = std::wstring::npos;
        auto l = G.layout(text, multi ? F_WRAP : F_SANS, RWd(tr), RHt(tr));
        BOOL trail = FALSE, inside = FALSE; DWRITE_HIT_TEST_METRICS m{};
        if (l && !text.empty() && SUCCEEDED(l->HitTestPoint(A.mx - tr.left, A.my - tr.top, &trail, &inside, &m))) A.caret[id] = std::min<size_t>(m.textPosition + (trail ? 1 : 0), text.size());
        else if (!was) A.caret[id] = text.size();
    }, L"", 3);
}
void Tabs(const D2D1_RECT_F& r, const std::wstring& id, const std::vector<std::wstring>& items, int& sel, std::function<void(int)> onSel) {
    float x = r.left;
    for (int i = 0; i < (int)items.size(); i++) {
        float w = G.measure(items[i], F_SANS_B) + 24;
        auto rr = RC(x, r.top, x + w, r.bottom);
        std::wstring hid = id + fmt(L":%d", i);
        bool hv = Hovered(hid);
        G.text(items[i], rr, F_SANS_B, sel == i ? T.textHi : hv ? T.text : T.dim, 1, AL_CENTER);
        if (sel == i) G.fill(RC(rr.left + 8, rr.bottom - 2, rr.right - 8, rr.bottom), T.accent);
        int* ps = &sel;
        HitAt(rr, hid, [ps, i, onSel] { *ps = i; if (onSel) onSel(i); });
        x += w;
    }
}
void Toggle(const D2D1_RECT_F& r, const std::wstring& id, const std::wstring& label, bool& v, std::function<void()> changed) {
    auto sw = RW(r.left, r.top + (RHt(r) - 18) / 2, 34, 18);
    G.rfill(sw, 9, v ? T.accent : T.raised, v ? 0.9f : 1); G.rstroke(sw, 9, v ? T.accent : T.borderHi, 1);
    G.circle(v ? sw.right - 9 : sw.left + 9, sw.top + 9, 6, v ? (T.dark ? 0x1A0E02 : 0xFFFFFF) : T.dim);
    G.text(label, RC(sw.right + 8, r.top, r.right, r.bottom), F_SANS, T.text);
    bool* pv = &v;
    HitAt(r, id, [pv, changed] { *pv = !*pv; if (changed) changed(); });
}
void Scrollbar(const D2D1_RECT_F& r, const std::wstring& id, float& scroll, float content, float viewH) {
    if (content <= viewH + 1) { scroll = 0; return; }
    scroll = clampv(scroll, 0.f, content - viewH);
    float th = std::max(28.f, RHt(r) * viewH / content), ty = r.top + (RHt(r) - th) * (scroll / (content - viewH));
    bool hv = Hovered(id) || (A.dragging && A.pressId == id);
    G.rfill(RC(r.right - 7, ty, r.right - 2, ty + th), 3, hv ? T.accent : T.borderHi, hv ? 0.8f : 0.7f);
    float* ps = &scroll; float range = content - viewH, track = RHt(r) - th;
    Hit& h = HitAt(RC(r.right - 10, r.top, r.right, r.bottom), id, nullptr, L"", 0);
    h.drag = [ps, range, track](float, float dy) { *ps = clampv(*ps + dy * range / std::max(1.f, track), 0.f, range); };
}
void EmptyState(const D2D1_RECT_F& r, wchar_t ic, const std::wstring& title, const std::wstring& body) {
    float cy = r.top + RHt(r) * 0.34f;
    G.circle((r.left + r.right) / 2, cy, 44, T.accent, 0.06f);
    G.circle((r.left + r.right) / 2, cy, 44, T.accent, 0.25f, false, 1);
    G.icon(ic, RC(r.left, cy - 30, r.right, cy + 30), T.accent, 0.9f, F_ICON_L);
    G.text(title, RC(r.left + 20, cy + 56, r.right - 20, cy + 84), F_H1, T.textHi, 1, AL_CENTER);
    auto br = RC(r.left + std::max(20.f, RWd(r) / 2 - 280), cy + 90, r.right - std::max(20.f, RWd(r) / 2 - 280), r.bottom - 10);
    auto l = G.layout(body, F_WRAP, RWd(br), RHt(br));
    if (l) { l->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER); G.br->SetColor(Col(T.dim)); G.rt->DrawTextLayout(D2D1::Point2F(br.left, br.top), l, G.br); }
}
void ShowMessage(const std::wstring& title, const std::wstring& msg) { A.messageTitle = title; A.message = msg; A.modal = Modal::Message; Invalidate(); }
void Confirm(const std::wstring& text, std::function<void()> ok) { A.confirmText = text; A.confirmOk = std::move(ok); A.modal = Modal::Confirm; Invalidate(); }

// ---------------------------------------------------------------- barra superior y estado
static void topButton(float& x, float y, const std::wstring& id, const std::wstring& label, wchar_t ic, std::function<void()> f, const std::wstring& tip, int style = 0, bool en = true, bool act = false) {
    float w = (label.empty() ? 30 : G.measure(label, F_SANS_B) + (ic ? 40 : 24));
    Button(RW(x, y, w, 30), id, label, ic, f, tip, style, en, act); x += w + 6;
}
static void sep(float& x, const D2D1_RECT_F& r) { G.line(x + 2, r.top + 14, x + 2, r.bottom - 14, T.border); x += 10; }
static void drawTopBar(const D2D1_RECT_F& r) {
    G.fill(r, T.bg2); G.line(r.left, r.bottom - 0.5f, r.right, r.bottom - 0.5f, T.border);
    // logo
    float x = r.left + 14;
    G.rfill(RW(x, r.top + 11, 30, 30), 8, T.accent, 0.16f); G.rstroke(RW(x, r.top + 11, 30, 30), 8, T.accent, 0.7f);
    G.icon(IC_BUILD, RW(x, r.top + 11, 30, 30), T.accent);
    x += 40;
    G.text(L"DriverForge", RW(x, r.top + 6, 140, 22), F_TITLE, T.textHi);
    G.text(A.sc.name + (A.sc.file.empty() ? L"" : L"  ·  " + baseName(A.sc.file)), RW(x, r.top + 26, 260, 18), F_SANS_S, T.dim);
    HitAt(RW(x, r.top + 4, 260, 44), L"top:name", [] { A.modal = Modal::NewItem; A.ni.kind = 3; A.ni.name = A.sc.name; A.focus = L"ni:name"; A.caret[L"ni:name"] = A.ni.name.size(); }, L"Escenario actual (clic para renombrar)");
    x += 270;
    float y = r.top + 11;
    bool bsod = A.w.bsod.active;
    int pi = A.runProc;
    auto procs = [&] { std::vector<int> v; for (size_t i = 0; i < A.sc.procs.size(); i++) v.push_back((int)i); return v; }();
    df::Proc* rp = (pi >= 0 && pi < (int)A.sc.procs.size()) ? DocProc(L"proc:" + std::to_wstring(pi)) : nullptr;
    bool canStep = rp && !bsod && !rp->finished && !rp->crashed && !rp->hung;
    topButton(x, y, L"top:step", L"Ejecutar", IC_PLAY, [] { ActStep(); }, L"Ejecuta la SIGUIENTE sentencia del proceso seleccionado y muestra el flujo completo (F10)", 1, canStep);
    if (A.autoRun) topButton(x, y, L"top:pause", L"Pausa", IC_PAUSE, [] { A.autoRun = false; }, L"Detener la ejecución automática");
    else topButton(x, y, L"top:all", L"Todo", IC_RUNALL, [] { ActRunAll(); }, L"Ejecuta todas las sentencias que quedan, una tras otra, con animación (F5)", 0, canStep);
    topButton(x, y, L"top:reset", L"", IC_RESET, [] { ActResetAll(); }, L"Reiniciar la simulación (como reiniciar Windows): se descargan los drivers y los procesos vuelven a empezar (Ctrl+R)");
    // selector de proceso
    {
        std::wstring lbl = rp ? rp->name + (rp->finished ? L" ✓" : rp->crashed ? L" ✗" : rp->hung ? L" ⏸" : L" · línea " + std::to_wstring(rp->pc < rp->unit->scriptLines.size() ? rp->unit->scriptLines[rp->pc] : 0)) : L"(sin procesos)";
        float w = std::min(240.f, G.measure(lbl, F_SANS_S) + 40);
        auto rr = RW(x, y, w, 30); bool hv = Hovered(L"top:proc");
        G.rfill(rr, 6, T.raised, hv ? 1 : 0.85f); G.rstroke(rr, 6, hv ? T.borderHi : T.border);
        G.icon(IC_PROC, RW(x + 6, y, 18, 30), T.dim, 1, F_ICON_S); G.text(lbl, RC(x + 26, y, x + w - 18, y + 30), F_SANS_S, T.text); G.icon(IC_DOWN, RW(x + w - 18, y, 14, 30), T.dim, 1, F_ICON_S);
        HitAt(rr, L"top:proc", [] {
            A.ctx.clear(); A.ctxX = A.mx; A.ctxY = A.my + 16;
            for (size_t i = 0; i < A.sc.procs.size(); i++) A.ctx.push_back({ A.sc.procs[i].name, IC_PROC, [i] { A.runProc = (int)i; SelectDoc(L"proc:" + std::to_wstring(i)); } });
            A.modal = Modal::Context;
        }, L"Proceso cuyo script ejecuta el botón ▶");
        x += w + 6;
    }
    sep(x, r);
    int di = -1; if (DocIsDriver(A.curDoc)) di = _wtoi(A.curDoc.c_str() + 4); else if (!A.sc.drivers.empty()) di = 0;
    df::Drv* d = di >= 0 ? DocDriver(L"drv:" + std::to_wstring(di)) : nullptr;
    std::wstring dn = di >= 0 && di < (int)A.sc.drivers.size() ? A.sc.drivers[di].name : L"";
    topButton(x, y, L"top:load", L"Cargar " + dn + L" (sc start, simulado)", IC_PLAY, [di] { ActLoadDriver(di); }, L"Carga el driver en el kernel simulado: crea el DRIVER_OBJECT y ejecuta DriverEntry", 0, d && !d->loaded && !bsod);
    topButton(x, y, L"top:unload", L"sc stop", IC_STOP, [di] { ActUnloadDriver(di); }, L"Descarga el driver: llama a DriverUnload y comprueba fugas", 0, d && d->loaded && !bsod);
    sep(x, r);
    topButton(x, y, L"top:build", L"Compilar .sys real (no lo carga)", IC_CERT, [di] { ActBuild(di); }, L"Compila DE VERDAD el driver (" + dn + L".sys) con WDK/MSVC o MinGW-w64 y lo firma con un certificado de pruebas. Genera install.cmd / uninstall.cmd.", 0, di >= 0 && !A.building);
    float rx = r.right - 10;
    auto rb = [&](wchar_t ic, const std::wstring& id, std::function<void()> f, const std::wstring& tip, bool act = false) { rx -= 32; IconButton(RW(rx, y, 30, 30), id, ic, f, tip, act); };
    rb(T.dark ? IC_SUN : IC_MOON, L"top:theme", [] { A.st.dark = !A.st.dark; SetTheme(A.st.dark); A.st.save(); BOOL dk = A.st.dark; DwmSetWindowAttribute(A.hwnd, 20, &dk, sizeof(dk)); }, L"Tema claro / oscuro (Ctrl+T)");
    rb(IC_SETTINGS, L"top:settings", [] { A.modal = Modal::Settings; }, L"Ajustes");
    rb(IC_HELP, L"top:help", [] { A.modal = Modal::Help; }, L"Ayuda y atajos (F1)");
    rb(IC_PDF, L"top:pdf", [] { ActPdf(); }, L"Descargar un PDF explicativo del escenario (código, flujos, objetos, namespace y problemas)");
    rb(IC_SAVE, L"top:save", [] { ScenarioSaveDialog(false); }, L"Guardar escenario (Ctrl+S)");
    rb(IC_OPEN, L"top:open", [] { ScenarioOpenDialog(); }, L"Abrir escenario (.dfs) (Ctrl+O)");
    rb(IC_TEMPLATE, L"top:tpl", [] { A.modal = Modal::Templates; }, L"Plantillas de escenarios (Ctrl+N)");
}
static void drawStatus(const D2D1_RECT_F& r) {
    G.fill(r, T.bg2); G.line(r.left, r.top + 0.5f, r.right, r.top + 0.5f, T.border);
    float x = r.left + 12;
    auto item = [&](const std::wstring& t, u32 c, const std::wstring& tip = L"") { float w = G.measure(t, F_SANS_S) + 18; G.circle(x + 4, (r.top + r.bottom) / 2, 3, c); G.text(t, RW(x + 12, r.top, w, RHt(r)), F_SANS_S, T.dim); if (!tip.empty()) HitAt(RW(x, r.top, w + 12, RHt(r)), L"st:" + t, nullptr, tip, 0); x += w + 16; };
    if (A.w.bsod.active) item(L"PANTALLAZO AZUL " + df::hexw(A.w.bsod.code) + L" " + A.w.bsod.name, T.danger, A.w.bsod.explanation);
    int loaded = 0; for (auto& d : A.w.drvs) if (d->loaded) loaded++;
    item(fmt(L"%d/%zu drivers cargados", loaded, A.w.drvs.size()), loaded ? T.ok : T.faint);
    item(fmt(L"%zu procesos", A.sc.procs.size()), T.link);
    size_t live = 0; for (auto& o : A.w.objs) if (!o.second.dead) live++;
    item(fmt(L"%zu objetos del kernel", live), T.accent);
    item(fmt(L"%zu operaciones", A.w.ops.size()), T.dim);
    item(L"Simulación: Windows 11 23H2 x64 (estructuras ilustrativas)", T.faint, L"Los datos de la simulación son inventados pero coherentes: direcciones de pool/imagen/usuario realistas, layouts de estructuras de Windows 11 x64 y reglas reales del I/O manager, el Object Manager y el SRM.");
    G.text(std::wstring(APP_NAME) + L" " + APP_VERSION, RC(r.right - 160, r.top, r.right - 12, r.bottom), F_SANS_S, T.faint, 1, AL_RIGHT);
}
static void drawTooltip() {
    if (A.tipText.empty() || A.down || A.modal == Modal::Context) return;
    if (A.now() - A.hoverSince < 0.35) return;
    float maxw = 540, w = std::min(maxw, G.measure(A.tipText, F_WRAP, maxw) + 4);
    if (A.tipText.find(L'\n') != std::wstring::npos) w = std::min(maxw, std::max(w, 280.f));
    float h = G.measureWrapH(A.tipText, F_WRAP, w) + 16;
    float x = A.mx + 16, y = A.my + 20;
    if (x + w + 24 > A.W) x = A.W - w - 28; if (y + h > A.H - 4) y = std::max(4.f, A.my - h - 10);
    auto r = RW(x, y, w + 20, h);
    G.rfill(RW(x + 3, y + 4, w + 20, h), 8, T.shadow, T.dark ? 0.5f : 0.15f);
    G.rfill(r, 8, T.raised); G.rstroke(r, 8, T.accent, 0.5f);
    G.text(A.tipText, RC(x + 10, y + 8, x + 10 + w, y + h), F_WRAP, T.text, 1, AL_LEFT, false);
}
static void drawToasts() {
    double n = A.now(); float y = A.H - 40;
    for (int i = (int)A.toasts.size() - 1; i >= 0; i--) {
        auto& t = A.toasts[i]; double age = n - t.t;
        if (age > 6) continue;
        float a = (float)std::min(1.0, std::min(age * 6, (6 - age) * 2));
        float w = std::min(620.f, G.measure(t.text, F_SANS) + 40 + (t.path.empty() ? 0 : 120)), h = 38;
        auto r = RW(A.W - w - 18, y - h, w, h);
        G.rfill(RW(r.left + 2, r.top + 4, w, h), 9, T.shadow, 0.4f * a);
        G.rfill(r, 9, T.raised, a); G.rstroke(r, 9, t.color, 0.7f * a);
        G.fill(RW(r.left, r.top + 8, 3, h - 16), t.color, a);
        G.text(t.text, RC(r.left + 14, r.top, r.right - (t.path.empty() ? 10 : 130), r.bottom), F_SANS, T.textHi, a);
        if (!t.path.empty()) { std::wstring p = t.path; Button(RC(r.right - 122, r.top + 6, r.right - 8, r.bottom - 6), L"toast:" + fmt(L"%d", i), L"Abrir carpeta", IC_FOLDER, [p] { OpenFolderSelect(p); }); }
        y -= h + 8;
    }
}
static void splitter(const D2D1_RECT_F& r, const std::wstring& id, int cursor, std::function<void(float, float)> drag) {
    G.fill(r, Hovered(id) ? T.accent : T.border, Hovered(id) ? 0.6f : 1);
    Hit& h = HitAt(r, id, nullptr, L"", cursor); h.drag = std::move(drag); h.dragEnd = [] { A.st.save(); };
}
static void paint() {
    if (!G.EnsureTarget()) return;
    RECT rc; GetClientRect(A.hwnd, &rc);
    A.W = rc.right / G.dpiScale; A.H = rc.bottom / G.dpiScale;
    A.hits.clear();
    G.rt->BeginDraw();
    G.resetXform();
    G.rt->Clear(Col(T.bg));
    float top = 52, status = 26;
    drawTopBar(RW(0, 0, A.W, top));
    auto& s = A.st;
    s.sideW = clampv(s.sideW, 170.f, 360.f);
    s.flowW = clampv(s.flowW, 300.f, std::max(300.f, A.W * 0.4f));
    s.editorW = clampv(s.editorW, 360.f, std::max(360.f, A.W - s.sideW - s.flowW - 380));
    s.bottomH = clampv(s.bottomH, 100.f, A.H - top - status - 260);
    float midTop = top, midBot = A.H - status - s.bottomH - 4;
    auto side = RC(0, top, s.sideW, A.H - status);
    auto editor = RC(s.sideW + 4, midTop, s.sideW + 4 + s.editorW, midBot);
    auto flow = RC(A.W - s.flowW, midTop, A.W, midBot);
    auto canvas = RC(editor.right + 4, midTop, flow.left - 4, midBot);
    auto bottom = RC(s.sideW + 4, A.H - status - s.bottomH, A.W, A.H - status);
    DrawCanvas(canvas);
    DrawEditor(editor);
    DrawFlow(flow);
    DrawBottom(bottom);
    DrawSidebar(side);
    splitter(RC(s.sideW, top, s.sideW + 4, A.H - status), L"split:side", 4, [](float dx, float) { A.st.sideW += dx; });
    splitter(RC(editor.right, top, editor.right + 4, midBot), L"split:ed", 4, [](float dx, float) { A.st.editorW += dx; });
    splitter(RC(flow.left - 4, top, flow.left, midBot), L"split:flow", 4, [](float dx, float) { A.st.flowW -= dx; });
    splitter(RC(s.sideW + 4, bottom.top - 4, A.W, bottom.top), L"split:bot", 5, [](float, float dy) { A.st.bottomH -= dy; });
    drawStatus(RW(0, A.H - status, A.W, status));
    if (A.w.bsod.active && A.modal == Modal::None) DrawBsod();
    // fragmento arrastrado
    if (A.draggingSnippet && A.dragging) {
        float w = std::min(320.f, G.measure(A.dragSnippet, F_SANS_B) + 40);
        auto rr = RW(A.mx + 12, A.my + 8, w, 28); G.rfill(rr, 8, T.accent, 0.92f); G.icon(IC_CODE, RW(rr.left + 6, rr.top, 18, 28), T.dark ? 0x1A0E02 : 0xFFFFFF);
        G.text(A.dragSnippet, RC(rr.left + 28, rr.top, rr.right - 6, rr.bottom), F_SANS_B, T.dark ? 0x1A0E02 : 0xFFFFFF);
    }
    drawToasts();
    if (A.modal != Modal::None) DrawModal();
    drawTooltip();
    HRESULT hr = G.rt->EndDraw();
    if (hr == (HRESULT)D2DERR_RECREATE_TARGET) G.Discard();
}
static bool needsAnim() {
    double n = A.now();
    if (A.camAnim || A.flowAnimating || A.autoRun || !A.focus.empty() || A.building) return true;
    for (auto& t : A.toasts) if (n - t.t < 6.5) return true;
    if (!A.tipText.empty() && n - A.hoverSince < 0.6) return true;
    for (auto& b : A.boxes) if (n - b.second.bornAt < 1.2) return true;
    return false;
}

// ---------------------------------------------------------------- entrada
static bool wheelOnly(const Hit& h) { return h.wheel && !h.click && !h.drag && !h.dbl && !h.rclick && !h.drop && h.tip.empty(); }
// las zonas que solo sirven para la rueda del ratón no deben tapar a los elementos que hay debajo
static const Hit* hitAt(float x, float y) { for (int i = (int)A.hits.size() - 1; i >= 0; i--) if (InR(A.hits[i].r, x, y) && !wheelOnly(A.hits[i])) return &A.hits[i]; return nullptr; }
static void updateHover() {
    const Hit* h = hitAt(A.mx, A.my);
    std::wstring id = h ? h->id : L"";
    if (id != A.hoverId) { A.hoverId = id; A.hoverSince = A.now(); A.tipText = h ? h->tip : L""; Invalidate(); }
    else if (h && h->tip != A.tipText) A.tipText = h->tip;
    HCURSOR c = curArrow;
    if (A.draggingSnippet && A.dragging) c = (h && h->drop) ? curHand : curNo;
    else if (A.dragging) c = A.pressHit.cursor == 4 ? curWE : A.pressHit.cursor == 5 ? curNS : A.pressHit.cursor == 3 ? curIBeam : curMove;
    else if (h) c = h->cursor == 1 ? curHand : h->cursor == 2 ? curMove : h->cursor == 3 ? curIBeam : h->cursor == 4 ? curWE : h->cursor == 5 ? curNS : curArrow;
    SetCursor(c);
}
static std::wstring* focusText() {
    static std::wstring dummy;
    const std::wstring& f = A.focus;
    if (f == L"palette") return &A.paletteQ; if (f == L"snipfilter") return &A.snipFilter; if (f == L"ef") return &A.ef.text;
    if (f == L"ni:name") return &A.ni.name; if (f == L"ni:user") return &A.ni.user; if (f == L"tpl:name") return &A.tplName; if (f == L"tpl:desc") return &A.tplDesc;
    if (f == L"st:mingw") return &A.st.mingwDir; if (f == L"st:signer") return &A.st.signer; if (f == L"st:out") return &A.st.outDir; if (f == L"sc:notes") return &A.sc.notes;
    if (f == L"hdr:inline") return &A.sc.header;
    return nullptr;
}
static bool multiFocus() { return A.focus == L"sc:notes" || A.focus == L"tpl:desc"; }
static bool hasSel(size_t c) { return A.selAnchor != std::wstring::npos && A.selAnchor != c; }
static void deleteSel(std::wstring& t, size_t& c) { size_t a = std::min(A.selAnchor, c), b = std::min(std::max(A.selAnchor, c), t.size()); t.erase(a, b - a); c = a; A.selAnchor = std::wstring::npos; }
static void editKey(WPARAM k) {
    std::wstring* t = focusText(); if (!t) return;
    size_t& c = A.caret[A.focus]; c = std::min(c, t->size());
    if (A.selAnchor != std::wstring::npos) A.selAnchor = std::min(A.selAnchor, t->size());
    bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    auto move = [&](size_t nc) { if (shift) { if (A.selAnchor == std::wstring::npos) A.selAnchor = c; } else A.selAnchor = std::wstring::npos; c = nc; };
    auto wordLeft = [&] { size_t s = c; while (s && (*t)[s - 1] == L' ') s--; while (s && (*t)[s - 1] != L' ') s--; return s; };
    auto wordRight = [&] { size_t s = c; while (s < t->size() && (*t)[s] != L' ') s++; while (s < t->size() && (*t)[s] == L' ') s++; return s; };
    switch (k) {
    case VK_LEFT: move(ctrl ? wordLeft() : (hasSel(c) && !shift ? std::min(A.selAnchor, c) : (c ? c - 1 : 0))); break;
    case VK_RIGHT: move(ctrl ? wordRight() : (hasSel(c) && !shift ? std::max(A.selAnchor, c) : std::min(c + 1, t->size()))); break;
    case VK_HOME: move(0); break; case VK_END: move(t->size()); break;
    case VK_BACK: if (hasSel(c)) deleteSel(*t, c); else if (c) { size_t s = ctrl ? wordLeft() : c - 1; t->erase(s, c - s); c = s; } A.selAnchor = std::wstring::npos; break;
    case VK_DELETE: if (hasSel(c)) deleteSel(*t, c); else if (c < t->size()) { size_t e = ctrl ? wordRight() : c + 1; t->erase(c, e - c); } A.selAnchor = std::wstring::npos; break;
    case 'A': if (ctrl) { A.selAnchor = 0; c = t->size(); } break;
    case 'C': case 'X': if (ctrl && hasSel(c)) { size_t a = std::min(A.selAnchor, c), b = std::max(A.selAnchor, c); CopyText(t->substr(a, b - a)); if (k == 'X') deleteSel(*t, c); } break;
    case 'V': if (ctrl) { std::wstring p = PasteText(); if (!multiFocus()) for (auto& ch : p) if (ch == L'\n') ch = L' '; if (hasSel(c)) deleteSel(*t, c); t->insert(c, p); c += p.size(); A.selAnchor = std::wstring::npos; } break;
    }
    if (A.focus == L"palette") A.paletteSel = 0;
}
static void editChar(wchar_t ch) {
    std::wstring* t = focusText(); if (!t) return;
    if (ch == L'\r') { if (multiFocus()) ch = L'\n'; else return; }
    if (ch < 32 && ch != L'\n') return;
    if (GetKeyState(VK_CONTROL) < 0 && !(GetKeyState(VK_MENU) < 0)) return;
    size_t& c = A.caret[A.focus]; c = std::min(c, t->size());
    if (hasSel(c)) deleteSel(*t, c);
    A.selAnchor = std::wstring::npos;
    t->insert(t->begin() + c, ch); c++;
    if (A.focus == L"palette") A.paletteSel = 0;
}
void RunPaletteSelection();
static void onKey(WPARAM k) {
    bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    if (k == VK_ESCAPE) {
        if (A.acOpen) { A.acOpen = false; }
        else if (A.modal != Modal::None) { A.modal = Modal::None; if (A.focus != L"editor") A.focus.clear(); }
        else if (!A.focus.empty() && A.focus != L"editor") A.focus.clear();
        else if (A.autoRun) A.autoRun = false;
        else { A.selObj = 0; A.selField = -1; }
        Invalidate(); return;
    }
    if (A.modal == Modal::Palette) {
        if (k == VK_DOWN) { A.paletteSel++; Invalidate(); return; }
        if (k == VK_UP) { A.paletteSel = std::max(0, A.paletteSel - 1); Invalidate(); return; }
        if (k == VK_RETURN) { RunPaletteSelection(); Invalidate(); return; }
    }
    if (A.modal == Modal::Confirm && k == VK_RETURN) { auto f = A.confirmOk; A.modal = Modal::None; if (f) f(); Invalidate(); return; }
    if (A.modal == Modal::EditField && k == VK_RETURN) { extern void CommitFieldEdit(); CommitFieldEdit(); Invalidate(); return; }
    if (ctrl && k == 'K') { A.modal = Modal::Palette; A.paletteQ.clear(); A.paletteSel = 0; A.focus = L"palette"; Invalidate(); return; }
    if (k == VK_F10 || (k == VK_F11)) { ActStep(); Invalidate(); return; }
    if (k == VK_F5) { if (shift) A.autoRun = false; else ActRunAll(); Invalidate(); return; }
    if (ctrl && k == 'S') { ScenarioSaveDialog(shift); Invalidate(); return; }
    if (ctrl && k == 'O') { ScenarioOpenDialog(); Invalidate(); return; }
    if (ctrl && k == 'N') { A.modal = Modal::Templates; Invalidate(); return; }
    if (ctrl && k == 'R') { ActResetAll(); Invalidate(); return; }
    if (ctrl && k == 'T') { A.st.dark = !A.st.dark; SetTheme(A.st.dark); A.st.save(); Invalidate(); return; }
    if (ctrl && k == 'B') { int di = DocIsDriver(A.curDoc) ? _wtoi(A.curDoc.c_str() + 4) : 0; ActBuild(di); Invalidate(); return; }
    if (ctrl && k == 'P') { ActPdf(); Invalidate(); return; }
    if (A.focus == L"editor" && A.modal == Modal::None) { EditorKey(k); Invalidate(); return; }
    if (!A.focus.empty()) { editKey(k); Invalidate(); return; }
    if (A.modal != Modal::None) return;
    if (k == VK_F1) A.modal = Modal::Help;
    else if (ctrl && k == '0') FitCanvas();
    else if (k == VK_DELETE && A.selObj) { auto it = A.w.objs.find(A.selObj); if (it != A.w.objs.end()) A.boxes[BoxKey(it->second)].hidden = true; A.selObj = 0; }
    Invalidate();
}
static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE: A.hwnd = h; return 0;
    case WM_SIZE: G.Resize(LOWORD(l), HIWORD(l)); Invalidate(); return 0;
    case WM_DPICHANGED: { auto r = (RECT*)l; SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER); G.Discard(); Invalidate(); return 0; }
    case WM_GETMINMAXINFO: { auto mi = (MINMAXINFO*)l; mi->ptMinTrackSize = { 1280, 760 }; return 0; }
    case WM_PAINT: {
        PAINTSTRUCT ps; BeginPaint(h, &ps);
        try { paint(); } catch (std::exception& e) { static int n = 0; if (n++ < 3) ToastMsg(L"Error interno al dibujar: " + a2w(e.what()), T.danger); if (G.rt) { G.rt->EndDraw(); } }
        EndPaint(h, &ps); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_TIMER: {
        if (A.camAnim) {
            float k = 0.22f; A.camX += (A.tCamX - A.camX) * k; A.camY += (A.tCamY - A.camY) * k; A.zoom += (A.tZoom - A.zoom) * k;
            if (fabsf(A.tCamX - A.camX) < 0.5f && fabsf(A.tCamY - A.camY) < 0.5f && fabsf(A.tZoom - A.zoom) < 0.002f) { A.camX = A.tCamX; A.camY = A.tCamY; A.zoom = A.tZoom; A.camAnim = false; }
        }
        if (A.flowAnimating && (A.flowOp < 0 || A.flowOp >= (int)A.w.ops.size())) A.flowAnimating = false;
        if (A.flowAnimating && A.flowOp >= 0 && A.flowOp < (int)A.w.ops.size()) {
            int total = (int)A.w.ops[A.flowOp].steps.size();
            int shown = (int)((A.now() - A.flowStart) * 3.2 * A.st.animSpeed) + 1;
            A.flowStepsShown = std::min(total, shown);
            if (shown > total + 1) A.flowAnimating = false;
        }
        if (A.autoRun && !A.flowAnimating && A.now() >= A.autoNext) { ActStep(); A.autoNext = A.now() + 0.45 / A.st.animSpeed; }
        if (needsAnim()) Invalidate();
        return 0;
    }
    case WM_APP_RUN: { auto f = (std::function<void()>*)l; try { (*f)(); } catch (...) {} delete f; Invalidate(); return 0; }
    case WM_SETCURSOR: if (LOWORD(l) == HTCLIENT) { updateHover(); return TRUE; } break;
    case WM_MOUSEMOVE: {
        float x = GET_X_LPARAM(l) / G.dpiScale, y = GET_Y_LPARAM(l) / G.dpiScale;
        float dx = x - A.lastX, dy = y - A.lastY; A.mx = x; A.my = y; A.lastX = x; A.lastY = y;
        if (A.down && (A.pressHit.drag || A.draggingSnippet)) {
            if (!A.dragging && (fabsf(x - A.downX) > 3 || fabsf(y - A.downY) > 3)) A.dragging = true;
            if (A.dragging && A.pressHit.drag) A.pressHit.drag(dx, dy);
            Invalidate();
        }
        updateHover();
        TRACKMOUSEEVENT t{ sizeof(t), TME_LEAVE, h, 0 }; TrackMouseEvent(&t);
        return 0;
    }
    case WM_MOUSELEAVE: A.hoverId.clear(); A.tipText.clear(); Invalidate(); return 0;
    case WM_LBUTTONDOWN: {
        SetCapture(h);
        A.mx = A.downX = A.lastX = GET_X_LPARAM(l) / G.dpiScale; A.my = A.downY = A.lastY = GET_Y_LPARAM(l) / G.dpiScale;
        A.down = true; A.dragging = false;
        const Hit* ht = hitAt(A.mx, A.my);
        A.pressHit = ht ? *ht : Hit(); A.pressId = ht ? ht->id : L"";
        if (!ht || ht->cursor != 3) { if (!(A.modal == Modal::Palette && A.focus == L"palette")) { if (!A.focus.empty() && (!ht || ht->id != A.focus) && A.modal == Modal::None) A.focus.clear(); } }
        if (A.acOpen && (!ht || ht->id.compare(0, 3, L"ac:") != 0)) A.acOpen = false;
        if (ht && ht->click && ht->cursor == 3 && ht->drag) ht->click();   // el editor coloca el cursor al pulsar
        Invalidate(); return 0;
    }
    case WM_LBUTTONUP: {
        ReleaseCapture();
        float x = GET_X_LPARAM(l) / G.dpiScale, y = GET_Y_LPARAM(l) / G.dpiScale;
        bool wasDrag = A.dragging; Hit ph = A.pressHit;
        A.down = false; A.dragging = false;
        if (A.draggingSnippet) {
            A.draggingSnippet = false;
            if (wasDrag) { for (int i = (int)A.hits.size() - 1; i >= 0; i--) if (InR(A.hits[i].r, x, y) && A.hits[i].drop) { auto f = A.hits[i].drop; A.mx = x; A.my = y; f(A.dragSnippet); break; } }
            else if (ph.click) ph.click();
        } else if (wasDrag) { if (ph.dragEnd) ph.dragEnd(); }
        else { const Hit* ht = hitAt(x, y); if (ht && ht->id == ph.id && ph.click && !(ph.cursor == 3 && ph.drag)) ph.click(); }
        A.pressId.clear(); A.pressHit = Hit();
        Invalidate(); return 0;
    }
    case WM_LBUTTONDBLCLK: {
        const Hit* ht = hitAt(GET_X_LPARAM(l) / G.dpiScale, GET_Y_LPARAM(l) / G.dpiScale);
        if (ht && ht->dbl) { auto f = ht->dbl; f(); }
        Invalidate(); return 0;
    }
    case WM_RBUTTONUP: {
        float x = GET_X_LPARAM(l) / G.dpiScale, y = GET_Y_LPARAM(l) / G.dpiScale;
        const Hit* ht = hitAt(x, y);
        if (ht && ht->rclick) { A.ctxX = x; A.ctxY = y; auto f = ht->rclick; f(); }
        Invalidate(); return 0;
    }
    case WM_MOUSEWHEEL: {
        POINT p{ GET_X_LPARAM(l), GET_Y_LPARAM(l) }; ScreenToClient(h, &p);
        float x = p.x / G.dpiScale, y = p.y / G.dpiScale; float d = GET_WHEEL_DELTA_WPARAM(w) / 120.f;
        for (int i = (int)A.hits.size() - 1; i >= 0; i--) if (InR(A.hits[i].r, x, y) && A.hits[i].wheel) { auto f = A.hits[i].wheel; A.mx = x; A.my = y; f(d); break; }
        Invalidate(); return 0;
    }
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        if (m == WM_SYSKEYDOWN && w != VK_F10) break;
        onKey(w); return 0;
    case WM_CHAR:
        if (A.focus == L"editor" && A.modal == Modal::None) { EditorChar((wchar_t)w); Invalidate(); }
        else if (!A.focus.empty()) { editChar((wchar_t)w); Invalidate(); }
        return 0;
    case WM_CLOSE: A.quit = true; A.st.save(); DestroyWindow(h); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static LONG WINAPI crashFilter(EXCEPTION_POINTERS* ep) {
    static bool once = false; if (once) return EXCEPTION_EXECUTE_HANDLER; once = true;
    HMODULE mod = GetModuleHandleW(nullptr); u64 addr = (u64)ep->ExceptionRecord->ExceptionAddress;
    std::wstring t = L"DriverForge " + std::wstring(APP_VERSION) + L" se ha cerrado por un error interno.\r\n\r\nExcepción: " + hexs((u32)ep->ExceptionRecord->ExceptionCode) +
        L"\r\nDirección: DriverForge.exe+" + hexs((u32)(addr - (u64)mod)) + L"\r\nFecha: " + nowStr(false) + L"\r\n";
    std::wstring path = appDataDir() + L"\\crash.txt";
    writeFileUtf8(path, t, true);
    MessageBoxW(nullptr, (t + L"\r\nSe ha guardado en:\r\n" + path + L"\r\n\r\nEnvíame ese archivo para corregirlo.").c_str(), L"DriverForge", MB_ICONERROR | MB_OK);
    return EXCEPTION_EXECUTE_HANDLER;
}
int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int show) {
    SetUnhandledExceptionFilter(crashFilter);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    A.st.load();
    SetTheme(A.st.dark);
    curArrow = LoadCursor(nullptr, IDC_ARROW); curHand = LoadCursor(nullptr, IDC_HAND); curMove = LoadCursor(nullptr, IDC_SIZEALL);
    curIBeam = LoadCursor(nullptr, IDC_IBEAM); curWE = LoadCursor(nullptr, IDC_SIZEWE); curNS = LoadCursor(nullptr, IDC_SIZENS); curNo = LoadCursor(nullptr, IDC_NO);
    WNDCLASSEXW wc{ sizeof(wc) };
    wc.style = CS_DBLCLKS; wc.lpfnWndProc = WndProc; wc.hInstance = hi; wc.hCursor = curArrow;
    wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1)); wc.hIconSm = wc.hIcon; wc.lpszClassName = L"DriverForgeWnd";
    wc.hbrBackground = CreateSolidBrush(RGB(7, 9, 13));
    RegisterClassExW(&wc);
    HWND h = CreateWindowExW(0, wc.lpszClassName, (std::wstring(L"DriverForge ") + APP_VERSION).c_str(), WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1680, 1000, nullptr, nullptr, hi, nullptr);
    if (!h) return 1;
    BOOL dark = A.st.dark; DwmSetWindowAttribute(h, 20, &dark, sizeof(dark));
    G.codeSize = A.st.codeSize;
    if (!G.Init(h)) { MessageBoxW(h, L"No se pudo inicializar Direct2D/DirectWrite.", L"DriverForge", MB_ICONERROR); return 1; }
    // escenario inicial: plantilla «Hola, driver»
    std::wstring openArg, selftest; bool stBuild = false;
    {
        int argc = 0; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        for (int i = 1; argv && i < argc; i++) {
            std::wstring a = argv[i];
            if (a == L"--light") { A.st.dark = false; SetTheme(false); }
            else if (a == L"--selftest" && i + 1 < argc) selftest = argv[++i];
            else if (a == L"--build") stBuild = true;
            else if (iends(a, L".dfs")) openArg = a;
        }
        if (argv) LocalFree(argv);
    }
    if (!selftest.empty()) { extern int RunSelfTest(const std::wstring&, bool); int f = RunSelfTest(selftest, stBuild); DestroyWindow(h); return f; }
    Scenario s;
    if (!openArg.empty() && LoadScenario(openArg, s)) { A.sc = s; A.sc.file = openArg; RebuildWorld(); }
    else if (!Templates().empty()) LoadTemplate(Templates()[0]);
    ShowWindow(h, show == SW_SHOWDEFAULT || show == SW_SHOWNORMAL ? SW_SHOWMAXIMIZED : show);
    UpdateWindow(h);
    SetTimer(h, 1, 16, nullptr);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return 0;
}
