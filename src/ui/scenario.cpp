// DriverForge — escenario (documentos), acciones y persistencia
#include "app.h"
#include <commdlg.h>
#include <shlobj.h>

// ---------------------------------------------------------------- documentos
static int docIndex(const std::wstring& id, const wchar_t* pre) { size_t n = wcslen(pre); if (id.compare(0, n, pre) != 0) return -1; return _wtoi(id.c_str() + n); }
bool DocIsDriver(const std::wstring& id) { return id.compare(0, 4, L"drv:") == 0; }
std::wstring* DocText(const std::wstring& id) {
    int i;
    if ((i = docIndex(id, L"drv:")) >= 0 && i < (int)A.sc.drivers.size()) return &A.sc.drivers[i].source;
    if ((i = docIndex(id, L"proc:")) >= 0 && i < (int)A.sc.procs.size()) return &A.sc.procs[i].script;
    if (id == L"hdr") return &A.sc.header;
    return nullptr;
}
std::wstring DocTitle(const std::wstring& id) {
    int i;
    if ((i = docIndex(id, L"drv:")) >= 0 && i < (int)A.sc.drivers.size()) return A.sc.drivers[i].name + L".c";
    if ((i = docIndex(id, L"proc:")) >= 0 && i < (int)A.sc.procs.size()) return A.sc.procs[i].name;
    if (id == L"hdr") return L"comun.h";
    return L"";
}
df::Drv* DocDriver(const std::wstring& id) { int i = docIndex(id, L"drv:"); if (i < 0 || i >= (int)A.sc.drivers.size()) return nullptr; auto d = A.w.drv(A.sc.drivers[i].name); return d.get(); }
df::Proc* DocProc(const std::wstring& id) {
    int i = docIndex(id, L"proc:"); if (i < 0 || i >= (int)A.sc.procs.size()) return nullptr;
    for (auto& p : A.w.procs) if (p->pid != 4 && ieq(p->name, A.sc.procs[i].name)) return p.get();
    return nullptr;
}
static void reparseProc(df::Proc& p) {
    int nextLine = (p.unit && p.pc < p.unit->scriptLines.size()) ? p.unit->scriptLines[p.pc] : 0x7FFFFFFF;
    bool started = p.pc > 0;
    auto st = p.stmtStatus; auto oldLines = p.unit ? p.unit->scriptLines : std::vector<int>();
    size_t pc = p.pc;
    // reanaliza sin perder el estado (variables, handles…)
    df::World& w = A.w;
    std::wstring pre = w.sharedHeader;
    for (auto& d : w.drvs) for (auto& l : splitw(d->source, L'\n')) { auto t = trimw(l); if (startsw(t, L"#define") && (t.find(L"CTL_CODE") != std::wstring::npos || t.find(L"IOCTL_") != std::wstring::npos)) pre += L"\n" + t; }
    auto preU = df::ParseUnit(pre, false, w.shared.get(), false);
    p.unit = df::ParseUnit(p.script, true, preU.get(), false);
    if (!started) { p.pc = 0; p.stmtStatus.assign(p.unit->script.size(), L""); return; }
    size_t npc = 0; while (npc < p.unit->scriptLines.size() && p.unit->scriptLines[npc] < nextLine) npc++;
    p.pc = std::min(npc, p.unit->script.size());
    std::vector<std::wstring> ns(p.unit->script.size(), L"");
    for (size_t i = 0; i < p.pc && i < ns.size(); i++) ns[i] = L"ok";
    for (size_t i = 0; i < oldLines.size() && i < st.size(); i++) for (size_t j = 0; j < ns.size(); j++) if (p.unit->scriptLines[j] == oldLines[i] && j < p.pc) ns[j] = st[i];
    p.stmtStatus = ns; (void)pc;
    if (p.finished && p.pc < p.unit->script.size()) p.finished = false;
}
void DocChanged(const std::wstring& id) {
    int i;
    if ((i = docIndex(id, L"drv:")) >= 0) { if (auto d = DocDriver(id)) { d->source = A.sc.drivers[i].source; if (!d->loaded) d->unit.reset(); } for (auto& p : A.w.procs) if (p->pid != 4) reparseProc(*p); }
    else if ((i = docIndex(id, L"proc:")) >= 0) { if (auto p = DocProc(id)) { p->script = A.sc.procs[i].script; reparseProc(*p); } }
    else if (id == L"hdr") { A.w.sharedHeader = A.sc.header; A.w.rebuildShared(); for (auto& p : A.w.procs) if (p->pid != 4) reparseProc(*p); }
}
void SelectDoc(const std::wstring& id) {
    if (!DocText(id)) return;
    A.curDoc = id; A.focus = L"editor"; A.acOpen = false;
    int i = docIndex(id, L"proc:"); if (i >= 0) A.runProc = i;
}
static std::wstring uniqueName(const std::wstring& base, bool driver) {
    auto exists = [&](const std::wstring& n) { if (driver) { for (auto& d : A.sc.drivers) if (ieq(d.name, n)) return true; } else for (auto& p : A.sc.procs) if (ieq(p.name, n)) return true; return false; };
    if (!exists(base)) return base;
    std::wstring stem = base, ext; size_t dot = base.rfind(L'.'); if (!driver && dot != std::wstring::npos) { stem = base.substr(0, dot); ext = base.substr(dot); }
    for (int k = 2;; k++) { std::wstring n = stem + std::to_wstring(k) + ext; if (!exists(n)) return n; }
}
void AddDriver(const std::wstring& name0, const std::wstring& src) {
    std::wstring name; for (wchar_t c : name0) if (iswalnum(c) || c == L'_') name += c; if (name.empty()) name = L"MiDriver";
    name = uniqueName(name, true);
    A.sc.drivers.push_back({ name, src });
    A.w.addDriver(name, src);
    SelectDoc(L"drv:" + std::to_wstring(A.sc.drivers.size() - 1));
}
void AddProcess(const std::wstring& name0, const std::wstring& preset, const std::wstring& user, const std::wstring& script) {
    std::wstring name = trimw(name0); if (name.empty()) name = L"cliente.exe"; if (!iends(name, L".exe")) name += L".exe";
    name = uniqueName(name, false);
    ProcDef pd; pd.name = name; pd.preset = preset; pd.user = user; pd.script = script; A.sc.procs.push_back(pd);
    auto p = A.w.createProcess(name, preset);
    if (!user.empty() && preset != L"system") { p->tok.user = user; }
    p->script = script; A.w.resetScript(*p);
    SelectDoc(L"proc:" + std::to_wstring(A.sc.procs.size() - 1));
}
void RemoveDoc(const std::wstring& id) {
    int i;
    if ((i = docIndex(id, L"drv:")) >= 0 && i < (int)A.sc.drivers.size()) A.sc.drivers.erase(A.sc.drivers.begin() + i);
    else if ((i = docIndex(id, L"proc:")) >= 0 && i < (int)A.sc.procs.size()) A.sc.procs.erase(A.sc.procs.begin() + i);
    RebuildWorld();
    A.curDoc = !A.sc.drivers.empty() ? L"drv:0" : !A.sc.procs.empty() ? L"proc:0" : L"hdr";
}
void RebuildWorld() {
    A.w.Reset(false);
    A.w.sharedHeader = A.sc.header; A.w.rebuildShared();
    for (auto& d : A.sc.drivers) A.w.addDriver(d.name, d.source);
    for (auto& pd : A.sc.procs) {
        auto p = A.w.createProcess(pd.name, pd.preset.empty() ? L"user" : pd.preset);
        if (!pd.user.empty() && pd.preset != L"system") p->tok.user = pd.user;
        p->script = pd.script; A.w.resetScript(*p);
    }
    A.flowOp = -1; A.flowAnimating = false; A.autoRun = false; A.selObj = 0; A.selField = -1;
    if (A.runProc >= (int)A.sc.procs.size()) A.runProc = A.sc.procs.empty() ? -1 : 0;
    if (A.runProc < 0 && !A.sc.procs.empty()) A.runProc = 0;
    for (auto& b : A.boxes) b.second.bornAt = 0;
    Invalidate();
}
std::wstring BoxKey(const df::Obj& o) { return o.schema + L"@" + df::hexw(o.addr, 16, false); }

