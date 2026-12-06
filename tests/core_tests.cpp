#include "pulse/core.hpp"
#include <iostream>
#include <stdexcept>
int main(){try{if(pulse::number("42",1,100)!=42)return 1; bool rejected=false;try{pulse::number("-1",1,100);}catch(const std::exception&){rejected=true;}if(!rejected)return 2;auto s=pulse::summarize({1000,2000,3000,4000});if(s.min!=1||s.median!=2||s.p95!=4||s.mean!=2.5)return 3;auto a=pulse::now_ns();if(pulse::now_ns()<a)return 4;std::cout<<"Core tests passed\n";return 0;}catch(...){return 5;}}
