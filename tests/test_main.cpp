#include "../src/core/io.h"
#include <fstream>
#include <sstream>
#include <iostream>
using namespace df;
static std::wstring rd(const char* p){ std::ifstream f(p); std::stringstream ss; ss<<f.rdbuf(); std::string s=ss.str(); return std::wstring(s.begin(),s.end()); }
static void dumpOps(World& w, size_t from){
  for(size_t i=from;i<w.ops.size();i++){ auto&o=w.ops[i]; std::cout<<"== "<<N(o.title)<<(o.failed?" [FALLO]":"")<<" -> "<<N(o.result)<<"\n";
    for(auto&s:o.steps){ const char* k[]={"  ","OK","!!","XX","BSOD"}; std::cout<<"  "<<k[s.kind]<<" ["<<N(s.layer)<<"] "<<N(s.title)<<"\n"; if(getenv("V")&&!s.detail.empty()) std::cout<<"        "<<N(s.detail)<<"\n"; if(!s.fixText.empty()) std::cout<<"        FIX: "<<N(s.fixText)<<"\n"; for(auto&f:s.fixes) std::cout<<"        QF: "<<N(f.label)<<"\n";} }
}
int main(int argc,char**argv){
  World w;
  auto d = w.addDriver(L"Hello", rd(argc>1?argv[1]:"tests/hello.c"));
  w.loadDriver(*d); dumpOps(w,0);
  size_t mark=w.ops.size();
  auto p = w.createProcess(L"cliente.exe", argc>3?W(argv[3]):L"user");
  p->script = rd(argc>2?argv[2]:"tests/client.txt");
  w.resetScript(*p);
  ScriptStepAll(w,*p);
  dumpOps(w,mark);
  std::cout<<"--- consola\n"; for(auto&l:p->console) std::cout<<N(l)<<"\n";
  std::cout<<"--- dbg\n"; for(auto&l:w.dbgOut) std::cout<<N(l);
  std::cout<<"--- stmt: "; for(auto&s:p->stmtStatus) std::cout<<N(s)<<","; std::cout<<"\n";
  if(w.bsod.active) std::cout<<"BSOD "<<std::hex<<w.bsod.code<<" "<<N(w.bsod.name)<<"\n"<<N(w.bsod.explanation)<<"\n";
  if(getenv("OBJ")){ for(auto& kv: w.objs){ auto&o=kv.second; std::wstring want=W(getenv("OBJ")); if(o.schema!=want) continue; std::cout<<"### "<<N(ObjTitle(o))<<" @"<<N(addrw(o.addr))<<(o.dead?" (muerto)":"")<<"\n"; for(auto&f:ViewObject(w,o)) std::cout<<"  +"<<std::hex<<f.off<<std::dec<<" "<<N(f.name)<<" = "<<N(f.value)<<(f.important?" *":"")<<"\n"; for(auto&c:o.code) std::cout<<"   code L"<<c.line<<": "<<N(c.code)<<"\n"; } }
  if(getenv("U")){ mark=w.ops.size(); w.unloadDriver(*d); dumpOps(w,mark); }
}
// dump de objetos (se activa con OBJ=1)
struct DumpAtExit { ~DumpAtExit(){} };
