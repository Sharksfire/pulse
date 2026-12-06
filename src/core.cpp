#include "pulse/core.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <sys/utsname.h>
#include <stdlib.h>
#include <unistd.h>
namespace pulse {
unsigned number(const char* text, unsigned min, unsigned max) {
    std::string s(text); if(s.empty() || s.find_first_not_of("0123456789")!=std::string::npos) throw std::invalid_argument("Expected unsigned integer");
    auto n=std::stoul(s); if(n<min || n>max) throw std::out_of_range("Value outside allowed range"); return static_cast<unsigned>(n);
}
void log(const char* level,const std::string& message){ std::cerr << '[' << level << "] " << message << '\n'; }
std::uint64_t now_ns(){return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
Stats summarize(std::vector<std::uint64_t> s){
    if(s.empty()) throw std::invalid_argument("No samples"); std::sort(s.begin(),s.end());
    auto p=[&](double q){return s[static_cast<size_t>(std::ceil(q*s.size()))-1]/1000.0;};
    return {p(1.0/s.size()),p(.5),p(.95),p(.99),p(1),std::accumulate(s.begin(),s.end(),0.0)/s.size()/1000.0};
}
void info(){struct utsname u{}; if(uname(&u)!=0) throw std::runtime_error("uname failed"); std::cout<<"OS: "<<u.sysname<<" "<<u.release<<"\nMachine: "<<u.machine<<"\nHost: "<<u.nodename<<"\nPID: "<<getpid()<<'\n';}
}
