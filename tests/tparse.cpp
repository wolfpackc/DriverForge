#include "../src/core/cparse.h"
#include <fstream>
#include <sstream>
#include <iostream>
using namespace df;
int main(int argc,char**argv){ std::ifstream f(argv[1]); std::stringstream ss; ss<<f.rdbuf(); std::string s=ss.str(); std::wstring w(s.begin(),s.end());
 auto u=ParseUnit(w, argc>2, nullptr, argc<=2);
 for(auto&d:u->diags) std::cout<<d.line<<":"<<d.col<<" sev"<<d.sev<<" "<<N(d.msg)<<" | "<<N(d.fix)<<"\n";
 std::cout<<"funcs "<<u->funcs.size()<<" script "<<u->script.size()<<" structs "<<u->structs.size()<<"\n";
 for(auto&fn:u->funcs) std::cout<<N(fn->name)<<" body="<<(fn->body?fn->body->body.size():0)<<"\n";
 for(auto&st:u->script) if(st->e) std::cout<<"  "<<N(ExprText(st->e.get()))<<"\n";
 for(auto&d:u->globals) std::cout<<" g "<<N(d.name)<<" : "<<N(d.t->str())<<"\n";
}
