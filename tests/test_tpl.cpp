#include "../src/core/io.h"
#include "../src/ui/tpl_sources.h"
#include <iostream>
using namespace df;
struct T { const wchar_t* name; std::vector<std::pair<const wchar_t*, const wchar_t*>> drv; std::vector<std::tuple<const wchar_t*, const wchar_t*, const wchar_t*>> procs; const wchar_t* hdr; };
int main(){
  std::vector<T> ts = {
    { L"hello", {{L"Hello",kHelloDrv}}, {{L"cliente.exe",L"user",kHelloCli}}, L"" },
    { L"rw", {{L"Buzon",kRwDrv}}, {{L"b.exe",L"user",kRwCli}}, L"" },
    { L"sec", {{L"Guardian",kSecDrv}}, {{L"usuario.exe",L"user",kSecUser},{L"admin.exe",L"admin",kSecAdmin},{L"sandbox.exe",L"low",kSecLow}}, kSecHdr },
    { L"neither", {{L"Lector",kNeitherDrv}}, {{L"a.exe",L"user",kNeitherCli}}, L"" },
    { L"bugs", {{L"Errores",kBugsDrv}}, {{L"p.exe",L"user",kBugsCli}}, kBugsHdr },
    { L"ctx", {{L"Contador",kCtxDrv}}, {{L"c.exe",L"user",kCtxCli}}, L"" },
    { L"mdl", {{L"Espejo",kMdlDrv}}, {{L"e.exe",L"user",kMdlCli}}, L"" },
    { L"nolink", {{L"Olvido",kNoLinkDrv}}, {{L"c.exe",L"user",kNoLinkCli}}, L"" },
    { L"blank", {{L"MiDriver",kBlankDrv}}, {}, L"" },
  };
  for(auto& t: ts){
    World w; w.sharedHeader=t.hdr; w.rebuildShared();
    std::cout<<"=================== "<<N(t.name)<<"\n";
    for(auto& d: t.drv){ auto dd=w.addDriver(d.first,d.second); bool ok=w.loadDriver(*dd); std::cout<<"load "<<N(d.first)<<" ok="<<ok<<"\n"; if(!ok) for(auto&s:w.ops.back().steps) if(s.kind>=3) std::cout<<"   XX L"<<s.line<<" "<<N(s.title)<<" | "<<N(s.detail)<<"\n"; }
    for(auto& p: t.procs){ auto pp=w.createProcess(std::get<0>(p),std::get<1>(p)); pp->script=std::get<2>(p); w.resetScript(*pp); size_t mk=w.ops.size(); ScriptStepAll(w,*pp);
      std::cout<<" proc "<<N(pp->name)<<" stmt: "; for(auto&s:pp->stmtStatus) std::cout<<(s.empty()?'-':(char)s[0]); std::cout<<"\n";
      for(size_t i=mk;i<w.ops.size();i++) for(auto&s:w.ops[i].steps) if(s.kind>=3) std::cout<<"   XX "<<N(w.ops[i].title)<<": "<<N(s.title)<<"\n";
      if(getenv("DFDUMP")) for(size_t i=mk;i<w.ops.size();i++){ std::cout<<"  ## "<<N(w.ops[i].title)<<"\n"; for(auto&s:w.ops[i].steps) std::cout<<"     "<<s.kind<<" ["<<N(s.layer)<<"] "<<N(s.title)<<(s.from&&s.to?" (from->to)":"")<<"\n"; }
      for(auto&l:pp->console) if(!l.empty()) std::cout<<"   > "<<N(l)<<"\n"; }
    for(auto&l:w.dbgOut) std::cout<<"   dbg "<<N(l);
    if(w.bsod.active) std::cout<<"   BSOD "<<N(w.bsod.name)<<"\n";
    for(auto& d: w.drvs) if(d->loaded){ size_t mk=w.ops.size(); w.unloadDriver(*d); for(size_t i=mk;i<w.ops.size();i++) for(auto&s:w.ops[i].steps) if(s.kind>=2) std::cout<<"   unload "<<s.kind<<" "<<N(s.title)<<"\n"; }
  }
}