// ---------------------------------------------------------------- flujo / acciones
void OnNewOps(size_t before) {
    if (A.w.ops.size() <= before) return;
    A.flowOp = (int)before; A.flowStart = A.now(); A.flowAnimating = true; A.flowStepsShown = 1; A.flowSel = -1;
    // si hay varias operaciones nuevas se muestran todas; la animación recorre la primera y luego las siguientes
    extern std::vector<int> g_flowQueue; g_flowQueue.clear();
    for (size_t i = before + 1; i < A.w.ops.size(); i++) g_flowQueue.push_back((int)i);
    for (size_t i = before; i < A.w.ops.size(); i++) for (auto& s : A.w.ops[i].steps) if (s.kind >= 3) { if (s.layer == L"Compilador") A.bottomTab = 0; }
}
std::vector<int> g_flowQueue;
static df::Proc* runProcPtr(int pi) {
    if (pi < 0) pi = A.runProc;
    if (pi < 0 && !A.sc.procs.empty()) pi = 0;
    if (pi < 0) return nullptr;
    A.runProc = pi;
    return DocProc(L"proc:" + std::to_wstring(pi));
}
void ActLoadDriver(int i) {
    if (i < 0 || i >= (int)A.sc.drivers.size()) return;
    auto d = DocDriver(L"drv:" + std::to_wstring(i)); if (!d) return;
    d->source = A.sc.drivers[i].source;
    size_t before = A.w.ops.size();
    bool ok = A.w.loadDriver(*d);
    OnNewOps(before);
    for (auto& p : A.w.procs) if (p->pid != 4 && p->pc == 0) reparseProc(*p);
    if (ok) ToastMsg(L"Driver " + d->name + L" cargado (DriverEntry → " + df::NtStatusText(d->lastEntryStatus) + L")", T.ok);
    else if (A.w.bsod.active) ToastMsg(L"Pantallazo azul durante DriverEntry", T.danger);
    else ToastMsg(L"El driver " + d->name + L" no se pudo cargar: mira el panel de flujo", T.danger);
}
void ActUnloadDriver(int i) {
    auto d = DocDriver(L"drv:" + std::to_wstring(i)); if (!d) return;
    size_t before = A.w.ops.size();
    A.w.unloadDriver(*d);
    OnNewOps(before);
}
void ActStep(int pi) {
    df::Proc* p = runProcPtr(pi);
    if (!p) { ToastMsg(L"No hay procesos: añade uno desde el panel izquierdo", T.warn); A.autoRun = false; return; }
    if (A.w.bsod.active) { A.autoRun = false; return; }
    if (p->finished || p->crashed || p->hung) { A.autoRun = false; ToastMsg(p->name + (p->finished ? L" ya terminó: reinícialo para volver a ejecutar" : p->crashed ? L" se cerró por una excepción" : L" está colgado"), T.warn); return; }
    size_t before = A.w.ops.size();
    // Antes de la primera sentencia se cargan los drivers que aún no lo estén (como haría «sc start»):
    // así CreateFile encuentra el dispositivo y el flujo completo es visible desde el primer ▶.
    if (p->pc == 0) {
        for (size_t i = 0; i < A.sc.drivers.size(); i++) {
            df::Drv* d = DocDriver(L"drv:" + std::to_wstring(i));
            if (d && !d->loaded && !d->failed && !d->zombie) {
                d->source = A.sc.drivers[i].source;
                bool ok = A.w.loadDriver(*d);
                ToastMsg(ok ? L"Driver " + d->name + L" cargado automáticamente (sc start) antes de ejecutar " + p->name : L"No se pudo cargar " + d->name + L": mira el flujo", ok ? T.ok : T.danger);
                if (A.w.bsod.active) { OnNewOps(before); A.autoRun = false; return; }
            }
        }
        reparseProc(*p);
    }
    int line = p->unit && p->pc < p->unit->scriptLines.size() ? p->unit->scriptLines[p->pc] : 0;
    bool more = A.w.stepScript(*p);
    OnNewOps(before);
    if (A.w.ops.size() == before && line) {
        // sentencia sin E/S: se registra brevemente en la consola del flujo
    }
    if (!more) A.autoRun = false;
    int di = 0; for (size_t i = 0; i < A.sc.procs.size(); i++) if (DocProc(L"proc:" + std::to_wstring(i)) == p) di = (int)i;
    if (A.st.autoFollow && A.curDoc != L"proc:" + std::to_wstring(di) && !DocIsDriver(A.curDoc)) SelectDoc(L"proc:" + std::to_wstring(di));
}
void ActRunAll(int pi) {
    df::Proc* p = runProcPtr(pi);
    if (!p || p->finished || p->crashed || p->hung || A.w.bsod.active) { ActStep(pi); return; }
    A.autoRun = true; A.autoNext = A.now();
}
void ActResetProc(int pi) {
    df::Proc* p = DocProc(L"proc:" + std::to_wstring(pi)); if (!p) return;
    size_t before = A.w.ops.size();
    if (!p->handles.empty() && !A.w.bsod.active) {
        A.w.beginOp(p->name + L": reinicio del proceso", L"proc:" + p->name, 0);
        std::vector<u64> hs; for (auto& h : p->handles) hs.push_back(h.first);
        try { for (u64 h : hs) df::CloseHandleInternal(A.w, *p, h, true); } catch (...) {}
        A.w.endOp(0, L"handles cerrados", false);
    }
    A.w.resetScript(*p);
    OnNewOps(before);
    ToastMsg(p->name + L" vuelve a empezar desde la primera sentencia");
}
void ActResetAll() { RebuildWorld(); ToastMsg(L"Simulación reiniciada (sistema limpio, drivers sin cargar)"); }

