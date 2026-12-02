// DriverForge — intérprete del subconjunto de C (interno del núcleo)
#pragma once
#include "sim.h"
namespace df {

struct RtError { std::wstring msg, fix; int line = 0; };                 // error del código (equivale a error de compilación/ejecución)
struct SehRaise { u32 status = 0; std::wstring msg; int line = 0; };     // excepción SEH
struct BugCheckThrow {};                                                  // el mundo ya registró el BSOD
struct ProcCrash { u32 status = 0; std::wstring msg; int line = 0; };    // excepción no controlada en modo usuario
struct HangThrow { std::wstring msg; };                                   // el hilo queda bloqueado para siempre
struct BreakEx {}; struct ContinueEx {}; struct LeaveEx {};
struct ReturnEx { Value v; };

struct LVal { u64 addr = 0; TypeP t; bool ok = false; };
struct Frame { std::vector<Scope> scopes; std::wstring func; u64 spSave = 0; int funcLine = 0; };

struct ExecCtx {
    World& w;
    Drv* drv = nullptr; Proc* proc = nullptr;
    bool kernel = false;
    Unit* unit = nullptr; Scope* globals = nullptr;
    std::wstring doc; int line = 0;
    std::vector<Frame> frames;
    u64 stackLow = 0, sp = 0;
    long steps = 0; int tryDepth = 0, depth = 0;
    u8 irql = 0;
    u32 excCode = 0;
    std::vector<std::pair<u64, u64>> probed;
    std::set<u64> warnedUser;
    u64 curIrp = 0; int completions = 0; bool markedPending = false;
    bool systemThread = false;   // DriverEntry/DriverUnload (hilo del sistema) vs. llamada desde un proceso
    explicit ExecCtx(World& ww) : w(ww) {}
    u64 rip() const;
};

TypeP FieldType(const SField* f);
Value Eval(ExecCtx& c, const Expr* e);
LVal EvalL(ExecCtx& c, const Expr* e);
Value Load(ExecCtx& c, const LVal& l);
void Store(ExecCtx& c, const LVal& l, const Value& v, const Expr* src = nullptr);
void Exec(ExecCtx& c, const Stmt* s);
Value CallFunc(ExecCtx& c, const FuncDef& f, std::vector<Value> args);
Value Convert(const Value& v, const TypeP& t);
bool Truthy(const Value& v);
void DeclareVar(ExecCtx& c, const Decl& d, Scope& sc, bool global);
void InitGlobals(ExecCtx& c);
const FuncDef* FuncAt(ExecCtx& c, u64 addr);
u64 FuncAddr(ExecCtx& c, const std::wstring& name);
// memoria comprobada
void MemRead(ExecCtx& c, u64 a, void* out, u64 n);
void MemWrite(ExecCtx& c, u64 a, const void* in, u64 n);
u64 ReadU(ExecCtx& c, u64 a, int size);
void WriteU(ExecCtx& c, u64 a, u64 v, int size);
std::wstring ReadWStrChecked(ExecCtx& c, u64 a, u64 maxChars = 4096);
std::string ReadAStrChecked(ExecCtx& c, u64 a, u64 maxChars = 4096);
std::wstring ReadUStrChecked(ExecCtx& c, u64 us);
u64 UserAlloc(ExecCtx& c, u64 size, const std::wstring& note);
u64 StackAlloc(ExecCtx& c, u64 size);
// errores
[[noreturn]] void Fault(ExecCtx& c, u64 addr, bool write, int kind); // 0 no mapeada, 1 liberada, 2 desbordamiento de pool, 4 kernel desde usuario, 5 NULL, 6 solo lectura
[[noreturn]] void Bug(ExecCtx& c, u32 code, u64 p1, u64 p2, u64 p3, u64 p4, const std::wstring& expl, const std::wstring& fix);
[[noreturn]] void Err(ExecCtx& c, const std::wstring& msg, const std::wstring& fix = L"");
[[noreturn]] void RaiseSeh(ExecCtx& c, u32 status, const std::wstring& msg);
void Warn(ExecCtx& c, const std::wstring& msg, const std::wstring& fix = L"");
void NoteCode(ExecCtx& c, u64 objAddr);   // registra la línea actual en la pestañita de código del objeto
std::wstring LineText(ExecCtx& c, int line);
std::wstring FieldNameAt(World& w, Obj& o, u32 off);
u64 StringLiteral(ExecCtx& c, const Expr* e);
std::wstring FormatC(ExecCtx& c, const std::wstring& fmt, const std::vector<Value>& args, size_t first);
// built-ins
bool CallBuiltin(ExecCtx& c, const std::wstring& name, const Expr* call, std::vector<Value>& args, Value& out);
bool KernelBuiltin(ExecCtx& c, const std::wstring& name, const Expr* call, std::vector<Value>& args, Value& out);
bool UserBuiltin(ExecCtx& c, const std::wstring& name, const Expr* call, std::vector<Value>& args, Value& out);
bool CommonBuiltin(ExecCtx& c, const std::wstring& name, const Expr* call, std::vector<Value>& args, Value& out);
int ApiKind(const std::wstring& name); // 0 desconocida, 1 kernel, 2 usuario, 3 ambas (conocida aunque no esté simulada)
}
