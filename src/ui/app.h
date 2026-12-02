// DriverForge — estado de la aplicación y contratos de la interfaz
#pragma once
#include "render.h"
#include "../core/io.h"

enum : wchar_t {
    IC_SEARCH = 0xE721, IC_REFRESH = 0xE72C, IC_PAUSE = 0xE769, IC_PLAY = 0xE768, IC_SETTINGS = 0xE713, IC_SAVE = 0xE74E, IC_OPEN = 0xE8E5, IC_ZIN = 0xE8A3, IC_ZOUT = 0xE71F,
    IC_PIN = 0xE718, IC_UNPIN = 0xE77A, IC_UP = 0xE70E, IC_DOWN = 0xE70D, IC_RIGHT = 0xE76C, IC_INFO = 0xE946, IC_WARN = 0xE7BA, IC_LOCK = 0xE72E, IC_LINK = 0xE71B,
    IC_SUN = 0xE706, IC_MOON = 0xE708, IC_CMD = 0xE756, IC_CLOSE = 0xE8BB, IC_BUG = 0xEBE8, IC_FIT = 0xE740, IC_COPY = 0xE8C8, IC_CHIP = 0xE950, IC_DOWNLOAD = 0xE896,
    IC_FOLDER = 0xE8B7, IC_PAGE = 0xE7C3, IC_LIST = 0xE8FD, IC_LAYOUT = 0xE8A9, IC_UNDO = 0xE7A7, IC_EDIT = 0xE70F, IC_GRAPH = 0xE9F9, IC_KEY = 0xE8D7, IC_CHECK = 0xE73E,
    IC_CROSS = 0xE711, IC_TREE = 0xE8F1, IC_ADD = 0xE710, IC_DELETE = 0xE74D, IC_NEXT = 0xE893, IC_STOP = 0xE71A, IC_CODE = 0xE943, IC_BUILD = 0xE90F, IC_CERT = 0xEB95,
    IC_PROC = 0xE7EF, IC_DRIVER = 0xE964, IC_HEADER = 0xE8A5, IC_TEMPLATE = 0xE8F4, IC_PDF = 0xEA90, IC_STEP = 0xE893, IC_RUNALL = 0xE7F6, IC_RESET = 0xE777, IC_LIGHT = 0xE82F,
    IC_FLOW = 0xE8AB, IC_SHIELD = 0xEA18, IC_USER = 0xE77B, IC_ADMIN = 0xE7EF, IC_HELP = 0xE897, IC_MAGIC = 0xE945, IC_FILTER = 0xE71C, IC_EYE = 0xE7B3, IC_TERMINAL = 0xE756,
};

enum class Modal { None, Settings, Palette, Context, Message, EditField, NewItem, Templates, Help, Confirm, Token, SaveTemplate };

struct Hit {
    D2D1_RECT_F r{}; std::wstring id, tip; int cursor = 0; // 0 flecha, 1 mano, 2 mover, 3 texto, 4 ↔, 5 ↕
    std::function<void()> click, dbl, rclick, dragEnd;
    std::function<void(float, float)> drag;
    std::function<void(float)> wheel;
    std::function<void(const std::wstring&)> drop;      // soltar un fragmento arrastrado
};
struct Toast { std::wstring text, path; double t = 0; u32 color = 0; };
struct CtxItem { std::wstring label; wchar_t icon = 0; std::function<void()> act; };

struct Settings {
    bool dark = true; float codeSize = 13.f; float animSpeed = 1.f; bool showHeaders = false, showDead = true, showSystem = false, showDriverExt = false, autoFollow = true;
    float sideW = 230, editorW = 620, flowW = 410, bottomH = 230; std::wstring defaultPreset = L"user";
    std::wstring toolchain = L"auto", mingwDir, signer = L"DriverForge Test Signing", outDir;
    bool addToRoot = false;
    void load(); void save();
};

// Definición del escenario (fuente de verdad de los documentos)
struct ProcDef { std::wstring name, preset = L"user", user, script; };
struct DrvDef { std::wstring name, source; };
struct Scenario {
    std::wstring name = L"Escenario sin título", file, notes, header;
    std::vector<DrvDef> drivers; std::vector<ProcDef> procs;
    std::map<std::wstring, std::pair<float, float>> layout; // posición de cajas por clave estable
};