void ApplyFix(int op, int step, int fix) {
    if (op < 0 || op >= (int)A.w.ops.size()) return;
    auto& o = A.w.ops[op]; if (step < 0 || step >= (int)o.steps.size()) return;
    auto& s = o.steps[step]; if (fix < 0 || fix >= (int)s.fixes.size()) return;
    auto f = s.fixes[fix];
    std::wstring doc = o.doc; int line = o.line; std::wstring title = o.title;
    if (!f.apply || !f.apply(A.w)) { ToastMsg(L"No se pudo aplicar el arreglo", T.danger); return; }
    ToastMsg(L"Arreglo aplicado: " + f.label, T.ok);
    // repetir la operación que falló, sin empezar de cero
    if (doc.compare(0, 5, L"proc:") == 0) {
        std::wstring pn = doc.substr(5);
        for (size_t i = 0; i < A.sc.procs.size(); i++) if (ieq(A.sc.procs[i].name, pn)) {
            df::Proc* p = DocProc(L"proc:" + std::to_wstring(i)); if (!p || !p->unit) break;
            size_t k = 0; while (k < p->unit->scriptLines.size() && p->unit->scriptLines[k] < line) k++;
            if (k < p->unit->script.size()) { p->pc = k; p->crashed = p->hung = false; p->finished = false; A.runProc = (int)i; ActStep((int)i); }
            break;
        }
    } else if (doc.compare(0, 4, L"drv:") == 0 && title.compare(0, 8, L"sc start") == 0) {
        for (size_t i = 0; i < A.sc.drivers.size(); i++) if (L"drv:" + A.sc.drivers[i].name == doc) ActLoadDriver((int)i);
    }
}

