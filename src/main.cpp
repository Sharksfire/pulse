#include "pulse/core.hpp"
#include <iostream>
#include <stdexcept>
#include <string>
#include <iomanip>
#ifdef __QNXNTO__
#include <sys/neutrino.h>
#include <sys/netmgr.h>
#include <cerrno>
#include <cstring>
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>
namespace {
constexpr std::uint32_t magic=0x50554c53;
struct Request { std::uint32_t signature, sequence; };
struct Reply { std::uint32_t signature, sequence; };
void fail(const char* operation){throw std::runtime_error(std::string(operation)+": "+std::strerror(errno));}
struct Channel { int id=ChannelCreate(0); ~Channel(){if(id>=0) ChannelDestroy(id);} };
struct Connection {int id; ~Connection(){if(id>=0) ConnectDetach(id);} };
void server(){
    Channel ch; if(ch.id<0) fail("ChannelCreate");
    std::cout<<"Server PID: "<<getpid()<<" channel: "<<ch.id<<std::endl;
    for(;;){
        union { struct _pulse pulse; Request request; } msg{};
        struct _msg_info info{};
        int rc=MsgReceive(ch.id,&msg,sizeof(msg),&info);
        if(rc<0){if(errno==EINTR) continue; fail("MsgReceive");}
        if(rc==0) continue;
        if(info.srcmsglen!=sizeof(Request) || info.msglen!=sizeof(Request) || msg.request.signature!=magic){MsgError(rc,EINVAL);continue;}
        Reply reply{magic,msg.request.sequence};
        if(MsgReply(rc,0,&reply,sizeof(reply))<0 && errno!=ESRCH) pulse::log("WARN","Reply failed");
    }
}
void client(int pid,int chid,pulse::Config cfg){
    Connection c{ConnectAttach(ND_LOCAL_NODE,pid,chid,_NTO_SIDE_CHANNEL,0)}; if(c.id<0) fail("ConnectAttach");
    std::vector<std::uint64_t> samples; samples.reserve(cfg.count);
    for(unsigned i=0;i<cfg.count;++i){Request req{magic,i};Reply rep{}; std::uint64_t ns=static_cast<std::uint64_t>(cfg.timeout_ms)*1000000;
        struct sigevent ev{}; SIGEV_UNBLOCK_INIT(&ev);
        auto start=pulse::now_ns();
        if(TimerTimeout(CLOCK_MONOTONIC,_NTO_TIMEOUT_SEND|_NTO_TIMEOUT_REPLY,&ev,&ns,nullptr)<0) fail("TimerTimeout");
        if(MsgSend(c.id,&req,sizeof(req),&rep,sizeof(rep))<0) fail("MsgSend");
        auto end=pulse::now_ns(); if(rep.signature!=magic || rep.sequence!=i) throw std::runtime_error("Invalid reply"); samples.push_back(end-start);
    }
    auto s=pulse::summarize(samples); std::cout<<std::fixed<<std::setprecision(3)<<"Samples: "<<samples.size()<<"\nRound trip (us): min="<<s.min<<" median="<<s.median<<" p95="<<s.p95<<" p99="<<s.p99<<" max="<<s.max<<" mean="<<s.mean<<'\n';
}
}
#endif
int main(int argc,char** argv){try{
    std::string cmd=argc>1?argv[1]:"--info";
    if(argc<=2 && cmd=="--version") std::cout<<"Pulse 0.3.0\n";
    else if(argc<=2 && cmd=="--info") {std::cout<<"Pulse 0.3.0 | Real-Time Systems Laboratory\n";pulse::info();}
    else if(argc<=2 && cmd=="--help") std::cout<<"pulse --info | --version | --server | --client PID CHANNEL [COUNT] [TIMEOUT_MS]\n";
#ifdef __QNXNTO__
    else if(argc==2 && cmd=="--server") server();
    else if(argc>=4 && argc<=6 && cmd=="--client"){pulse::Config c; if(argc>=5)c.count=pulse::number(argv[4],1,100000);if(argc==6)c.timeout_ms=pulse::number(argv[5],1,60000);client(pulse::number(argv[2],1,2147483647),pulse::number(argv[3],0,2147483647),c);}
#endif
    else throw std::invalid_argument("Invalid command; use --help"); return 0;
}catch(const std::exception& e){pulse::log("ERROR",e.what());return 1;}}
