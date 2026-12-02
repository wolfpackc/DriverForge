// DriverForge — modelo del sistema simulado (kernel + procesos)
#pragma once
#include "cparse.h"
#include "kconst.h"

namespace df {

// ----------------------------------------------------------------- valores
struct Value;
using Agg = std::vector<std::pair<std::wstring, Value>>;
struct Value {
    TypeP t; u64 v = 0;
    std::shared_ptr<Agg> agg;          // valor compuesto (lista de inicialización, RTL_CONSTANT_STRING…)
    static Value I(u64 x, TypeP t = nullptr) { Value r; r.v = x; r.t = t ? t : TInt(8, true); return r; }
};

// ----------------------------------------------------------------- memoria
struct Region {
    u64 base = 0, size = 0; std::shared_ptr<std::vector<u8>> bytes; u64 offInBytes = 0; // alias (MDL) comparte bytes
    std::wstring kind;   // "pila", "heap", "pool", "rdata", "imagen", "mdl", "data"
    std::wstring owner;  // driver o proceso
    u32 tag = 0; bool user = false, freed = false, paged = false; u32 pid = 0;
    std::wstring note; int allocLine = 0; std::wstring allocDoc;
    u8* ptr(u64 a) { return bytes->data() + offInBytes + (a - base); }
};

// ----------------------------------------------------------------- esquemas de objetos
enum class FK { Int, Ptr, UStr, Bool, ArrPtr, ArrInt, Time, Embedded, Str16 };
struct SField { std::wstring path, type; u32 off = 0, size = 0; FK kind = FK::Int; int count = 0; bool important = false; std::wstring doc; };
struct Schema { std::wstring name; u32 size = 0; std::vector<SField> fields; std::wstring family; std::wstring doc; u16 ioType = 0; const SField* find(const std::wstring& p) const; };
const Schema* GetSchema(const std::wstring& name);

// ----------------------------------------------------------------- seguridad
struct Ace { int type = 0; /*0 ALLOW, 1 DENY, 0x11 LABEL*/ u32 flags = 0, mask = 0; std::wstring sid; };
struct SecDesc {
    std::wstring owner = L"S-1-5-32-544", group = L"S-1-5-18";
    bool daclPresent = true, nullDacl = false, daclProtected = false, saclPresent = false;
    std::vector<Ace> dacl, sacl;
    u16 control() const;
    std::wstring sddl() const;
};
bool ParseSddl(const std::wstring& s, SecDesc& out, std::wstring& err);
std::wstring SidName(const std::wstring& sid);           // "BUILTIN\\Administradores"
std::wstring SidAlias(const std::wstring& sid);          // "BA"
struct GenericMapping { u32 r, w, x, a; };
extern const GenericMapping kFileMapping;
u32 MapGeneric(u32 m, const GenericMapping& g);
std::wstring AccessMaskText(u32 m);                     // FILE_READ_DATA | SYNCHRONIZE…

struct TokenInfo {
    std::wstring user, userSid, logonSid;
    struct Group { std::wstring sid; u32 attrs; }; std::vector<Group> groups;
    u32 integrity = 0x2000; bool elevated = false, filteredAdmin = false;
    std::set<int> present, enabled;
    u32 session = 1; u64 authId = 0, tokenId = 0, modifiedId = 0;
    std::wstring preset;
    bool hasSid(const std::wstring& s, bool forDeny) const;
    bool privEnabled(int p) const { return enabled.count(p) > 0; }
};
std::wstring IntegrityName(u32 rid);
std::wstring PrivName(int luid);

struct AccessResult { bool ok = false; u32 granted = 0, missing = 0, desiredMapped = 0; u32 status = 0; std::vector<std::wstring> trace; std::wstring reason; bool byLabel = false; };
AccessResult AccessCheck(const SecDesc& sd, const TokenInfo& tok, u32 desired, const GenericMapping& gm);

// ----------------------------------------------------------------- objetos
struct CodeRef { std::wstring doc; int line = 0; std::wstring code; };
struct FieldEdit { std::wstring field, before, after; bool isFix = false; std::wstring when; };
struct Obj {
    u64 addr = 0; std::wstring schema;
    std::wstring label;            // nombre visible (\Device\Hello, notepad.exe…)
    CodeRef created; std::vector<FieldEdit> edits;
    std::vector<CodeRef> code;     // líneas de código ejecutadas que tocaron este objeto (pestañita)
    bool dead = false;             // liberado (se conserva para inspección)
    double bornClock = 0, deadClock = 1e18;                // creación y liberación en el reloj simulado
    std::vector<std::pair<double, std::wstring>> noteHist; // estado visible a lo largo del tiempo
    u64 header = 0;                // OBJECT_HEADER si es objeto del Object Manager
    std::wstring ownerDriver; u32 ownerPid = 0;
    double changedAt = 0;
    std::wstring note;
    const Schema* sch() const { return GetSchema(schema); }
};

// ----------------------------------------------------------------- namespace del Object Manager
struct NsNode {
    std::wstring name, type; u64 obj = 0; std::wstring target;
    std::map<std::wstring, std::shared_ptr<NsNode>> kids; // clave en minúsculas
    std::weak_ptr<NsNode> parent; bool system = false; std::wstring createdBy; double createdAt = 0;
    std::wstring path() const;
};

// ----------------------------------------------------------------- flujo
struct QuickFix { std::wstring label, detail; std::function<bool(struct World&)> apply; };
struct FlowStep {
    int kind = 0; // 0 info, 1 ok, 2 aviso, 3 error, 4 BSOD
    double clock = 0;     // instante simulado del paso (para «viajar en el tiempo» en el lienzo)
    std::wstring layer;   // Usuario, ntdll, Object Manager, SRM, I/O Manager, Driver, Kernel
    std::wstring title, detail;
    u64 from = 0, to = 0; // objetos implicados (para la animación)
    std::wstring doc; int line = 0;
    std::vector<QuickFix> fixes;
    std::wstring fixText;
};
struct Operation { std::wstring title, doc; int line = 0; std::vector<FlowStep> steps; bool failed = false; u32 status = 0; std::wstring result; };

struct BugCheckInfo { bool active = false; u32 code = 0; u64 p[4] = {}; std::wstring name, explanation, driver, doc, fix; int line = 0; };

// ----------------------------------------------------------------- procesos y drivers
struct HandleEntry { u64 obj = 0; u32 granted = 0, attrs = 0; u64 entryObj = 0; };
struct Var { TypeP t; u64 addr = 0; };
struct Scope { std::map<std::wstring, Var> vars; };
struct Proc {
    u32 pid = 0, ppid = 0, session = 1; std::wstring name, path, cmdline;
    TokenInfo tok;
    u64 eprocess = 0, token = 0, ethread = 0, handleTable = 0, peb = 0, teb = 0;
    u32 tid = 0;
    std::map<u64, HandleEntry> handles; u64 nextHandle = 0x1A4;
    u32 lastError = 0;
    std::wstring script; std::shared_ptr<Unit> unit; Scope globals; size_t pc = 0; bool running = false, hung = false, crashed = false, finished = false;
    u64 stackBase = 0, stackTop = 0, heapNext = 0;
    std::vector<std::wstring> console;
    std::wstring color;
    std::map<const Expr*, u64> literals;
    u64 imageBase = 0, dataNext = 0, kstackBase = 0, kstackTop = 0, deviceMap = 0;
    u64 usp = 0, rdataNext = 0;
    bool exitHang = false;          // IRP sin completar en su lista: no podrá terminar
    std::vector<std::wstring> stmtStatus; // por sentencia: "", "ok", "error", "aviso"
};
struct Drv {
    std::wstring name, fileName, source;
    std::shared_ptr<Unit> unit;
    bool loaded = false, failed = false, unloadPending = false;
    u64 driverObject = 0, imageBase = 0, imageSize = 0, ldr = 0, ext = 0, regPath = 0, dataBase = 0, dataNext = 0;
    std::map<std::wstring, u64> funcAddr;   // función → dirección en .text
    Scope globals;
    std::map<const Expr*, u64> literals;
    std::vector<u64> createdInEntry;
    u32 lastEntryStatus = 0;
    std::vector<u64> pool;          // asignaciones vivas del driver (detección de fugas)
    std::vector<Diag> runtimeDiags; // avisos de ejecución (lints dinámicos)
    bool zombie = false;            // descargado dejando DEVICE_OBJECTs
    u64 rdataNext = 0;
    std::map<std::wstring, u64> statics;
};

// ----------------------------------------------------------------- mundo
struct World {
    // memoria y objetos
    std::map<u64, Region> mem;
    std::map<u64, Obj> objs;
    std::map<u64, SecDesc> sds;              // dirección de SECURITY_DESCRIPTOR → contenido
    std::shared_ptr<NsNode> root;
    std::vector<std::shared_ptr<Proc>> procs;
    std::vector<std::shared_ptr<Drv>> drvs;
    std::wstring sharedHeader;               // cabecera común driver↔cliente
    std::shared_ptr<Unit> prelude, shared;
    std::vector<Operation> ops;              // historial de operaciones (cada una con su flujo)
    Operation* curOp = nullptr;
    BugCheckInfo bsod;
    std::vector<std::wstring> dbgOut;        // DbgPrint (estilo DebugView)
    u64 lastIrp = 0, lastStack = 0;
    double clock = 0; u64 ticks = 0;
    u64 poolNext = 0, ntBase = 0xFFFFF8061E200000ull, sysProcAddr = 0;
    u32 nextPid = 0, seed = 0x5EED;
    u64 luidUser = 0, luidElevated = 0;      // sesiones de logon (el token elevado tiene su propia sesión vinculada)
    std::map<std::wstring, u16> typeIndex;
    std::function<void()> onChange;