// ---------------------------------------------------------------- persistencia (.dfs = JSON)
static std::string q(const std::wstring& s) { return "\"" + jsonEsc(s) + "\""; }
bool SaveScenario(const std::wstring& path, const Scenario& s) {
    std::string j = "{\n  \"format\": \"DriverForge.scenario\",\n  \"version\": 1,\n";
    j += "  \"name\": " + q(s.name) + ",\n  \"notes\": " + q(s.notes) + ",\n  \"header\": " + q(s.header) + ",\n";
    j += "  \"drivers\": [";
    for (size_t i = 0; i < s.drivers.size(); i++) j += std::string(i ? ",\n    " : "\n    ") + "{ \"name\": " + q(s.drivers[i].name) + ", \"source\": " + q(s.drivers[i].source) + " }";
    j += "\n  ],\n  \"processes\": [";
    for (size_t i = 0; i < s.procs.size(); i++) j += std::string(i ? ",\n    " : "\n    ") + "{ \"name\": " + q(s.procs[i].name) + ", \"token\": " + q(s.procs[i].preset) + ", \"user\": " + q(s.procs[i].user) + ", \"script\": " + q(s.procs[i].script) + " }";
    j += "\n  ],\n  \"layout\": {";
    bool first = true;
    for (auto& b : A.boxes) if (b.second.placed) { char t[96]; snprintf(t, 96, "[%.0f, %.0f]", b.second.x, b.second.y); j += std::string(first ? "\n    " : ",\n    ") + q(b.first) + ": " + t; first = false; }
    j += "\n  }\n}\n";
    return writeFileBytes(path, j.data(), j.size());
}
bool LoadScenario(const std::wstring& path, Scenario& s) {
    std::vector<u8> b; if (!readFileBytes(path, b)) return false;
    JVal v; if (!jsonParse(std::string(b.begin(), b.end()), v)) return false;
    if (v.str(L"format") != L"DriverForge.scenario") return false;
    s = Scenario(); s.name = v.str(L"name", L"Escenario"); s.notes = v.str(L"notes"); s.header = v.str(L"header");
    if (auto d = v.get(L"drivers")) for (auto& x : d->a) s.drivers.push_back({ x.str(L"name"), x.str(L"source") });
    if (auto p = v.get(L"processes")) for (auto& x : p->a) { ProcDef pd; pd.name = x.str(L"name"); pd.preset = x.str(L"token", L"user"); pd.user = x.str(L"user"); pd.script = x.str(L"script"); s.procs.push_back(pd); }
    if (auto l = v.get(L"layout")) for (auto& kv : l->o) if (kv.second.a.size() == 2) s.layout[kv.first] = { (float)kv.second.a[0].n, (float)kv.second.a[1].n };
    return true;
}
static void applyLayout() {
    for (auto& kv : A.sc.layout) { auto& b = A.boxes[kv.first]; b.x = kv.second.first; b.y = kv.second.second; b.placed = true; b.pinned = true; }
}
static std::wstring fileDialog(bool save, const std::wstring& def) {
    wchar_t buf[MAX_PATH] = {}; wcsncpy(buf, def.c_str(), MAX_PATH - 1);
    OPENFILENAMEW o{ sizeof(o) }; o.hwndOwner = A.hwnd; o.lpstrFilter = L"Escenario DriverForge (*.dfs)\0*.dfs\0Todos los archivos\0*.*\0"; o.lpstrFile = buf; o.nMaxFile = MAX_PATH; o.lpstrDefExt = L"dfs";
    std::wstring dir = DocsDir(); o.lpstrInitialDir = dir.c_str();
    o.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (!(save ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o))) return L"";
    return buf;
}
void ScenarioSaveDialog(bool saveAs) {
    std::wstring p = A.sc.file;
    if (p.empty() || saveAs) { std::wstring nm; for (wchar_t c : A.sc.name) nm += (iswalnum(c) || c == L'-' || c == L'_') ? c : L'_'; p = fileDialog(true, nm + L".dfs"); if (p.empty()) return; }
    if (SaveScenario(p, A.sc)) { A.sc.file = p; ToastMsg(L"Escenario guardado", T.ok, p); } else ToastMsg(L"No se pudo guardar el escenario", T.danger);
}
void ScenarioOpenDialog() {
    std::wstring p = fileDialog(false, L""); if (p.empty()) return;
    Scenario s; if (!LoadScenario(p, s)) { ShowMessage(L"No se pudo abrir", L"El archivo no es un escenario de DriverForge válido:\n" + p); return; }
    A.sc = s; A.sc.file = p; A.boxes.clear(); applyLayout(); A.ed.clear();
    RebuildWorld(); A.curDoc = !A.sc.drivers.empty() ? L"drv:0" : !A.sc.procs.empty() ? L"proc:0" : L"hdr";
    ToastMsg(L"Escenario abierto: " + A.sc.name, T.ok);
}
void LoadTemplate(const Template& t) {
    A.sc = t.sc; A.sc.file.clear(); A.boxes.clear(); A.ed.clear(); applyLayout();
    RebuildWorld();
    A.curDoc = !A.sc.drivers.empty() ? L"drv:0" : !A.sc.procs.empty() ? L"proc:0" : L"hdr";
    A.runProc = A.sc.procs.empty() ? -1 : 0;
    A.camX = -40; A.camY = -40; A.zoom = A.tZoom = 0.85f;
}
void SaveUserTemplate(const std::wstring& title, const std::wstring& desc) {
    Scenario s = A.sc; s.name = title.empty() ? A.sc.name : title; s.notes = desc;
    std::wstring nm; for (wchar_t c : s.name) nm += (iswalnum(c) || c == L'-' || c == L'_') ? c : L'_';
    std::wstring p = TemplatesDir() + L"\\" + nm + L".dfs";
    if (SaveScenario(p, s)) {
        Template t; t.title = s.name; t.desc = desc; t.sc = s; t.user = true; t.file = p;
        auto& v = Templates(); v.erase(std::remove_if(v.begin(), v.end(), [&](const Template& x) { return x.user && ieq(x.file, p); }), v.end()); v.push_back(t);
        ToastMsg(L"Plantilla guardada: " + s.name, T.ok, p);
    } else ToastMsg(L"No se pudo guardar la plantilla", T.danger);
}

