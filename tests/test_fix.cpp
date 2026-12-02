#include "../src/core/io.h"
#include <fstream>
#include <sstream>
#include <iostream>
using namespace df;
static std::wstring rd(const char* p){ std::ifstream f(p); std::stringstream ss; ss<<f.rdbuf(); std::string s=ss.str(); return std::wstring(s.begin(),s.end()); }
static void last(World& w,const char* tag){ auto&o=w.ops.back(); std::cout<<tag<<": "<<N(o.title)<<" -> "<<N(o.result)<<(o.failed?" [FALLO]":"")<<"\n"; for(auto&s:o.steps) if(s.kind>=2) std::cout<<"   "<<s.kind<<" "<<N(s.title)<<"\n"; }
int main(){
  World w; auto d=w.addDriver(L"Bad", rd("tests/bad.c")); w.loadDriver(*d);
  // 1) token usuario -> denegado; arreglo rápido "admin"; repetir la sentencia
  auto p=w.createProcess(L"cli.exe",L"user"); p->script=rd("tests/s_denied.txt"); w.resetScript(*p);
  w.stepScript(*p); last(w,"user");
  for(auto& st: w.ops.back().steps) for(auto& f: st.fixes) if(f.label.find(L"administrador")!=std::wstring::npos){ f.apply(w); std::cout<<"aplicado: "<<N(f.label)<<"\n"; }
  p->pc=0; w.stepScript(*p); last(w,"admin");
  // 2) Low IL contra SD por defecto (Hello): escritura denegada por MIC
  auto d2=w.addDriver(L"Hello", rd("tests/hello.c")); w.loadDriver(*d2);
  auto q=w.createProcess(L"sandbox.exe",L"low"); q->script=L"HANDLE h = CreateFileW(L\"\\\\\\\\.\\\\Hello\", GENERIC_READ|GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);\nHANDLE g = CreateFileW(L\"\\\\\\\\.\\\\Hello\", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);"; w.resetScript(*q);
  w.stepScript(*q); last(w,"low rw"); for(auto&s:w.ops.back().steps) if(s.layer==L"SRM"&&s.kind==3) std::cout<<N(s.detail)<<"\n";
  w.stepScript(*q); last(w,"low r");
  // 3) descarga con handle abierto -> pendiente; al cerrar se completa
  w.unloadDriver(*d2); last(w,"stop");
  w.stepScript(*q); last(w,"exit");
  std::cout<<"Hello cargado="<<d2->loaded<<"\n";
  // 4) sin DriverUnload
  w.unloadDriver(*d); last(w,"stop bad");
  // 5) recarga Hello -> funciona (no hay fugas)
  w.loadDriver(*d2); last(w,"reload");
}
