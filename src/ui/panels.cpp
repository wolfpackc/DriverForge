// DriverForge — panel lateral, flujo, panel inferior, diálogos y pantallazo azul
#include "app.h"
#include <cmath>
#include <shellapi.h>

extern std::vector<int> g_flowQueue;
void CommitFieldEdit();

static u32 layerColor(const std::wstring& l) {
    if (l == L"Usuario") return 0xA970FF; if (l == L"ntdll") return 0x8B9CB3; if (l == L"Object Manager") return 0x38BDF8; if (l == L"SRM") return 0x10B981;
    if (l == L"I/O Manager") return 0xFF8A3D; if (l == L"Driver") return 0xFF4D6D; if (l == L"Kernel") return 0xFFD84D; if (l == L"Análisis") return 0xFFB020;
    if (l == L"SCM") return 0x22D3EE; if (l == L"Compilador" || l == L"Enlazador") return 0xE879F9; if (l == L"Code Integrity") return 0x34D399; return 0x94A3B8;
}
static std::wstring presetName(const std::wstring& p) { return p == L"admin" ? L"Admin elevado" : p == L"filtered" ? L"Admin filtrado" : p == L"low" ? L"Integridad baja" : p == L"system" ? L"SYSTEM" : L"Usuario estándar"; }
static u32 presetColor(const std::wstring& p) { return p == L"admin" ? 0xFF8A3D : p == L"filtered" ? 0xFFB020 : p == L"low" ? 0x38BDF8 : p == L"system" ? 0xFF4D6D : 0xA970FF; }
static float section(float x, float y, float w, const std::wstring& t, std::function<void()> add = nullptr, const std::wstring& addTip = L"") {
    G.text(t, RW(x + 10, y, w - 40, 26), F_SANS_B, T.dim);
    if (add) IconButton(RW(x + w - 32, y + 2, 24, 22), L"sec:" + t, IC_ADD, add, addTip);
    return y + 26;
}

// ======================================================================= panel lateral
void DrawSidebar(const D2D1_RECT_F& r) {
    G.fill(r, T.bg2);
    float x = r.left, w = RWd(r), y = r.top + 6;
    y = section(x, y, w, L"DRIVERS", [] { A.modal = Modal::NewItem; A.ni = NewItemState(); A.ni.kind = 0; A.ni.name = L"MiDriver"; A.focus = L"ni:name"; A.caret[L"ni:name"] = A.ni.name.size(); A.selAnchor = 0; }, L"Añadir un driver");
    for (size_t i = 0; i < A.sc.drivers.size(); i++) {
        std::wstring id = L"drv:" + std::to_wstring(i); df::Drv* d = DocDriver(id);
        auto rr = RW(x + 6, y, w - 12, 30); bool sel = A.curDoc == id, hv = Hovered(L"sb:" + id);
        if (sel) G.rfill(rr, 6, T.sel); else if (hv) G.rfill(rr, 6, T.raised);
        G.icon(IC_DRIVER, RW(rr.left + 4, y, 22, 30), 0xFF4D6D);
        G.text(A.sc.drivers[i].name + L".sys", RC(rr.left + 30, y, rr.right - 70, y + 30), F_SANS, sel ? T.textHi : T.text);
        bool loaded = d && d->loaded;
        Pill(RW(rr.right - 64, y + 7, 60, 16), loaded ? L"cargado" : d && d->failed ? L"falló" : L"parado", loaded ? T.ok : d && d->failed ? T.danger : T.faint, loaded);
        int di = (int)i;
        Hit& h = HitAt(rr, L"sb:" + id, [id] { SelectDoc(id); }, L"Código fuente del driver (modo kernel)\nClic derecho: cargar, descargar, compilar, eliminar");
        h.rclick = [di, id] {
            A.ctx.clear();
            A.ctx.push_back({ L"sc start (cargar)", IC_PLAY, [di] { ActLoadDriver(di); } });
            A.ctx.push_back({ L"sc stop (descargar)", IC_STOP, [di] { ActUnloadDriver(di); } });
            A.ctx.push_back({ L"Compilar y firmar (.sys real)", IC_CERT, [di] { ActBuild(di); } });
            A.ctx.push_back({ L"Eliminar del escenario", IC_DELETE, [id] { Confirm(L"¿Eliminar el driver «" + DocTitle(id) + L"» del escenario? La simulación se reiniciará.", [id] { RemoveDoc(id); }); } });
            A.modal = Modal::Context;
        };
        y += 32;
    }
    y += 6;
    y = section(x, y, w, L"PROCESOS", [] { A.modal = Modal::NewItem; A.ni = NewItemState(); A.ni.kind = 1; A.ni.name = L"cliente.exe"; A.ni.preset = A.st.defaultPreset; A.focus = L"ni:name"; A.caret[L"ni:name"] = A.ni.name.size(); A.selAnchor = 0; }, L"Añadir un proceso de usuario con su propio token");
    for (size_t i = 0; i < A.sc.procs.size(); i++) {
        std::wstring id = L"proc:" + std::to_wstring(i); df::Proc* p = DocProc(id);
        auto rr = RW(x + 6, y, w - 12, 42); bool sel = A.curDoc == id, hv = Hovered(L"sb:" + id);
        if (sel) G.rfill(rr, 6, T.sel); else if (hv) G.rfill(rr, 6, T.raised);
        u32 pc = presetColor(A.sc.procs[i].preset);
        G.icon(IC_PROC, RW(rr.left + 4, y, 22, 26), pc);
        G.text(A.sc.procs[i].name, RC(rr.left + 30, y + 2, rr.right - 30, y + 22), F_SANS, sel ? T.textHi : T.text);
        std::wstring st = L"";
        if (p && p->unit) { size_t n = p->unit->script.size(); st = p->finished ? L"terminado" : p->crashed ? L"excepción" : p->hung ? L"colgado" : std::to_wstring(p->pc) + L"/" + std::to_wstring(n) + L" sentencias"; st = L"PID " + std::to_wstring(p->pid) + L" · " + st; }
        G.text(presetName(A.sc.procs[i].preset) + L" · " + st, RC(rr.left + 30, y + 21, rr.right - 6, y + 38), F_SANS_S, Mix(pc, T.dim, 0.5f));
        if ((int)i == A.runProc) G.icon(IC_PLAY, RW(rr.right - 24, y + 2, 18, 20), T.ok, 1, F_ICON_S);
        int pi = (int)i;
        Hit& h = HitAt(rr, L"sb:" + id, [id] { SelectDoc(id); }, L"Script del proceso: cada sentencia se ejecuta con ▶\nClic derecho: token, reiniciar, compilar, eliminar");
        h.rclick = [pi, id] {
            A.ctx.clear();
            A.ctx.push_back({ L"Ejecutar siguiente sentencia", IC_PLAY, [pi] { A.runProc = pi; ActStep(pi); } });
            A.ctx.push_back({ L"Cambiar token / usuario…", IC_KEY, [pi] { A.modal = Modal::Token; A.ni.kind = pi; } });
            A.ctx.push_back({ L"Reiniciar proceso", IC_RESET, [pi] { ActResetProc(pi); } });
            A.ctx.push_back({ L"Compilar como .exe real", IC_BUILD, [pi] { ActBuildClient(pi); } });
            A.ctx.push_back({ L"Eliminar del escenario", IC_DELETE, [id] { Confirm(L"¿Eliminar el proceso «" + DocTitle(id) + L"»? La simulación se reiniciará.", [id] { RemoveDoc(id); }); } });
            A.modal = Modal::Context;
        };
        y += 44;
    }
    y += 6;
    y = section(x, y, w, L"COMPARTIDO");
    {
        auto rr = RW(x + 6, y, w - 12, 28); bool sel = A.curDoc == L"hdr", hv = Hovered(L"sb:hdr");
        if (sel) G.rfill(rr, 6, T.sel); else if (hv) G.rfill(rr, 6, T.raised);
        G.icon(IC_HEADER, RW(rr.left + 4, y, 22, 28), 0x9AA8BD); G.text(L"comun.h", RC(rr.left + 30, y, rr.right - 4, y + 28), F_SANS, sel ? T.textHi : T.text);
        HitAt(rr, L"sb:hdr", [] { SelectDoc(L"hdr"); }, L"Cabecera común: los #define (IOCTL) y las estructuras que comparten driver y procesos.\nAdemás, los #define con CTL_CODE de los drivers se comparten automáticamente con los procesos.");
        y += 32;
    }
    // fragmentos
    y += 4; G.line(x + 10, y, x + w - 10, y, T.border); y += 6;
    bool kernelDoc = DocIsDriver(A.curDoc) || A.curDoc == L"hdr";
    y = section(x, y, w, kernelDoc ? L"FRAGMENTOS · DRIVER" : L"FRAGMENTOS · PROCESO");
    Input(RW(x + 8, y, w - 16, 28), L"snipfilter", A.snipFilter, L"Filtrar fragmentos…", IC_SEARCH); y += 34;
    auto list = RC(x, y, r.right, r.bottom - 4);
    G.push(list);
    float sy = y - A.snipScroll, start = sy;
    std::wstring lastGroup;
    auto& sn = Snippets();
    for (size_t i = 0; i < sn.size(); i++) {
        auto& s = sn[i];
        if (s.scope != 2 && (s.scope == 0) != kernelDoc) continue;
        if (!A.snipFilter.empty() && !icontains(s.title + L" " + s.desc + L" " + s.group, A.snipFilter)) continue;
        if (s.group != lastGroup) { G.text(s.group, RW(x + 12, sy + 4, w - 20, 20), F_SANS_S, T.faint); sy += 24; lastGroup = s.group; }
        auto rr = RW(x + 8, sy, w - 16, 26); std::wstring id = L"snip:" + std::to_wstring(i);
        bool hv = Hovered(id);
        G.rfill(rr, 6, s.full ? T.accent : T.raised, s.full ? (hv ? 0.22f : 0.12f) : (hv ? 1.f : 0.55f));
        G.icon(s.full ? IC_TEMPLATE : IC_CODE, RW(rr.left + 4, sy, 20, 26), s.full ? T.accent : T.dim, 1, F_ICON_S);
        G.text(s.title, RC(rr.left + 26, sy, rr.right - 6, sy + 26), F_SANS_S, T.text);
        size_t idx = i;
        Hit& h = HitAt(rr, id, nullptr, s.desc + L"\n\nArrástralo al editor o haz doble clic para insertarlo en la línea del cursor." + (s.full ? L"\n(plantilla completa: con doble clic reemplaza el documento)" : L"") + L"\n\n" + s.code.substr(0, 600), 1);
        h.drag = [idx](float, float) { if (!A.draggingSnippet) { A.draggingSnippet = true; A.dragSnippet = std::to_wstring(idx); } };
        h.dbl = [idx] {
            auto& s2 = Snippets()[idx];
            if (s2.full) Confirm(L"¿Reemplazar todo el documento «" + DocTitle(A.curDoc) + L"» por la plantilla «" + s2.title + L"»? (Ctrl+Z para deshacer)", [idx] { std::wstring* t = DocText(A.curDoc); if (!t) return; auto& e = A.ed[A.curDoc]; e.undo.push_back({ *t, e.caret }); *t = Snippets()[idx].code; e.caret = 0; DocChanged(A.curDoc); });
            else { EditorInsert(s2.code, true); ToastMsg(L"Fragmento insertado: " + s2.title); }
        };
        sy += 30;
    }
    G.pop();
    // la etiqueta del arrastre usa el título
    if (A.draggingSnippet) { int idx = _wtoi(A.dragSnippet.c_str()); if (idx >= 0 && idx < (int)sn.size() && A.dragging) { /* dibujado en main */ } }
    { Hit& h = HitAt(list, L"snip:list", nullptr, L"", 0); h.wheel = [](float d) { A.snipScroll = std::max(0.f, A.snipScroll - d * 60); }; }
    Scrollbar(list, L"snip:sb", A.snipScroll, sy + A.snipScroll - start + 20, RHt(list));
}