// ---------------------------------------------------------------- autodiagnóstico sin interfaz (--selftest <carpeta> [--build])
int RunSelfTest(const std::wstring& dir, bool build) {
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    std::wstring logTxt; std::string json = "{\n  \"app\": \"DriverForge " + w8(APP_VERSION) + "\",\n  \"templates\": [\n";
    auto L = [&](const std::wstring& s) { logTxt += s + L"\r\n"; };
    int fails = 0; bool first = true;
    for (auto& t : Templates()) {
        if (t.user) continue;
        LoadTemplate(t);
        L(L"=== " + t.title);
        std::string ops;
        for (size_t i = 0; i < A.sc.drivers.size(); i++) { size_t b = A.w.ops.size(); ActLoadDriver((int)i); (void)b; }
        for (size_t i = 0; i < A.sc.procs.size(); i++) { df::Proc* p = DocProc(L"proc:" + std::to_wstring(i)); if (!p) continue; int guard = 0; while (A.w.stepScript(*p) && ++guard < 500) {} }
        for (auto& o : A.w.ops) {
            bool bsod = false; for (auto& s : o.steps) if (s.kind == 4) bsod = true;
            L(std::wstring(bsod ? L"  [BSOD] " : o.failed ? L"  [FALLO] " : L"  [ok] ") + o.title + L" -> " + o.result);
            for (auto& s : o.steps) if (s.kind >= 3) L(L"        " + s.layer + L": " + s.title);
        }
        for (auto& p : A.w.procs) if (p->pid != 4) for (auto& l : p->console) if (!l.empty()) L(L"  > " + l);
        for (auto& l : A.w.dbgOut) L(L"  dbg " + trim(l));
        // dibujado de cajas (sin ventana): construir la vista de todos los objetos
        size_t fields = 0; for (auto& kv : A.w.objs) fields += df::ViewObject(A.w, kv.second).size();
        std::wstring pdfErr; bool pdf = ExportScenarioPdf(dir + L"\\" + std::to_wstring(&t - &Templates()[0]) + L".pdf", pdfErr);
        json += std::string(first ? "" : ",\n") + "    { \"title\": \"" + jsonEsc(t.title) + "\", \"ops\": " + std::to_string(A.w.ops.size()) + ", \"objects\": " + std::to_string(A.w.objs.size()) +
            ", \"fields\": " + std::to_string(fields) + ", \"bsod\": " + (A.w.bsod.active ? "\"" + jsonEsc(A.w.bsod.name) + "\"" : std::string("null")) + ", \"pdf\": " + (pdf ? "true" : "false") + " }";
        first = false;
        if (!pdf) { fails++; L(L"  PDF: " + pdfErr); }
    }
    json += "\n  ],\n";
    std::vector<std::wstring> tl; Toolchain tc = DetectToolchain(tl);
    for (auto& l : tl) L(L"toolchain: " + l);
    json += "  \"toolchain\": \"" + jsonEsc(tc.kind ? tc.desc : L"ninguno") + "\",\n";
    bool built = false;
    if (build && tc.kind && !Templates().empty()) {
        built = BuildDriver(L"Hello", Templates()[0].sc.drivers[0].source, L"", dir + L"\\build_Hello", [&](const std::wstring& s) { L(L"build: " + s); });
        BuildClient(L"cliente.exe", Templates()[0].sc.procs[0].script, L"", L"#define IOCTL_HELLO_ECO CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_ANY_ACCESS)\n", dir + L"\\build_cliente", [&](const std::wstring& s) { L(L"build: " + s); });
    }
    json += "  \"build\": " + std::string(build ? (built ? "\"ok\"" : "\"fallo\"") : "\"no solicitado\"") + ",\n  \"failures\": " + std::to_string(fails) + "\n}\n";
    writeFileBytes(dir + L"\\selftest.json", json.data(), json.size());
    writeFileUtf8(dir + L"\\selftest.log", logTxt, true);
    return fails;
}