    World();
    void Reset(bool keepSources);
    u32 rnd() { seed = seed * 1103515245u + 12345u; return (seed >> 8) & 0xFFFFFF; }
    // memoria
    Region* find(u64 a, u64 len = 1);
    u64 alloc(u64 size, const std::wstring& kind, const std::wstring& owner, bool user, u32 pid = 0, u32 tag = 0, u64 fixedBase = 0);
    u64 poolAlloc(u64 size, u32 tag, const std::wstring& owner, bool paged = false);
    bool read(u64 a, void* out, u64 n); bool write(u64 a, const void* in, u64 n);
    std::wstring readWStr(u64 a, u64 maxChars = 512); std::string readAStr(u64 a, u64 maxChars = 512);
    std::wstring readUStr(u64 usAddr);       // UNICODE_STRING en memoria u objeto
    // objetos
    Obj& newObj(const std::wstring& schema, u64 addr, const std::wstring& label = L"");
    Obj* obj(u64 a) { auto it = objs.find(a); return it == objs.end() ? nullptr : &it->second; }
    Obj* objContaining(u64 a, u32* off);
    u64 newKernelObject(const std::wstring& schema, const std::wstring& typeName, const std::wstring& name, u32 tag, const std::wstring& owner, u64 sd = 0, u64 extra = 0);
    u64 makeUStr(Obj& o, const std::wstring& path, const std::wstring& s, const std::wstring& owner);
    u64 newSd(const SecDesc& sd, const std::wstring& owner);
    // namespace
    std::shared_ptr<NsNode> nsLookup(const std::wstring& path, std::wstring* remaining = nullptr, int depthLimit = 32);
    std::shared_ptr<NsNode> nsDir(const std::wstring& path);
    std::shared_ptr<NsNode> nsInsert(const std::wstring& path, const std::wstring& type, u64 obj, u32& status, const std::wstring& createdBy);
    bool nsRemove(const std::wstring& path);
    // flujo
    FlowStep& step(int kind, const std::wstring& layer, const std::wstring& title, const std::wstring& detail = L"", u64 from = 0, u64 to = 0);
    Operation& beginOp(const std::wstring& title, const std::wstring& doc, int line);
    void endOp(u32 status, const std::wstring& result, bool failed);
    void bugcheck(u32 code, u64 p1, u64 p2, u64 p3, u64 p4, const std::wstring& expl, const std::wstring& fix, const std::wstring& drv, const std::wstring& doc, int line);
    // procesos y drivers
    std::shared_ptr<Proc> createProcess(const std::wstring& name, const std::wstring& preset);
    void applyTokenPreset(Proc& p, const std::wstring& preset);
    std::shared_ptr<Proc> proc(u32 pid);
    std::shared_ptr<Proc> system();
    std::shared_ptr<Drv> addDriver(const std::wstring& name, const std::wstring& source);
    std::shared_ptr<Drv> drv(const std::wstring& name);
    void rebuildShared();
    bool loadDriver(Drv& d);
    bool unloadDriver(Drv& d, bool force = false);
    void destroyProcess(Proc& p);
    // ejecución de scripts
    bool stepScript(Proc& p);                 // ejecuta la siguiente sentencia; false si terminó
    void resetScript(Proc& p);
    // utilidades de presentación
    std::wstring symbolize(u64 addr) const;   // "Hello!DispatchIoctl", "nt!IopInvalidDeviceRequest"
    std::wstring describeAddr(u64 addr);      // qué hay en esa dirección
    void touch(u64 a);
    // campos de objetos respaldados por memoria
    u64 fget(u64 obj, const std::wstring& path);
    void fset(u64 obj, const std::wstring& path, u64 v);
    u64 faddr(u64 obj, const std::wstring& path);
    void writeUStrAt(u64 us, const std::wstring& s, const std::wstring& owner, u32 tag = 0x6D4E624F /*ObNm*/);
    bool editField(u64 obj, const std::wstring& path, u64 v, std::wstring* err = nullptr);
    std::shared_ptr<NsNode> nsChild(const std::shared_ptr<NsNode>& dir, const std::wstring& name);
    std::wstring dosDevicesFor(const Proc& p);
    void freeRegion(u64 base, const std::wstring& why);
    std::wstring bugName(u32 code);
    std::vector<std::wstring> log;           // eventos del sistema (carga, descarga, avisos)
    u64 trackBase = 0; std::vector<u8> trackMask;   // bytes de un búfer escritos por el driver (detección de fugas)
    u64 sysThread = 0;
    void setNote(u64 obj, const std::wstring& note);
    u64 irpMjInvalid() const { return ntBase + 0x2C4B70; }
};

// Utilidades de vista (para la UI y el PDF)
struct FieldView { std::wstring name, type, value, tip; u32 off = 0, size = 0; bool ptr = false, important = false, unavailable = false, warn = false, editable = false, edited = false, good = false; u64 raw = 0, target = 0; std::vector<std::wstring> bits; };
std::vector<FieldView> ViewObject(World& w, const Obj& o);
std::wstring ObjTitle(const Obj& o);
std::wstring ObjFamily(const Obj& o);
}