// ======================================================================= flujo
static float wrapH(const std::wstring& s, Font f, float w) { return s.empty() ? 0 : G.measureWrapH(s, f, w); }
void DrawFlow(const D2D1_RECT_F& r) {
    G.fill(r, T.panel);
    auto hr = RC(r.left, r.top, r.right, r.top + 40);
    G.fill(hr, T.bg2); G.line(hr.left, hr.bottom - 0.5f, hr.right, hr.bottom - 0.5f, T.border);
    G.icon(IC_FLOW, RW(hr.left + 8, hr.top, 22, 40), T.accent);
    G.text(L"Flujo de la petición", RW(hr.left + 34, hr.top, 200, 40), F_SANS_B, T.textHi);
    auto& ops = A.w.ops;
    if (A.flowAnimating) Pill(RW(hr.right - 160, hr.top + 12, 84, 16), L"animando…", T.accent);
    IconButton(RW(hr.right - 68, hr.top + 6, 28, 28), L"fl:replay", IC_REFRESH, [] { if (A.flowOp >= 0) { A.flowStart = A.now(); A.flowAnimating = true; A.flowSel = -1; } }, L"Repetir la animación de la operación seleccionada");
    IconButton(RW(hr.right - 36, hr.top + 6, 28, 28), L"fl:clear", IC_DELETE, [] { A.w.ops.clear(); A.flowOp = -1; A.flowSel = -1; A.flowAnimating = false; g_flowQueue.clear(); }, L"Vaciar el historial de operaciones (no cambia el estado del sistema)");
    auto body = RC(r.left, hr.bottom, r.right, r.bottom);
    if (ops.empty()) {
        EmptyState(body, IC_FLOW, L"Sin operaciones todavía", L"Cada acción (sc start, CreateFile, DeviceIoControl, CloseHandle…) aparece aquí paso a paso: ntdll, Object Manager, SRM, I/O Manager y tu driver.\nLos errores salen en rojo con su causa y cómo arreglarlo.");
        return;
    }
    if (A.flowOp >= (int)ops.size()) A.flowOp = (int)ops.size() - 1;
    // cola de animaciones
    if (!A.flowAnimating && !g_flowQueue.empty()) { A.flowOp = g_flowQueue.front(); g_flowQueue.erase(g_flowQueue.begin()); A.flowStart = A.now(); A.flowAnimating = true; A.flowSel = -1; }
    G.push(body);
    float x = body.left + 8, w = RWd(body) - 22; float y = body.top + 8 - A.flowScroll, y0 = y;
    float targetY = -1;
    for (int oi = 0; oi < (int)ops.size(); oi++) {
        auto& op = ops[oi];
        bool cur = oi == A.flowOp, bsod = false; for (auto& s : op.steps) if (s.kind == 4) bsod = true;
        u32 sc = bsod ? 0x2D7FF9 : op.failed ? T.danger : T.ok;
        auto rr = RW(x, y, w, 30); std::wstring id = L"fl:op:" + std::to_wstring(oi);
        G.rfill(rr, 7, cur ? T.sel : Hovered(id) ? T.raised : T.panel2, 1); G.rstroke(rr, 7, cur ? T.accent : T.border, cur ? 0.8f : 1);
        G.icon(bsod ? IC_BUG : op.failed ? IC_CROSS : IC_CHECK, RW(rr.left + 4, y, 22, 30), sc, 1, F_ICON_S);
        G.text(op.title, RC(rr.left + 28, y, rr.right - 150, y + 30), F_SANS_B, T.textHi);
        G.text(op.result, RC(rr.right - 148, y, rr.right - 8, y + 30), F_SANS_S, sc, 1, AL_RIGHT);
        HitAt(rr, id, [oi] { A.flowOp = oi; A.flowAnimating = false; A.flowStepsShown = 9999; A.flowSel = -1; }, op.title + L"\n" + op.result + L"\n(clic: ver pasos · doble clic: repetir la animación)").dbl = [oi] { A.flowOp = oi; A.flowStart = A.now(); A.flowAnimating = true; A.flowSel = -1; };
        if (cur) targetY = y;
        y += 34;
        if (!cur) continue;
        int shown = A.flowAnimating ? A.flowStepsShown : (int)op.steps.size();
        for (int si = 0; si < (int)op.steps.size() && si < shown; si++) {
            auto& s = op.steps[si];
            u32 lc = layerColor(s.layer);
            u32 kc = s.kind == 4 ? 0x2D7FF9 : s.kind == 3 ? T.danger : s.kind == 2 ? T.warn : s.kind == 1 ? T.ok : T.dim;
            float tw = w - 34;
            float th = wrapH(s.title, F_WRAP, tw), dh = s.detail.empty() ? 0 : wrapH(s.detail, F_WRAP_MONO, tw - 4);
            bool showDetail = (s.kind >= 2) || A.flowSel == si || (int)s.detail.size() < 140;
            if (!showDetail) dh = std::min(dh, 0.f);
            float fh = s.fixText.empty() ? 0 : wrapH(s.fixText, F_WRAP_MONO, tw - 20) + 30;
            float qh = s.fixes.size() * 30.f;
            float h = 22 + th + (dh ? dh + 6 : 0) + fh + qh + 8;
            auto sr = RW(x + 10, y, w - 10, h); std::wstring sid = L"fl:st:" + std::to_wstring(oi) + L":" + std::to_wstring(si);
            bool fresh = A.flowAnimating && si == shown - 1;
            if (A.flowSel == si) G.rfill(sr, 6, lc, 0.12f); else if (fresh) G.rfill(sr, 6, T.accent, 0.10f); else if (Hovered(sid)) G.rfill(sr, 6, T.raised, 0.7f);
            G.line(x + 18, y, x + 18, y + h, T.border, 1, 2);
            G.circle(x + 18, y + 12, s.kind >= 3 ? 6.f : 5.f, kc);
            if (s.kind == 3) G.icon(IC_CROSS, RW(x + 12, y + 6, 12, 12), 0xFFFFFF, 1, F_ICON_S);
            float lx = x + 32;
            float lw = G.measure(s.layer, F_SANS_S) + 14;
            G.rfill(RW(lx, y + 3, lw, 17), 8, lc, 0.18f); G.text(s.layer, RW(lx, y + 3, lw, 17), F_SANS_S, Mix(lc, T.textHi, T.dark ? 0.2f : 0), 1, AL_CENTER);
            if (s.line) G.text(L"línea " + std::to_wstring(s.line), RW(lx + lw + 6, y + 3, 80, 17), F_SANS_S, T.faint);
            G.text(s.title, RC(lx, y + 22, lx + tw, y + 22 + th), F_WRAP, s.kind >= 3 ? T.danger : s.kind == 2 ? T.warn : T.textHi, 1, AL_LEFT, false);
            float yy = y + 22 + th;
            if (dh) { G.text(s.detail, RC(lx + 2, yy + 3, lx + tw, yy + 3 + dh), F_WRAP_MONO, T.dim, 1, AL_LEFT, false); yy += dh + 6; }
            int capOi = oi, capSi = si;
            HitAt(RW(x + 10, y, w - 10, 22 + th + dh), sid, [capOi, capSi] {
                A.flowSel = capSi; A.flowAnimating = false; A.flowStepsShown = 9999;
                auto& st = A.w.ops[capOi].steps[capSi];
                if (st.to) FocusObj(st.to); else if (st.from) FocusObj(st.from);
                if (st.line && !st.doc.empty()) { std::wstring dn = st.doc.substr(st.doc.find(L':') + 1); for (size_t k = 0; k < A.sc.drivers.size(); k++) if (st.doc == L"drv:" + A.sc.drivers[k].name) EditorGotoLine(L"drv:" + std::to_wstring(k), st.line); for (size_t k = 0; k < A.sc.procs.size(); k++) if (st.doc == L"proc:" + A.sc.procs[k].name) EditorGotoLine(L"proc:" + std::to_wstring(k), st.line); (void)dn; }
            }, s.detail.size() > 140 && !showDetail ? s.detail : L"Clic: resaltar en el lienzo y en el código", 1);
            if (fh) {
                auto fr = RW(lx, yy, tw, fh - 6);
                G.rfill(fr, 6, T.bg2); G.rstroke(fr, 6, kc, 0.5f);
                G.icon(IC_MAGIC, RW(fr.left + 4, fr.top + 2, 18, 20), kc, 1, F_ICON_S); G.text(L"Cómo arreglarlo", RW(fr.left + 24, fr.top + 2, 160, 20), F_SANS_S, kc);
                std::wstring ft = s.fixText;
                IconButton(RW(fr.right - 26, fr.top + 2, 22, 20), sid + L":cp", IC_COPY, [ft] { CopyText(ft); ToastMsg(L"Código copiado"); }, L"Copiar");
                G.text(s.fixText, RC(fr.left + 10, fr.top + 24, fr.right - 8, fr.bottom - 4), F_WRAP_MONO, T.text, 1, AL_LEFT, false);
                yy += fh;
            }
            for (size_t k = 0; k < s.fixes.size(); k++) {
                int capK = (int)k;
                Button(RW(lx, yy, tw, 26), sid + L":qf:" + std::to_wstring(k), s.fixes[k].label, IC_MAGIC, [capOi, capSi, capK] { ApplyFix(capOi, capSi, capK); }, s.fixes[k].detail + L"\nSe aplica y se repite la operación que falló.", 1);
                yy += 30;
            }
            y += h + 4;
        }
        if (A.flowAnimating && shown < (int)op.steps.size()) { G.text(L"…", RW(x + 30, y, 60, 20), F_SANS_B, T.accent); y += 22; }
        // repetir una sentencia que falló
        if (!A.flowAnimating && op.failed && op.doc.compare(0, 5, L"proc:") == 0 && op.line) {
            std::wstring pn = op.doc.substr(5); int line = op.line;
            Button(RW(x + 32, y, 230, 28), L"fl:retry:" + std::to_wstring(oi), L"Repetir esta sentencia", IC_REFRESH, [pn, line] {
                for (size_t i = 0; i < A.sc.procs.size(); i++) if (ieq(A.sc.procs[i].name, pn)) {
                    df::Proc* p = DocProc(L"proc:" + std::to_wstring(i)); if (!p || !p->unit) return;
                    size_t k = 0; while (k < p->unit->scriptLines.size() && p->unit->scriptLines[k] < line) k++;
                    p->pc = k; p->crashed = p->hung = p->finished = false; A.runProc = (int)i; ActStep((int)i);
                }
            }, L"Vuelve a ejecutar la sentencia de la línea " + std::to_wstring(line) + L" con el estado actual (por ejemplo, tras corregir un campo en el lienzo o cambiar el token). No hace falta empezar de cero.");
            y += 36;
        }
        y += 4;
    }
    float content = y - y0 + 20;
    G.pop();
    { Hit& h = HitAt(body, L"fl:body", nullptr, L"", 0); h.wheel = [](float d) { A.flowScroll = std::max(0.f, A.flowScroll - d * 70); }; }
    // seguimiento automático de la operación animada
    if (A.flowAnimating && targetY >= 0) { float rel = targetY + A.flowScroll - body.top; float want = std::max(0.f, rel - 40); if (content > RHt(body)) A.flowScroll += (want - A.flowScroll) * 0.15f; }
    Scrollbar(body, L"fl:sb", A.flowScroll, content, RHt(body));
}