struct EdState { size_t caret = 0, anchor = std::wstring::npos; float sy = 0, sx = 0; std::vector<std::pair<std::wstring, size_t>> undo, redo; double lastEdit = 0; bool dirty = false; };
struct BoxUi { float x = 0, y = 0, h = 0; bool placed = false, collapsed = false, showAll = false, codeOpen = false, pinned = false, hidden = false; double bornAt = 0, changedAt = 0; };
struct EditFieldState { u64 obj = 0; std::wstring field, text, type, err, boxKey; u64 orig = 0; u32 off = 0, size = 8; bool isPtr = false, sddl = false; std::vector<std::pair<std::wstring, u64>> flags; std::vector<std::pair<std::wstring, u64>> choices; };
struct NewItemState { int kind = 0; std::wstring name, preset = L"user", user = L"DESKTOP-7Q2M4KD\\alumno", tmpl; };
struct Snippet { std::wstring group, title, desc, code; int scope = 0; /*0 driver, 1 proceso, 2 ambos*/ bool full = false; };
struct Template { std::wstring title, desc; Scenario sc; bool user = false; std::wstring file; };
struct ApiSig { std::wstring name, ret, desc; std::vector<std::pair<std::wstring, std::wstring>> params; std::vector<std::vector<std::wstring>> sugg; int scope = 0; };

struct App {
    HWND hwnd = nullptr; float W = 1600, H = 960;
    float mx = 0, my = 0; std::wstring hoverId, pressId; bool down = false, dragging = false; float downX = 0, downY = 0, lastX = 0, lastY = 0;
    Hit pressHit; double hoverSince = 0; std::wstring tipText; std::vector<Hit> hits;
    std::wstring focus; std::map<std::wstring, size_t> caret; size_t selAnchor = std::wstring::npos;
    // arrastre de fragmentos
    std::wstring dragSnippet; bool draggingSnippet = false;
    // modelo
    df::World w; Scenario sc;
    std::wstring curDoc = L"drv:0";        // "drv:<i>", "proc:<i>", "hdr"
    std::map<std::wstring, EdState> ed;
    // lienzo
    std::map<std::wstring, BoxUi> boxes;   // clave estable → estado
    u64 selObj = 0; int selField = -1; float camX = -40, camY = -40, zoom = 0.85f, tCamX = 0, tCamY = 0, tZoom = 1; bool camAnim = false;
    int canvasTab = 0; std::wstring nsPath = L"\\"; std::wstring nsSel; float nsScroll = 0;
    // flujo
    int flowOp = -1; float flowScroll = 0; double flowStart = 0; int flowStepsShown = 9999; bool flowAnimating = false; int flowSel = -1;
    // ejecución automática
    bool autoRun = false; double autoNext = 0; int runProc = -1;
    // panel inferior
    int bottomTab = 0; float bottomScroll = 0; float sideScroll = 0, snipScroll = 0; std::wstring snipFilter;
    std::vector<std::wstring> buildLog; bool building = false; std::wstring lastBuildDir;
    // modales
    Settings st; Modal modal = Modal::None; std::wstring message, messageTitle; std::vector<CtxItem> ctx; float ctxX = 0, ctxY = 0;
    std::wstring paletteQ; int paletteSel = 0; EditFieldState ef; NewItemState ni; std::wstring confirmText; std::function<void()> confirmOk; std::wstring tplName, tplDesc;
    std::vector<Toast> toasts;
    // autocompletado
    bool acOpen = false; std::vector<std::pair<std::wstring, std::wstring>> acItems; int acSel = 0; size_t acStart = 0; std::wstring sigTip; int sigParam = -1;
    bool quit = false;
    double now() const { return GetTickCount64() / 1000.0; }
};
extern App A;
using df::splitw; using df::trimw; using df::startsw; using df::lowerw; using df::upperw; using df::joinw;

// Infraestructura
void Invalidate();
void UI(std::function<void()> f);
void Bg(std::function<void()> f);
void ToastMsg(const std::wstring& t, u32 color = 0, const std::wstring& path = L"");
void CopyText(const std::wstring& s);
std::wstring PasteText();
void OpenFolderSelect(const std::wstring& path);
std::wstring DocsDir();
std::wstring TemplatesDir();

