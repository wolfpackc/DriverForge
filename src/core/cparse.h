// DriverForge — subconjunto realista de C: léxico, preprocesador, tipos y AST
#pragma once
#include "cutil.h"

namespace df {

enum class Tk { End, Ident, Num, Str, Chr, Punct };
struct Token {
    Tk k = Tk::End; std::wstring s; u64 num = 0; bool wide = false, bol = false, isUnsigned = false, isLong64 = false;
    int line = 0, col = 0;
    std::set<std::wstring> hide; // macros ya expandidos (evita recursión)
};

struct Diag { int line = 0, col = 0; int sev = 2; /*0 info, 1 aviso, 2 error*/ std::wstring msg, fix; };

struct StructDef;
struct Type;
using TypeP = std::shared_ptr<Type>;
struct Type {
    enum K { Void, Int, Ptr, Array, Struct, KObj, Func } k = Int;
    int size = 4; bool sign = true; bool isChar = false, isWChar = false, isConst = false;
    TypeP base; int count = 0;
    StructDef* sd = nullptr;
    std::wstring name;       // nombre para mostrar (typedef) o nombre de esquema KObj
    std::wstring str() const;
};
struct Field { std::wstring name; TypeP t; int off = 0; };
struct StructDef { std::wstring name; std::vector<Field> fields; int size = 0, align = 1; bool complete = false; const Field* find(const std::wstring& n) const { for (auto& f : fields) if (f.name == n) return &f; return nullptr; } };

TypeP TInt(int size, bool sign);
TypeP TVoid();
TypeP TPtr(TypeP base);
TypeP TArray(TypeP base, int n);
TypeP TKObj(const std::wstring& schema);
TypeP TWChar();
TypeP TChar();
int TypeSize(const TypeP& t);   // para sizeof y aritmética de punteros
int TypeAlign(const TypeP& t);

enum class EK { Num, Str, Ident, Unary, Binary, Assign, Cond, Call, Member, Index, Cast, SizeofT, SizeofE, PreInc, PreDec, PostInc, PostDec, Comma, InitList, AddrOf, Deref };
struct Expr;
using ExprP = std::shared_ptr<Expr>;
struct Expr {
    EK k = EK::Num; int line = 0, col = 0;
    std::wstring op, name, str; u64 num = 0; bool wide = false, arrow = false, isUnsigned = false, isLong64 = false;
    TypeP type; std::vector<ExprP> a;
};
enum class SK { Empty, Expr, Decl, Block, If, Switch, Case, Default, Break, Continue, Return, While, DoWhile, For, Try, Leave };
struct Decl { std::wstring name; TypeP t; ExprP init; bool isStatic = false; int line = 0; };
struct Stmt;
using StmtP = std::shared_ptr<Stmt>;
struct Stmt {
    SK k = SK::Empty; int line = 0, endLine = 0;
    ExprP e, e2, e3; std::vector<Decl> decls; std::vector<StmtP> body; StmtP s1, s2;
    ExprP caseExpr; ExprP exceptFilter; bool isFinally = false;
};
struct FuncDef { std::wstring name; TypeP ret; std::vector<std::pair<std::wstring, TypeP>> params; StmtP body; int line = 0, endLine = 0; bool isStatic = false; };
struct Macro { std::wstring name; bool fn = false, variadic = false; std::vector<std::wstring> params; std::vector<Token> body; int line = 0; };

struct Unit {
    std::wstring source;
    std::vector<std::wstring> lines;
    std::map<std::wstring, Macro> macros;
    std::map<std::wstring, TypeP> typedefs;
    std::map<std::wstring, std::shared_ptr<StructDef>> structs;
    std::map<std::wstring, i64> enums;
    std::vector<std::shared_ptr<FuncDef>> funcs;
    std::vector<Decl> globals;
    std::vector<StmtP> script;      // sentencias de nivel superior (scripts de proceso)
    std::vector<int> scriptLines;
    std::vector<std::wstring> includes;
    std::vector<Diag> diags;
    bool scriptMode = false;
    std::shared_ptr<FuncDef> func(const std::wstring& n) const { for (auto& f : funcs) if (f->name == n) return f; return nullptr; }
    bool hasErrors() const { for (auto& d : diags) if (d.sev == 2) return true; return false; }
};

// Analiza un documento. 'shared' aporta macros/tipos de otros documentos (p. ej. la cabecera común driver↔cliente).
// scriptMode: permite sentencias en el nivel superior (scripts de proceso).
std::shared_ptr<Unit> ParseUnit(const std::wstring& source, bool scriptMode, const Unit* shared = nullptr, bool kernel = true);
// Tipos conocidos (Windows/WDK) por nombre; nullptr si no existe
TypeP BuiltinType(const std::wstring& name);
bool IsKnownTypeName(const std::wstring& n);
std::wstring ExprText(const Expr* e); // reconstrucción legible
}