// ======================================================================= panel inferior
static int countProblems(std::vector<std::tuple<std::wstring, int, int, std::wstring>>* out) {
    int n = 0;
    auto add = [&](const std::wstring& doc, const df::Diag& d, const std::wstring& pre) { if (d.sev < 1) return; n++; if (out) out->push_back({ doc, d.line, d.sev, pre + d.msg + (d.fix.empty() ? L"" : L"  →  " + d.fix) }); };
    for (size_t i = 0; i < A.sc.drivers.size(); i++) {
        std::wstring id = L"drv:" + std::to_wstring(i);
        static std::map<std::wstring, std::pair<std::wstring, std::vector<df::Diag>>> cache;
        auto& c = cache[id]; if (c.first != A.sc.drivers[i].source) { c.first = A.sc.drivers[i].source; c.second = df::ParseUnit(c.first, false, A.w.shared.get(), true)->diags; }
        for (auto& d : c.second) add(id, d, L"");
        if (auto dd = DocDriver(id)) for (auto& d : dd->runtimeDiags) add(id, d, L"(ejecución) ");
    }
    for (size_t i = 0; i < A.sc.procs.size(); i++) { std::wstring id = L"proc:" + std::to_wstring(i); if (auto p = DocProc(id)) if (p->unit) for (auto& d : p->unit->diags) add(id, d, L""); }
    return n;
}
void DrawBottom(const D2D1_RECT_F& r) {
    G.fill(r, T.panel);
    auto bar = RC(r.left, r.top, r.right, r.top + 34);
    G.fill(bar, T.bg2); G.line(bar.left, bar.bottom - 0.5f, bar.right, bar.bottom - 0.5f, T.border);
    int np = countProblems(nullptr);
    size_t ncon = 0; if (auto p = DocProc(L"proc:" + std::to_wstring(std::max(0, A.runProc)))) for (auto& l : p->console) if (!l.empty()) ncon++;
    Tabs(RC(bar.left + 6, bar.top, bar.right - 200, bar.bottom), L"bt", { L"Problemas (" + std::to_wstring(np) + L")", L"DbgPrint (" + std::to_wstring(A.w.dbgOut.size()) + L")", L"Consola (" + std::to_wstring(ncon) + L")", L"Compilación y firma" + std::wstring(A.building ? L" ⏳" : L""), L"Notas del escenario" }, A.bottomTab, [](int) { A.bottomScroll = 0; });
    auto body = RC(r.left, bar.bottom, r.right, r.bottom);
    float y = body.top + 6 - A.bottomScroll, y0 = y; float x = body.left + 12;
    G.push(body);
    if (A.bottomTab == 0) {
        std::vector<std::tuple<std::wstring, int, int, std::wstring>> list; countProblems(&list);
        if (list.empty()) G.text(L"Sin problemas: el código se analiza al vuelo con las mismas reglas que la simulación (y los avisos de ejecución aparecen al probarlo).", RC(x, y, body.right - 12, y + 24), F_SANS, T.faint);
        for (size_t i = 0; i < list.size(); i++) {
            auto& [doc, line, sev, msg] = list[i];
            auto rr = RW(body.left + 4, y, RWd(body) - 20, 24); std::wstring id = L"pb:" + std::to_wstring(i);
            if (Hovered(id)) G.rfill(rr, 5, T.raised);
            u32 c = sev >= 2 ? T.danger : T.warn;
            G.icon(sev >= 2 ? IC_CROSS : IC_WARN, RW(x, y, 18, 24), c, 1, F_ICON_S);
            G.text(DocTitle(doc) + L":" + std::to_wstring(line), RW(x + 22, y, 150, 24), F_MONO_S, T.dim);
            G.text(msg, RC(x + 176, y, rr.right - 6, y + 24), F_SANS_S, T.text);
            std::wstring d = doc; int l = line;
            HitAt(rr, id, [d, l] { EditorGotoLine(d, l); }, msg);
            y += 25;
        }
    } else if (A.bottomTab == 1) {
        if (A.w.dbgOut.empty()) G.text(L"Aquí aparece la salida de DbgPrint/KdPrint de los drivers, como en DebugView (Capture Kernel) o en WinDbg.", RC(x, y, body.right - 12, y + 24), F_SANS, T.faint);
        for (size_t i = 0; i < A.w.dbgOut.size(); i++) {
            std::wstring l = A.w.dbgOut[i]; while (!l.empty() && (l.back() == L'\n' || l.back() == L'\r')) l.pop_back();
            G.text(std::to_wstring(i + 1), RW(x, y, 40, 20), F_MONO_S, T.faint, 1, AL_RIGHT);
            G.text(l, RC(x + 50, y, body.right - 12, y + 20), F_MONO, T.text);
            y += 20;
        }
        if (!A.w.dbgOut.empty()) IconButton(RW(body.right - 40, body.top + 4, 28, 26), L"dbg:copy", IC_COPY, [] { std::wstring s; for (auto& l : A.w.dbgOut) s += l; CopyText(s); ToastMsg(L"Salida copiada"); }, L"Copiar toda la salida");
    } else if (A.bottomTab == 2) {
        float cx = x;
        for (size_t i = 0; i < A.sc.procs.size(); i++) { int pi = (int)i; cx += Chip(cx, y, L"con:" + std::to_wstring(i), A.sc.procs[i].name, presetColor(A.sc.procs[i].preset), A.runProc == pi, [pi] { A.runProc = pi; }) + 6; }
        y += 30;
        df::Proc* p = DocProc(L"proc:" + std::to_wstring(std::max(0, A.runProc)));
        if (p) {
            G.rfill(RC(body.left + 8, y, body.right - 20, std::max(y + 40, body.bottom - 8 + A.bottomScroll)), 6, 0x0C0C0C, T.dark ? 1.f : 0.92f);
            G.text(L"C:\\Users\\alumno\\Desktop> " + p->name, RC(x + 6, y + 4, body.right - 20, y + 24), F_MONO, 0xCCCCCC);
            y += 24;
            for (auto& l : p->console) { if (&l == &p->console.back() && l.empty()) break; G.text(l, RC(x + 6, y, body.right - 20, y + 20), F_MONO, 0xCCCCCC); y += 20; }
            if (p->finished) { G.text(L"(el proceso terminó)", RC(x + 6, y, body.right - 20, y + 20), F_MONO, 0x8A8A8A); y += 20; }
            if (p->crashed) { G.text(L"(el proceso se cerró por una excepción no controlada)", RC(x + 6, y, body.right - 20, y + 20), F_MONO, 0xFF6B6B); y += 20; }
        }
    } else if (A.bottomTab == 3) {
        if (A.buildLog.empty()) G.text(L"«Compilar y firmar» genera el .sys de verdad: detecta WDK + Visual Studio (o MinGW-w64, que puede descargar), compila, enlaza como driver nativo, crea un certificado de pruebas y firma. Nada se carga en tu sistema: tú decides cuándo instalarlo en una máquina de pruebas.", RC(x, y, body.right - 20, y + 60), F_WRAP, T.faint, 1, AL_LEFT, false);
        for (auto& l : A.buildLog) {
            u32 c = df::startsw(l, L"ERROR") || l.find(L"error") != std::wstring::npos ? T.danger : df::startsw(l, L"AVISO") || l.find(L"warning") != std::wstring::npos ? T.warn : df::startsw(l, L"OK") || df::startsw(l, L"✔") ? T.ok : df::startsw(l, L">") ? T.link : T.text;
            float h = std::max(19.f, G.measureWrapH(l, F_WRAP_MONO, RWd(body) - 60));
            G.text(l, RC(x, y, body.right - 40, y + h), F_WRAP_MONO, c, 1, AL_LEFT, false); y += h + 1;
        }
        if (!A.lastBuildDir.empty()) { std::wstring d = A.lastBuildDir; Button(RW(body.right - 196, body.top + 4, 170, 26), L"bld:open", L"Abrir carpeta", IC_FOLDER, [d] { ShellExecuteW(nullptr, L"open", d.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }); }
        if (!A.buildLog.empty()) IconButton(RW(body.right - 230, body.top + 4, 28, 26), L"bld:copy", IC_COPY, [] { std::wstring s; for (auto& l : A.buildLog) s += l + L"\n"; CopyText(s); ToastMsg(L"Registro copiado"); }, L"Copiar el registro");
    } else {
        Input(RC(body.left + 8, body.top + 6, body.right - 12, body.bottom - 8), L"sc:notes", A.sc.notes, L"Notas del escenario: qué quieres probar, conclusiones… (se guardan con el escenario y salen en el PDF)", 0, true);
    }
    G.pop();
    float content = y - y0 + 20;
    if (A.bottomTab != 4) {
        Hit& h = HitAt(body, L"bt:body", nullptr, L"", 0); h.wheel = [](float d) { A.bottomScroll = std::max(0.f, A.bottomScroll - d * 60); };
        Scrollbar(body, L"bt:sb", A.bottomScroll, content, RHt(body));
        if ((A.bottomTab == 1 || A.bottomTab == 3) && content > RHt(body) && A.bottomScroll >= content - RHt(body) - 60) A.bottomScroll = content - RHt(body);
    }
}

// ======================================================================= pantallazo azul
void DrawBsod() {
    static bool hidden = false; static double seenClock = -1;
    auto& b = A.w.bsod;
    if (seenClock != A.w.clock && !hidden) seenClock = A.w.clock;
    if (A.flowAnimating) return;
    if (hidden) {
        if (!b.active) hidden = false;
        else {
            auto rr = RW(A.W / 2 - 230, 60, 460, 34);
            G.rfill(rr, 17, 0x1060C8, 0.95f); G.text(L"El sistema está en pantallazo azul · " + b.name, RC(rr.left + 16, rr.top, rr.right - 130, rr.bottom), F_SANS_B, 0xFFFFFF);
            Button(RW(rr.right - 120, rr.top + 4, 112, 26), L"bsod:show", L"Ver pantalla", 0, [] { hidden = false; });
        }
        return;
    }
    auto r = RC(0, 52, A.W, A.H - 26);
    G.fill(r, 0x0F5AC4);
    HitAt(r, L"bsod:bg", nullptr, L"", 0);
    float lx = r.left + std::max(60.f, A.W * 0.08f), top = r.top + RHt(r) * 0.12f, w = std::min(A.W * 0.55f, 900.f);
    G.text(L":(", RW(lx, top, 300, 150), F_HUGE, 0xFFFFFF, 1, AL_LEFT, false);
    G.text(L"Se produjo un problema en el dispositivo y debe reiniciarse. Solo estamos recopilando información sobre el error y, a continuación, se reiniciará automáticamente.", RW(lx, top + 160, w, 90), F_BSOD, 0xFFFFFF, 1, AL_LEFT, false);
    G.text(L"100 % completado", RW(lx, top + 255, w, 34), F_BSOD, 0xFFFFFF, 1, AL_LEFT, false);
    float qy = top + 310;
    // cuadrado de tipo QR (decorativo)
    auto qr = RW(lx, qy, 110, 110); G.fill(qr, 0xFFFFFF);
    u32 seed = b.code * 2654435761u;
    for (int i = 0; i < 21; i++) for (int j = 0; j < 21; j++) {
        bool finder = (i < 7 && j < 7) || (i < 7 && j > 13) || (i > 13 && j < 7);
        bool on; if (finder) { int a = i % 14, c = j % 14; if (i > 13) a = i - 14; if (j > 13) c = j - 14; on = (a == 0 || a == 6 || c == 0 || c == 6) || (a >= 2 && a <= 4 && c >= 2 && c <= 4); }
        else { seed = seed * 1103515245u + 12345u; on = (seed >> 16) & 1; }
        if (on) G.fill(RW(qr.left + 6 + j * 4.7f, qr.top + 6 + i * 4.7f, 4.7f, 4.7f), 0x0F5AC4);
    }
    G.text(L"Para más información sobre este problema y posibles soluciones, visita https://www.windows.com/stopcode", RW(lx + 130, qy, w - 130, 50), F_BSOD_S, 0xFFFFFF, 1, AL_LEFT, false);
    G.text(L"Si llamas a un profesional de soporte técnico, proporciónale esta información:", RW(lx + 130, qy + 52, w - 130, 24), F_BSOD_S, 0xFFFFFF, 1, AL_LEFT, false);
    G.text(L"Código de detención: " + b.name, RW(lx + 130, qy + 76, w - 130, 22), F_BSOD_S, 0xFFFFFF, 1, AL_LEFT, false);
    if (!b.driver.empty()) G.text(L"Qué ha fallado: " + b.driver + L".sys", RW(lx + 130, qy + 98, w - 130, 22), F_BSOD_S, 0xFFFFFF, 1, AL_LEFT, false);
    // panel explicativo de DriverForge
    float px = std::min(A.W - 520.f, lx + w + 40), pw = A.W - px - 40;
    if (pw < 360) { px = lx; pw = w; top = qy + 140; } else top = r.top + 60;
    auto pr = RW(px, top, pw, std::min(RHt(r) - 120, 520.f));
    G.rfill(pr, 12, 0x0B3F8C, 0.95f); G.rstroke(pr, 12, 0xFFFFFF, 0.35f);
    float y = pr.top + 16;
    G.text(L"Qué ha pasado (DriverForge)", RW(pr.left + 18, y, pw - 36, 26), F_TITLE, 0xFFFFFF); y += 32;
    std::wstring params = L"KeBugCheckEx(" + df::hexw(b.code, 8) + L", " + df::addrw(b.p[0]) + L", " + df::addrw(b.p[1]) + L", " + df::addrw(b.p[2]) + L", " + df::addrw(b.p[3]) + L")";
    G.text(params, RW(pr.left + 18, y, pw - 36, 40), F_WRAP_MONO, 0xBFD8FF, 1, AL_LEFT, false); y += G.measureWrapH(params, F_WRAP_MONO, pw - 36) + 10;
    float eh = G.measureWrapH(b.explanation, F_WRAP, pw - 36);
    G.text(b.explanation, RW(pr.left + 18, y, pw - 36, eh), F_WRAP, 0xFFFFFF, 1, AL_LEFT, false); y += eh + 12;
    if (!b.fix.empty()) { G.text(L"Cómo evitarlo", RW(pr.left + 18, y, 200, 20), F_SANS_B, 0xFFE08A); y += 22; float fh = G.measureWrapH(b.fix, F_WRAP, pw - 36); G.text(b.fix, RW(pr.left + 18, y, pw - 36, fh), F_WRAP, 0xFFFFFF, 1, AL_LEFT, false); y += fh + 12; }
    float by = pr.bottom - 46;
    Button(RW(pr.left + 18, by, 190, 32), L"bsod:reboot", L"Reiniciar la simulación", IC_RESET, [] { ActResetAll(); }, L"Equivale a reiniciar Windows: los drivers quedan descargados y los procesos vuelven a empezar", 1);
    if (b.line && !b.doc.empty()) { std::wstring doc = b.doc; int line = b.line; Button(RW(pr.left + 218, by, 140, 32), L"bsod:code", L"Ir al código", IC_CODE, [doc, line] { hidden = true; for (size_t k = 0; k < A.sc.drivers.size(); k++) if (doc == L"drv:" + A.sc.drivers[k].name) EditorGotoLine(L"drv:" + std::to_wstring(k), line); }, L"Línea " + std::to_wstring(b.line)); }
    Button(RW(pr.right - 150, by, 132, 32), L"bsod:hide", L"Ver el estado", IC_EYE, [] { hidden = true; }, L"Oculta la pantalla azul para inspeccionar los objetos y el flujo tal y como quedaron (como un volcado de memoria)");
}

// ======================================================================= diálogos
D2D1_RECT_F ModalFrame(float w, float h, const std::wstring& title, wchar_t ic, u32 accent) {
    G.fill(RW(0, 0, A.W, A.H), 0x000000, T.dark ? 0.55f : 0.3f);
    HitAt(RW(0, 0, A.W, A.H), L"modal:bg", [] { A.modal = Modal::None; A.focus.clear(); }, L"", 0);
    w = std::min(w, A.W - 40); h = std::min(h, A.H - 40);
    auto r = RW((A.W - w) / 2, (A.H - h) / 2, w, h);
    G.rfill(RW(r.left + 4, r.top + 8, w, h), 14, T.shadow, 0.5f); G.rfill(r, 14, T.panel); G.rstroke(r, 14, accent ? accent : T.borderHi);
    HitAt(r, L"modal:frame", nullptr, L"", 0);
    if (ic) G.icon(ic, RW(r.left + 16, r.top + 12, 26, 30), accent ? accent : T.accent);
    G.text(title, RC(r.left + (ic ? 48 : 20), r.top + 12, r.right - 50, r.top + 42), F_TITLE, T.textHi);
    IconButton(RW(r.right - 42, r.top + 12, 28, 28), L"modal:x", IC_CLOSE, [] { A.modal = Modal::None; A.focus.clear(); }, L"Cerrar (Esc)");
    return RC(r.left + 20, r.top + 52, r.right - 20, r.bottom - 16);
}
std::vector<std::pair<std::wstring, std::function<void()>>> Commands() {
    std::vector<std::pair<std::wstring, std::function<void()>>> v;
    v.push_back({ L"Ejecutar la siguiente sentencia (F10)", [] { ActStep(); } });
    v.push_back({ L"Ejecutar todo (F5)", [] { ActRunAll(); } });
    v.push_back({ L"Reiniciar la simulación (Ctrl+R)", [] { ActResetAll(); } });
    for (size_t i = 0; i < A.sc.drivers.size(); i++) {
        int di = (int)i; v.push_back({ L"sc start " + A.sc.drivers[i].name, [di] { ActLoadDriver(di); } }); v.push_back({ L"sc stop " + A.sc.drivers[i].name, [di] { ActUnloadDriver(di); } });
        v.push_back({ L"Compilar y firmar " + A.sc.drivers[i].name + L".sys", [di] { ActBuild(di); } });
    }
    for (size_t i = 0; i < A.sc.procs.size(); i++) { int pi = (int)i; v.push_back({ L"Reiniciar " + A.sc.procs[i].name, [pi] { ActResetProc(pi); } }); v.push_back({ L"Compilar " + A.sc.procs[i].name + L" como .exe real", [pi] { ActBuildClient(pi); } }); }
    v.push_back({ L"Plantillas de escenarios (Ctrl+N)", [] { A.modal = Modal::Templates; } });
    v.push_back({ L"Guardar escenario (Ctrl+S)", [] { ScenarioSaveDialog(false); } });
    v.push_back({ L"Guardar escenario como…", [] { ScenarioSaveDialog(true); } });
    v.push_back({ L"Abrir escenario (Ctrl+O)", [] { ScenarioOpenDialog(); } });
    v.push_back({ L"Guardar como plantilla propia", [] { A.modal = Modal::SaveTemplate; A.tplName = A.sc.name; A.tplDesc = A.sc.notes; A.focus = L"tpl:name"; } });
    v.push_back({ L"Descargar PDF explicativo (Ctrl+P)", [] { ActPdf(); } });
    v.push_back({ L"Vista: objetos del kernel", [] { A.canvasTab = 0; } });
    v.push_back({ L"Vista: Object Manager (WinObj)", [] { A.canvasTab = 1; } });
    v.push_back({ L"Ajustar el lienzo (Ctrl+0)", [] { FitCanvas(); } });
    v.push_back({ L"Ajustes", [] { A.modal = Modal::Settings; } });
    v.push_back({ L"Tema claro / oscuro (Ctrl+T)", [] { A.st.dark = !A.st.dark; SetTheme(A.st.dark); A.st.save(); } });
    v.push_back({ L"Ayuda (F1)", [] { A.modal = Modal::Help; } });
    return v;
}
void RunPaletteSelection() {
    auto cmds = Commands(); std::vector<int> idx;
    for (int i = 0; i < (int)cmds.size(); i++) if (A.paletteQ.empty() || icontains(cmds[i].first, A.paletteQ)) idx.push_back(i);
    if (idx.empty()) return; int s = clampv(A.paletteSel, 0, (int)idx.size() - 1);
    auto f = cmds[idx[s]].second; A.modal = Modal::None; A.focus.clear(); f();
}
static void settingsModal() {
    auto r = ModalFrame(640, 640, L"Ajustes", IC_SETTINGS);
    float x = r.left, y = r.top, w = RWd(r);
    auto& s = A.st;
    G.text(L"Apariencia", RW(x, y, w, 22), F_SANS_B, T.accent); y += 26;
    Toggle(RW(x, y, w, 26), L"set:dark", L"Tema oscuro", s.dark, [] { SetTheme(A.st.dark); A.st.save(); }); y += 30;
    G.text(L"Tamaño de letra del editor: " + std::to_wstring((int)s.codeSize), RW(x, y, 300, 26), F_SANS, T.text);
    Button(RW(x + 300, y, 30, 26), L"set:fs-", L"−", 0, [] { A.st.codeSize = std::max(9.f, A.st.codeSize - 1); G.codeSize = A.st.codeSize; G.CreateFormats(); G.clearCache(); A.st.save(); });
    Button(RW(x + 336, y, 30, 26), L"set:fs+", L"+", 0, [] { A.st.codeSize = std::min(22.f, A.st.codeSize + 1); G.codeSize = A.st.codeSize; G.CreateFormats(); G.clearCache(); A.st.save(); }); y += 32;
    G.text(L"Velocidad de la animación del flujo: ×" + fmt(L"%.2f", s.animSpeed), RW(x, y, 300, 26), F_SANS, T.text);
    Button(RW(x + 300, y, 30, 26), L"set:an-", L"−", 0, [] { A.st.animSpeed = std::max(0.25f, A.st.animSpeed / 1.5f); A.st.save(); });
    Button(RW(x + 336, y, 30, 26), L"set:an+", L"+", 0, [] { A.st.animSpeed = std::min(4.f, A.st.animSpeed * 1.5f); A.st.save(); }); y += 32;
    Toggle(RW(x, y, w, 26), L"set:follow", L"Seguir automáticamente el código que se ejecuta", s.autoFollow, [] { A.st.save(); }); y += 34;
    G.text(L"Lienzo", RW(x, y, w, 22), F_SANS_B, T.accent); y += 26;
    Toggle(RW(x, y, w, 26), L"set:hdr", L"Mostrar cabeceras OBJECT_HEADER", s.showHeaders, [] { A.st.save(); }); y += 30;
    Toggle(RW(x, y, w, 26), L"set:ext", L"Mostrar DRIVER_EXTENSION, KLDR_DATA_TABLE_ENTRY y DEVOBJ_EXTENSION", s.showDriverExt, [] { A.st.save(); }); y += 30;
    Toggle(RW(x, y, w, 26), L"set:dead", L"Mostrar objetos ya liberados (atenuados)", s.showDead, [] { A.st.save(); }); y += 30;
    Toggle(RW(x, y, w, 26), L"set:sys", L"Mostrar el proceso System (PID 4)", s.showSystem, [] { A.st.save(); }); y += 34;
    G.text(L"Compilación y firma reales", RW(x, y, w, 22), F_SANS_B, T.accent); y += 26;
    G.text(L"Compilador:", RW(x, y, 110, 28), F_SANS, T.text);
    float cx = x + 110;
    for (auto [k, lbl] : std::vector<std::pair<std::wstring, std::wstring>>{ { L"auto", L"Autodetectar" }, { L"msvc", L"WDK + MSVC" }, { L"mingw", L"MinGW-w64" } }) { std::wstring kk = k; cx += Chip(cx, y + 3, L"set:tc:" + k, lbl, T.accent, s.toolchain == k, [kk] { A.st.toolchain = kk; A.st.save(); }) + 8; }
    y += 34;
    G.text(L"Carpeta de MinGW:", RW(x, y, 140, 28), F_SANS, T.text); Input(RC(x + 140, y, x + w, y + 28), L"st:mingw", s.mingwDir, L"(automática: C:\\msys64, winlibs descargado…)"); y += 34;
    G.text(L"Nombre del certificado:", RW(x, y, 160, 28), F_SANS, T.text); Input(RC(x + 160, y, x + w, y + 28), L"st:signer", s.signer, L"DriverForge Test Signing"); y += 34;
    G.text(L"Carpeta de salida:", RW(x, y, 140, 28), F_SANS, T.text); Input(RC(x + 140, y, x + w, y + 28), L"st:out", s.outDir, L"(Documentos\\DriverForge)"); y += 34;
    Toggle(RW(x, y, w, 26), L"set:root", L"install.cmd añade el certificado a Root y TrustedPublisher (certutil)", s.addToRoot, [] { A.st.save(); }); y += 34;
    Button(RW(r.right - 120, r.bottom - 34, 120, 32), L"set:ok", L"Hecho", IC_CHECK, [] { A.st.save(); A.modal = Modal::None; A.focus.clear(); }, L"", 1);
}
static void helpModal() {
    auto r = ModalFrame(760, 680, L"DriverForge · ayuda", IC_HELP);
    std::wstring t =
        L"QUÉ ES\nUn laboratorio para escribir drivers WDM de software (sin PnP ni KMDF) y ver qué ocurre de verdad dentro de Windows cuando un programa los usa. "
        L"El MISMO código C se simula (un intérprete con las reglas reales del I/O manager, el Object Manager y el SRM) y se compila y firma de verdad.\n\n"
        L"FLUJO DE TRABAJO\n1. Escribe o arrastra fragmentos al driver (panel izquierdo).\n2. «sc start»: se crea el DRIVER_OBJECT y se ejecuta DriverEntry.\n"
        L"3. Escribe el script del proceso (cada línea es una sentencia) y pulsa ▶: verás ntdll → Object Manager (enlaces simbólicos, \\??, GLOBALROOT) → SRM (token frente al descriptor de seguridad) → FILE_OBJECT → IRP → tu rutina de despacho.\n"
        L"4. Los errores salen en rojo con su causa y cómo arreglarlos; algunos tienen arreglo rápido que repite la sentencia sin empezar de cero.\n"
        L"5. Doble clic en un campo de una caja para editarlo: la pestaña «código» de la caja lo registra (rojo si corrige un error, azul si no).\n\n"
        L"ATAJOS\nF10 ejecutar sentencia · F5 ejecutar todo · Mayús+F5 parar · Ctrl+R reiniciar · Ctrl+B compilar y firmar · Ctrl+S guardar · Ctrl+O abrir · Ctrl+N plantillas · Ctrl+P PDF · Ctrl+K comandos · Ctrl+T tema · "
        L"Ctrl+Espacio autocompletar · Ctrl+/ comentar · Ctrl+D duplicar línea · Ctrl+Z/Y deshacer/rehacer · Ctrl+0 ajustar lienzo.\n\n"
        L"FIDELIDAD\nLos datos (direcciones, PIDs, LUIDs…) son inventados pero coherentes; las estructuras siguen el layout de Windows 11 x64 de forma ilustrativa. "
        L"Lo que no se simula (pilas de drivers, PnP, comunicación entre drivers) compila igualmente y se marca como «no simulado».\n\n"
        L"COMPILACIÓN REAL\nSe usa WDK + Visual Studio si están instalados; si no, MinGW-w64 (detectado o descargado). El .sys se firma con un certificado de pruebas propio. "
        L"DriverForge NUNCA carga el driver: install.cmd lo hace cuando tú lo ejecutes en una máquina de pruebas con «bcdedit /set testsigning on» (y Secure Boot desactivado).";
    G.text(t, r, F_WRAP, T.text, 1, AL_LEFT, false);
}
static void templatesModal() {
    auto r = ModalFrame(980, 680, L"Plantillas de escenarios", IC_TEMPLATE);
    auto& v = Templates();
    float cw = (RWd(r) - 20) / 3, ch = 150; float x0 = r.left, y = r.top;
    static float scroll = 0;
    auto list = RC(r.left, r.top, r.right, r.bottom - 44);
    G.push(list);
    for (size_t i = 0; i < v.size(); i++) {
        float x = x0 + (i % 3) * (cw + 10), yy = y + (i / 3) * (ch + 10) - scroll;
        auto cr = RW(x, yy, cw, ch); std::wstring id = L"tpl:" + std::to_wstring(i);
        bool hv = Hovered(id);
        G.rfill(cr, 10, hv ? T.raised : T.panel2); G.rstroke(cr, 10, hv ? T.accent : T.border);
        G.icon(v[i].user ? IC_SAVE : IC_TEMPLATE, RW(cr.left + 10, cr.top + 10, 22, 22), v[i].user ? T.link : T.accent);
        G.text(v[i].title, RC(cr.left + 38, cr.top + 8, cr.right - 10, cr.top + 32), F_SANS_B, T.textHi);
        G.text(v[i].desc, RC(cr.left + 12, cr.top + 36, cr.right - 12, cr.bottom - 30), F_WRAP, T.dim, 1, AL_LEFT, false);
        std::wstring meta = std::to_wstring(v[i].sc.drivers.size()) + L" driver(s) · " + std::to_wstring(v[i].sc.procs.size()) + L" proceso(s)" + (v[i].user ? L" · tuya" : L"");
        G.text(meta, RC(cr.left + 12, cr.bottom - 26, cr.right - 12, cr.bottom - 6), F_SANS_S, T.faint);
        size_t idx = i;
        HitAt(cr, id, [idx] { LoadTemplate(Templates()[idx]); A.modal = Modal::None; ToastMsg(L"Plantilla cargada: " + Templates()[idx].title, T.ok); }, L"Cargar esta plantilla (sustituye el escenario actual)");
    }
    G.pop();
    float content = ((v.size() + 2) / 3) * (ch + 10);
    { Hit& h = HitAt(list, L"tpl:list", nullptr, L"", 0); h.wheel = [](float d) { scroll = std::max(0.f, scroll - d * 60); }; }
    Scrollbar(list, L"tpl:sb", scroll, content, RHt(list));
    Button(RW(r.left, r.bottom - 34, 300, 32), L"tpl:saveas", L"Guardar el escenario actual como plantilla", IC_SAVE, [] { A.modal = Modal::SaveTemplate; A.tplName = A.sc.name; A.tplDesc = A.sc.notes; A.focus = L"tpl:name"; A.caret[L"tpl:name"] = A.tplName.size(); });
    Button(RW(r.left + 310, r.bottom - 34, 160, 32), L"tpl:folder", L"Carpeta de plantillas", IC_FOLDER, [] { ShellExecuteW(nullptr, L"open", TemplatesDir().c_str(), nullptr, nullptr, SW_SHOWNORMAL); });
}
static void editFieldModal() {
    auto& ef = A.ef;
    float h = 230 + (ef.flags.empty() ? 0 : ((ef.flags.size() + 1) / 2) * 26.f + 10) + (ef.choices.empty() ? 0 : 70.f);
    df::Obj* o = A.w.obj(ef.obj);
    auto r = ModalFrame(640, h, L"Editar " + (o ? o->schema : std::wstring(L"memoria")) + L"." + ef.field, IC_EDIT);
    float x = r.left, y = r.top, w = RWd(r);
    G.text(ef.sddl ? L"Descriptor de seguridad en formato SDDL:" : L"Valor actual: " + df::hexw(ef.orig) + L"   (offset +" + df::hexw(ef.off) + L", " + std::to_wstring(ef.size) + L" bytes, " + ef.type + L")", RW(x, y, w, 22), F_SANS_S, T.dim); y += 26;
    Input(RW(x, y, w, 32), L"ef", ef.text, ef.sddl ? L"D:P(A;;GA;;;SY)…" : L"0x…, decimal o CONSTANTE | CONSTANTE"); y += 40;
    if (!ef.flags.empty()) {
        u64 cur = 0; { std::wstring t = df::trimw(ef.text); i64 k; for (auto& p : df::splitw(t, L'|')) { auto q = df::trimw(p); if (df::BuiltinConstant(q, k)) cur |= (u64)k; else cur |= df::startsw(q, L"0x") ? wcstoull(q.c_str() + 2, nullptr, 16) : wcstoull(q.c_str(), nullptr, 10); } }
        for (size_t i = 0; i < ef.flags.size(); i++) {
            float fx = x + (i % 2) * (w / 2), fy = y + (i / 2) * 26.f;
            bool on = (cur & ef.flags[i].second) != 0; u64 bit = ef.flags[i].second;
            auto rr = RW(fx, fy, w / 2 - 8, 24); std::wstring id = L"ef:f:" + std::to_wstring(i);
            G.rstroke(RW(fx + 2, fy + 4, 16, 16), 4, on ? T.accent : T.borderHi, 1, 1.5f); if (on) G.rfill(RW(fx + 5, fy + 7, 10, 10), 2, T.accent);
            G.text(ef.flags[i].first + L"  (" + df::hexw(bit) + L")", RC(fx + 26, fy, rr.right, fy + 24), F_MONO_S, on ? T.textHi : T.dim);
            HitAt(rr, id, [cur, bit] { A.ef.text = df::hexw(cur ^ bit); A.caret[L"ef"] = A.ef.text.size(); });
        }
        y += ((ef.flags.size() + 1) / 2) * 26.f + 10;
    }
    if (!ef.choices.empty()) {
        G.text(L"Valores habituales:", RW(x, y, w, 20), F_SANS_S, T.dim); y += 22; float cx = x;
        for (size_t i = 0; i < ef.choices.size(); i++) { auto c = ef.choices[i]; float cw = Chip(cx, y, L"ef:c:" + std::to_wstring(i), c.first, T.accent, false, [c] { A.ef.text = df::hexw(c.second); A.caret[L"ef"] = A.ef.text.size(); }, df::hexw(c.second)); cx += cw + 6; if (cx > r.right - 120) { cx = x; y += 26; } }
        y += 32;
    }
    G.text(L"El cambio se aplica en la memoria simulada y queda en la pestaña «código» de la caja: en rojo si corrige el error de la última operación, en azul si no. Después puedes repetir la sentencia que falló desde el panel de flujo.", RC(x, y, r.right, y + 44), F_WRAP, T.faint, 1, AL_LEFT, false);
    if (!ef.err.empty()) G.text(ef.err, RW(x, r.bottom - 64, w, 22), F_SANS_S, T.danger);
    Button(RW(r.right - 250, r.bottom - 34, 120, 32), L"ef:cancel", L"Cancelar", 0, [] { A.modal = Modal::None; A.focus.clear(); });
    Button(RW(r.right - 120, r.bottom - 34, 120, 32), L"ef:ok", L"Aplicar", IC_CHECK, [] { CommitFieldEdit(); }, L"Intro", 1);
}
static void newItemModal() {
    auto& ni = A.ni;
    if (ni.kind == 3) {
        auto r = ModalFrame(520, 180, L"Nombre del escenario", IC_EDIT);
        Input(RW(r.left, r.top, RWd(r), 32), L"ni:name", ni.name, L"Nombre");
        Button(RW(r.right - 120, r.bottom - 34, 120, 32), L"ni:ok", L"Aceptar", IC_CHECK, [] { if (!df::trimw(A.ni.name).empty()) A.sc.name = df::trimw(A.ni.name); A.modal = Modal::None; A.focus.clear(); }, L"", 1);
        return;
    }
    bool drv = ni.kind == 0;
    auto r = ModalFrame(600, drv ? 300 : 400, drv ? L"Nuevo driver" : L"Nuevo proceso", drv ? IC_DRIVER : IC_PROC);
    float x = r.left, y = r.top, w = RWd(r);
    G.text(drv ? L"Nombre del driver (será Nombre.sys y el servicio Nombre):" : L"Nombre del ejecutable:", RW(x, y, w, 22), F_SANS_S, T.dim); y += 24;
    Input(RW(x, y, w, 32), L"ni:name", ni.name, drv ? L"MiDriver" : L"cliente.exe"); y += 42;
    if (drv) {
        G.text(L"Empezar con:", RW(x, y, w, 22), F_SANS_S, T.dim); y += 24; float cx = x;
        for (auto [k, lbl] : std::vector<std::pair<std::wstring, std::wstring>>{ { L"", L"Driver mínimo" }, { L"ioctl", L"Driver con IOCTL" }, { L"rw", L"Lectura/escritura" } }) { std::wstring kk = k; cx += Chip(cx, y, L"ni:t:" + k, lbl, T.accent, ni.tmpl == k, [kk] { A.ni.tmpl = kk; }) + 8; }
    } else {
        G.text(L"Token del proceso:", RW(x, y, w, 22), F_SANS_S, T.dim); y += 24; float cx = x;
        for (auto k : { L"user", L"filtered", L"admin", L"low", L"system" }) { std::wstring kk = k; cx += Chip(cx, y, std::wstring(L"ni:p:") + k, presetName(k), presetColor(k), ni.preset == k, [kk] { A.ni.preset = kk; }) + 6; }
        y += 34;
        G.text(L"Usuario (solo informativo, aparece en el token):", RW(x, y, w, 22), F_SANS_S, T.dim); y += 24;
        Input(RW(x, y, w, 32), L"ni:user", ni.user, L"EQUIPO\\usuario"); y += 40;
        G.text(L"Los procesos de usuario comparten automáticamente los #define con CTL_CODE de los drivers y la cabecera común.", RC(x, y, r.right, y + 40), F_WRAP, T.faint, 1, AL_LEFT, false);
    }
    Button(RW(r.right - 120, r.bottom - 34, 120, 32), L"ni:ok", L"Crear", IC_ADD, [] {
        auto& n = A.ni;
        if (n.kind == 0) {
            const wchar_t* src = nullptr; for (auto& s : Snippets()) if (s.full && s.scope == 0 && ((n.tmpl == L"" && s.title == L"Driver mínimo") || (n.tmpl == L"ioctl" && s.title == L"Driver completo con IOCTL") || (n.tmpl == L"rw" && s.title == L"Driver de lectura/escritura"))) src = s.code.c_str();
            AddDriver(n.name, src ? src : L"#include <ntddk.h>\n");
        } else AddProcess(n.name, n.preset, n.preset == L"system" ? L"" : n.user, L"// Escribe aquí las llamadas de modo usuario (cada línea se ejecuta con ▶)\n");
        A.modal = Modal::None; A.focus = L"editor";
    }, L"", 1);
}
static void tokenModal() {
    int pi = A.ni.kind; if (pi < 0 || pi >= (int)A.sc.procs.size()) { A.modal = Modal::None; return; }
    auto& pd = A.sc.procs[pi]; df::Proc* p = DocProc(L"proc:" + std::to_wstring(pi));
    auto r = ModalFrame(760, 600, L"Token de " + pd.name, IC_KEY);
    float x = r.left, y = r.top, w = RWd(r);
    float cx = x;
    for (auto k : { L"user", L"filtered", L"admin", L"low", L"system" }) {
        std::wstring kk = k;
        cx += Chip(cx, y, std::wstring(L"tk:") + k, presetName(k), presetColor(k), pd.preset == k, [pi, kk] {
            A.sc.procs[pi].preset = kk; if (auto pp = DocProc(L"proc:" + std::to_wstring(pi))) { std::wstring u = pp->tok.user; A.w.applyTokenPreset(*pp, kk); if (kk != L"system" && !A.sc.procs[pi].user.empty()) pp->tok.user = A.sc.procs[pi].user; }
            ToastMsg(L"Token cambiado: " + presetName(kk) + L" (se aplica a las siguientes sentencias)");
        }) + 6;
    }
    y += 34;
    if (p) {
        auto& t = p->tok;
        std::wstring s = L"Usuario: " + t.user + L"  (" + t.userSid + L")\nIntegridad: " + df::IntegrityName(t.integrity) + (t.elevated ? L" · elevado" : L"") + (t.filteredAdmin ? L" · administrador filtrado por UAC" : L"") + L"\nSesión: " + std::to_wstring(t.session) + L" · AuthenticationId (LUID): " + df::hexw(t.authId) + L" · TokenId: " + df::hexw(t.tokenId) + L"\n\nGrupos:\n";
        for (auto& g : t.groups) { std::wstring a; if (g.attrs & 0x10) a = L"solo DENEGAR (filtrado)"; else if (g.attrs & 0x60) a = L"etiqueta de integridad"; else if (g.attrs & 0x4) a = L"habilitado"; else a = L"deshabilitado"; if ((g.attrs & 0xC0000000) == 0xC0000000) a += L", LogonId"; s += L"   " + df::SidName(g.sid) + L"   [" + a + L"]\n"; }
        s += L"\nPrivilegios:\n"; for (int pr : t.present) s += L"   " + df::PrivName(pr) + (t.privEnabled(pr) ? L"   (habilitado)" : L"   (deshabilitado)") + L"\n";
        auto tr = RC(x, y, r.right, r.bottom - 44);
        G.rfill(tr, 8, T.bg2); G.push(tr); G.text(s, RC(tr.left + 12, tr.top + 8, tr.right - 8, tr.bottom), F_WRAP_MONO, T.text, 1, AL_LEFT, false); G.pop();
    }
    G.text(L"El SRM compara estos SIDs, privilegios e integridad con el descriptor de seguridad de cada dispositivo.", RC(x, r.bottom - 30, r.right - 140, r.bottom), F_SANS_S, T.faint);
    Button(RW(r.right - 120, r.bottom - 34, 120, 32), L"tk:ok", L"Hecho", IC_CHECK, [] { A.modal = Modal::None; }, L"", 1);
}
void DrawModal() {
    switch (A.modal) {
    case Modal::Settings: settingsModal(); break;
    case Modal::Help: helpModal(); break;
    case Modal::Templates: templatesModal(); break;
    case Modal::EditField: editFieldModal(); break;
    case Modal::NewItem: newItemModal(); break;
    case Modal::Token: tokenModal(); break;
    case Modal::SaveTemplate: {
        auto r = ModalFrame(600, 340, L"Guardar como plantilla", IC_SAVE);
        Input(RW(r.left, r.top, RWd(r), 32), L"tpl:name", A.tplName, L"Título de la plantilla");
        Input(RW(r.left, r.top + 42, RWd(r), 140), L"tpl:desc", A.tplDesc, L"Descripción (qué enseña este escenario)", 0, true);
        Button(RW(r.right - 120, r.bottom - 34, 120, 32), L"tpl:ok", L"Guardar", IC_SAVE, [] { SaveUserTemplate(A.tplName, A.tplDesc); A.modal = Modal::None; A.focus.clear(); }, L"", 1);
        break;
    }
    case Modal::Message: {
        float h = std::min(A.H - 80, G.measureWrapH(A.message, F_WRAP, 560) + 120);
        auto r = ModalFrame(600, h, A.messageTitle, IC_INFO);
        G.text(A.message, RC(r.left, r.top, r.right, r.bottom - 40), F_WRAP, T.text, 1, AL_LEFT, false);
        Button(RW(r.right - 110, r.bottom - 34, 110, 32), L"msg:ok", L"Aceptar", 0, [] { A.modal = Modal::None; }, L"", 1);
        break;
    }
    case Modal::Confirm: {
        auto r = ModalFrame(560, 200, L"Confirmar", IC_WARN, T.warn);
        G.text(A.confirmText, RC(r.left, r.top, r.right, r.bottom - 40), F_WRAP, T.text, 1, AL_LEFT, false);
        Button(RW(r.right - 240, r.bottom - 34, 110, 32), L"cf:no", L"Cancelar", 0, [] { A.modal = Modal::None; });
        Button(RW(r.right - 120, r.bottom - 34, 120, 32), L"cf:ok", L"Aceptar", IC_CHECK, [] { auto f = A.confirmOk; A.modal = Modal::None; if (f) f(); }, L"Intro", 1);
        break;
    }
    case Modal::Palette: {
        auto cmds = Commands(); std::vector<int> idx;
        for (int i = 0; i < (int)cmds.size(); i++) if (A.paletteQ.empty() || icontains(cmds[i].first, A.paletteQ)) idx.push_back(i);
        A.paletteSel = clampv(A.paletteSel, 0, std::max(0, (int)idx.size() - 1));
        G.fill(RW(0, 0, A.W, A.H), 0x000000, 0.4f); HitAt(RW(0, 0, A.W, A.H), L"pal:bg", [] { A.modal = Modal::None; A.focus.clear(); }, L"", 0);
        float w = 620, h = 52 + std::min<size_t>(idx.size(), 12) * 30.f + 8;
        auto r = RW((A.W - w) / 2, 90, w, h);
        G.rfill(r, 12, T.panel); G.rstroke(r, 12, T.accent, 0.6f); HitAt(r, L"pal:frame", nullptr, L"", 0);
        Input(RW(r.left + 10, r.top + 10, w - 20, 32), L"palette", A.paletteQ, L"Escribe un comando…", IC_CMD);
        for (int k = 0; k < (int)idx.size() && k < 12; k++) {
            auto rr = RW(r.left + 8, r.top + 52 + k * 30.f, w - 16, 28); bool sel = k == A.paletteSel;
            if (sel || Hovered(L"pal:" + std::to_wstring(k))) G.rfill(rr, 6, sel ? T.sel : T.raised);
            G.text(cmds[idx[k]].first, RC(rr.left + 12, rr.top, rr.right - 8, rr.bottom), F_SANS, sel ? T.textHi : T.text);
            int kk = k; HitAt(rr, L"pal:" + std::to_wstring(k), [kk] { A.paletteSel = kk; RunPaletteSelection(); });
        }
        break;
    }
    case Modal::Context: {
        HitAt(RW(0, 0, A.W, A.H), L"ctx:bg", [] { A.modal = Modal::None; }, L"", 0);
        float w = 60; for (auto& c : A.ctx) w = std::max(w, G.measure(c.label, F_SANS) + 60);
        float h = A.ctx.size() * 30.f + 8, x = std::min(A.ctxX, A.W - w - 8), y = std::min(A.ctxY, A.H - h - 8);
        auto r = RW(x, y, w, h);
        G.rfill(RW(x + 3, y + 4, w, h), 8, T.shadow, 0.4f); G.rfill(r, 8, T.raised); G.rstroke(r, 8, T.borderHi);
        for (size_t i = 0; i < A.ctx.size(); i++) {
            auto rr = RW(x + 4, y + 4 + i * 30.f, w - 8, 28); std::wstring id = L"ctx:" + std::to_wstring(i);
            if (Hovered(id)) G.rfill(rr, 6, T.sel);
            if (A.ctx[i].icon) G.icon(A.ctx[i].icon, RW(rr.left + 6, rr.top, 20, 28), T.dim, 1, F_ICON_S);
            G.text(A.ctx[i].label, RC(rr.left + 32, rr.top, rr.right - 8, rr.bottom), F_SANS, T.text);
            auto act = A.ctx[i].act; HitAt(rr, id, [act] { A.modal = Modal::None; if (act) act(); });
        }
        break;
    }
    default: break;
    }
}