// Widgets
void AddHit(const Hit& h);
Hit& HitAt(const D2D1_RECT_F& r, const std::wstring& id, std::function<void()> click = nullptr, const std::wstring& tip = L"", int cursor = 1);
bool Hovered(const std::wstring& id);
bool Button(const D2D1_RECT_F& r, const std::wstring& id, const std::wstring& label, wchar_t icon, std::function<void()> click, const std::wstring& tip = L"", int style = 0, bool enabled = true, bool active = false);
void IconButton(const D2D1_RECT_F& r, const std::wstring& id, wchar_t icon, std::function<void()> click, const std::wstring& tip, bool active = false, u32 color = 0, bool enabled = true);
float Chip(float x, float y, const std::wstring& id, const std::wstring& label, u32 color, bool active, std::function<void()> click, const std::wstring& tip = L"");
void Input(const D2D1_RECT_F& r, const std::wstring& id, std::wstring& text, const std::wstring& placeholder, wchar_t icon = 0, bool multiline = false);
void Tabs(const D2D1_RECT_F& r, const std::wstring& id, const std::vector<std::wstring>& items, int& sel, std::function<void(int)> onSel = nullptr);
void Toggle(const D2D1_RECT_F& r, const std::wstring& id, const std::wstring& label, bool& v, std::function<void()> changed = nullptr);
void Pill(const D2D1_RECT_F& r, const std::wstring& t, u32 c, bool filled = false);
void Scrollbar(const D2D1_RECT_F& r, const std::wstring& id, float& scroll, float content, float view);
void EmptyState(const D2D1_RECT_F& r, wchar_t icon, const std::wstring& title, const std::wstring& body);
void ShowMessage(const std::wstring& title, const std::wstring& msg);
void Confirm(const std::wstring& text, std::function<void()> ok);
D2D1_RECT_F ModalFrame(float w, float h, const std::wstring& title, wchar_t ic = 0, u32 accent = 0);

// Escenario / documentos (scenario.cpp)
void RebuildWorld();                         // Reset del mundo a partir del escenario
std::wstring* DocText(const std::wstring& id);
std::wstring DocTitle(const std::wstring& id);
bool DocIsDriver(const std::wstring& id);
df::Drv* DocDriver(const std::wstring& id);
df::Proc* DocProc(const std::wstring& id);
void DocChanged(const std::wstring& id);
void SelectDoc(const std::wstring& id);
void AddDriver(const std::wstring& name, const std::wstring& src);
void AddProcess(const std::wstring& name, const std::wstring& preset, const std::wstring& user, const std::wstring& script);
void RemoveDoc(const std::wstring& id);
bool SaveScenario(const std::wstring& path, const Scenario& s);
bool LoadScenario(const std::wstring& path, Scenario& s);
void ScenarioSaveDialog(bool saveAs);
void ScenarioOpenDialog();
void LoadTemplate(const Template& t);
std::vector<Template>& Templates();
void SaveUserTemplate(const std::wstring& title, const std::wstring& desc);
const std::vector<Snippet>& Snippets();
const std::vector<ApiSig>& ApiSigs();
const ApiSig* FindSig(const std::wstring& n);
std::wstring BoxKey(const df::Obj& o);
// Acciones
void ActLoadDriver(int i);
void ActUnloadDriver(int i);
void ActStep(int proc = -1);
void ActRunAll(int proc = -1);
void ActResetProc(int proc);
void ActResetAll();
void ActBuild(int driver);
void ActBuildClient(int proc);
void ActPdf();
void FocusObj(u64 addr);
void FitCanvas();
void ApplyFix(int op, int step, int fix);
void OnNewOps(size_t before);

// Vistas
void DrawSidebar(const D2D1_RECT_F& r);
void DrawEditor(const D2D1_RECT_F& r);
void DrawCanvas(const D2D1_RECT_F& r);
void DrawFlow(const D2D1_RECT_F& r);
void DrawBottom(const D2D1_RECT_F& r);
void DrawModal();
void DrawBsod();
void DrawGraphWorld(bool interactive, const D2D1_RECT_F& vw, float originX, float originY);
std::vector<std::pair<std::wstring, std::function<void()>>> Commands();
// Editor: entrada de teclado
bool EditorFocused();
void EditorKey(WPARAM k);
void EditorChar(wchar_t ch);
void EditorInsert(const std::wstring& text, bool atLineStart);
void EditorGotoLine(const std::wstring& doc, int line);
void EditorCopy(bool cut); void EditorPaste(); void EditorUndo(bool redo); void EditorSelectAll(); void EditorReindent();
// Construcción real (build.cpp)
struct Toolchain { int kind = 0; /*0 nada, 1 MSVC+WDK, 2 MinGW*/ std::wstring cl, link, kmInc, kmLib, crtInc, sharedInc, ucrtInc, umLib, ucrtLib, vcInc, vcLib, gcc, mingwRoot, version, desc; };
Toolchain DetectToolchain(std::vector<std::wstring>& log);
bool DownloadMinGW(std::vector<std::wstring>& log, std::function<void(const std::wstring&)> progress);
bool BuildDriver(const std::wstring& name, const std::wstring& source, const std::wstring& header, const std::wstring& outDir, std::function<void(const std::wstring&)> log);
bool BuildClient(const std::wstring& name, const std::wstring& script, const std::wstring& header, const std::wstring& extraDefines, const std::wstring& outDir, std::function<void(const std::wstring&)> log);
// PDF (pdf.cpp)
bool ExportScenarioPdf(const std::wstring& path, std::wstring& err);
