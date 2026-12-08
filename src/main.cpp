#include "pulse/core.hpp"

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using pulse::Format;

void usage() {
    std::cout << "Usage:\n"
                 "  pulse --info\n"
                 "  pulse --version\n"
                 "  pulse --server [--priority N] [--fixed-priority]\n"
                 "  pulse --client PID CHANNEL [--count N] [--timeout-ms N] [--priority N]\n"
                 "                 [--json | --csv | --histogram]\n"
                 "  pulse --hog [--priority N] [--seconds N] [--busy-ms N] [--idle-ms N]\n"
                 "\n"
                 "Defaults: --count 100, --timeout-ms 1000. The older form\n"
                 "PID CHANNEL [COUNT] [TIMEOUT_MS] still works.\n"
                 "Priorities are 1 to 255. --fixed-priority stops the server taking on\n"
                 "the client's priority. The hog spins for --busy-ms, sleeps for --idle-ms,\n"
                 "and repeats for --seconds (defaults 5, 5 and 10).\n";
}

}  // namespace

#ifdef __QNXNTO__
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/neutrino.h>
#include <sys/netmgr.h>
#include <time.h>
#include <unistd.h>

namespace {

constexpr std::uint32_t magic = 0x50554c53;  // "PULS"
constexpr unsigned warmup_exchanges = 100;   // sent before measuring, not counted

struct Request { std::uint32_t signature, sequence; };
struct Reply   { std::uint32_t signature, sequence; };

[[noreturn]] void fail(const char* operation) {
    throw std::runtime_error(std::string(operation) + ": " + std::strerror(errno));
}

// RAII wrappers so the channel / connection are always released.
struct Channel {
    int id;
    explicit Channel(unsigned flags) : id(ChannelCreate(flags)) {}
    ~Channel() { if (id >= 0) ChannelDestroy(id); }
};

struct Connection {
    int id;
    ~Connection() { if (id >= 0) ConnectDetach(id); }
};

// The priority of the calling thread. (The pthread functions return the error
// number instead of setting errno.)
int current_priority() {
    int policy = 0;
    struct sched_param param{};
    const int rc = pthread_getschedparam(pthread_self(), &policy, &param);
    if (rc != 0)
        throw std::runtime_error(std::string("pthread_getschedparam: ") + std::strerror(rc));
    return param.sched_priority;
}

// Changes the priority of the calling thread. 0 means leave it as it is.
void set_priority(unsigned priority) {
    if (priority == 0)
        return;
    const int rc = pthread_setschedprio(pthread_self(), static_cast<int>(priority));
    if (rc != 0)
        throw std::runtime_error(std::string("pthread_setschedprio: ") + std::strerror(rc));
}

// Set by the signal handler, checked by the server loop. A signal makes
// MsgReceive() return EINTR, so a server that is waiting wakes up and sees it.
volatile sig_atomic_t stop_requested = 0;

void on_signal(int) { stop_requested = 1; }

void install_signal_handlers() {
    struct sigaction sa{};
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;  // no SA_RESTART, or the receive could be restarted
    if (sigaction(SIGINT, &sa, nullptr) < 0 || sigaction(SIGTERM, &sa, nullptr) < 0)
        fail("sigaction");
}

// Echo server: receive a Request, validate it, reply with the same sequence number.
// Ctrl+C (SIGINT) or kill (SIGTERM) stops it and the channel is destroyed on the way out.
//
// By default QNX raises the server to the priority of the client it is working for
// (priority inheritance). With --fixed-priority the channel is created with
// _NTO_CHF_FIXED_PRIORITY and the server keeps its own priority instead.
void server(const pulse::ServerArgs& args) {
    Channel channel(args.fixed_priority ? _NTO_CHF_FIXED_PRIORITY : 0);
    if (channel.id < 0)
        fail("ChannelCreate");
    set_priority(args.priority);
    install_signal_handlers();
    std::cout << "Server PID: " << getpid() << " channel: " << channel.id << std::endl;
    std::cout << "Server priority: " << current_priority()
              << (args.fixed_priority ? " (fixed, does not inherit)"
                                      : " (inherits the client's priority)")
              << std::endl;

    while (!stop_requested) {
        union {
            struct _pulse pulse_msg;
            Request request;
        } msg{};
        struct _msg_info info{};

        const int rcvid = MsgReceive(channel.id, &msg, sizeof(msg), &info);
        if (rcvid < 0) {
            if (errno == EINTR)
                continue;  // a signal: the loop condition checks stop_requested
            fail("MsgReceive");
        }
        if (rcvid == 0)
            continue;  // a pulse, not a message: nothing to reply to

        const bool well_formed = info.srcmsglen == sizeof(Request) &&
                                 info.msglen == sizeof(Request) &&
                                 msg.request.signature == magic;
        if (!well_formed) {
            MsgError(rcvid, EINVAL);
            continue;
        }

        const Reply reply{magic, msg.request.sequence};
        if (MsgReply(rcvid, 0, &reply, sizeof(reply)) < 0 && errno != ESRCH)
            pulse::log("WARN", "Reply failed");
    }
    std::cout << "Server stopped" << std::endl;
}

// Competes for the CPU: spins for busy_ms, sleeps for idle_ms, repeats for the given
// number of seconds. It stops early on Ctrl+C or kill. The sleeps matter: a hog that
// never slept, running above the server's priority, would starve the server for good.
void hog(const pulse::HogArgs& args) {
    install_signal_handlers();
    set_priority(args.priority);
    std::cout << "Hog PID: " << getpid() << " priority: " << current_priority() << ", busy " << args.busy_ms
              << " ms, idle " << args.idle_ms << " ms, for " << args.seconds << " s"
              << std::endl;

    const std::uint64_t end = pulse::now_ns() + std::uint64_t{args.seconds} * 1000000000ULL;
    while (!stop_requested && pulse::now_ns() < end) {
        const std::uint64_t busy_until = pulse::now_ns() + std::uint64_t{args.busy_ms} * 1000000ULL;
        while (!stop_requested && pulse::now_ns() < busy_until) {
        }
        if (args.idle_ms > 0) {
            struct timespec idle{};
            idle.tv_sec = args.idle_ms / 1000;
            idle.tv_nsec = static_cast<long>(args.idle_ms % 1000) * 1000000L;
            nanosleep(&idle, nullptr);  // a signal ends the sleep early; the loop checks it
        }
    }
    std::cout << "Hog stopped" << std::endl;
}

// Latency client: time MsgSend() round trips to the server and print statistics.
void client(const pulse::ClientArgs& args) {
    const pulse::Config& cfg = args.config;
    const Format format = args.format;
    Connection conn{ConnectAttach(ND_LOCAL_NODE, args.pid, args.channel, _NTO_SIDE_CHANNEL, 0)};
    if (conn.id < 0)
        fail("ConnectAttach");
    set_priority(args.priority);

    const std::uint64_t timeout_ns = static_cast<std::uint64_t>(cfg.timeout_ms) * 1000000ULL;

    // One exchange. Returns the duration of MsgSend() only: arming the timeout
    // happens before the clock starts, so it is not part of the measurement.
    auto exchange = [&](std::uint32_t sequence) -> std::uint64_t {
        const Request req{magic, sequence};
        Reply rep{};

        struct sigevent ev{};
        SIGEV_UNBLOCK_INIT(&ev);
        std::uint64_t timeout = timeout_ns;
        if (TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY,
                         &ev, &timeout, nullptr) < 0)
            fail("TimerTimeout");

        const std::uint64_t start = pulse::now_ns();
        if (MsgSend(conn.id, &req, sizeof(req), &rep, sizeof(rep)) < 0)
            fail("MsgSend");
        const std::uint64_t end = pulse::now_ns();

        if (rep.signature != magic || rep.sequence != sequence)
            throw std::runtime_error("Invalid reply");
        return end - start;
    };

    for (unsigned i = 0; i < warmup_exchanges; ++i)
        exchange(i);

    std::vector<std::uint64_t> samples;
    samples.reserve(cfg.count);
    for (unsigned i = 0; i < cfg.count; ++i)
        samples.push_back(exchange(i));

    if (format == Format::csv) {
        // Raw data, one line per sample, exact nanoseconds.
        std::cout << "sequence,latency_ns\n";
        for (std::size_t i = 0; i < samples.size(); ++i)
            std::cout << i << ',' << samples[i] << '\n';
        return;
    }

    if (format == Format::histogram) {
        pulse::print_histogram(std::cout, pulse::histogram(samples));
        return;
    }

    const auto s = pulse::summarize(samples);
    std::cout << std::fixed << std::setprecision(3);
    if (format == Format::json) {
        std::cout << "{\"samples\":" << samples.size()
                  << ",\"warmup\":" << warmup_exchanges
                  << ",\"priority\":" << current_priority()
                  << ",\"min_us\":" << s.min << ",\"median_us\":" << s.median
                  << ",\"p95_us\":" << s.p95 << ",\"p99_us\":" << s.p99
                  << ",\"max_us\":" << s.max << ",\"mean_us\":" << s.mean << "}\n";
        return;
    }
    std::cout << "Samples: " << samples.size() << "\n"
              << "Client priority: " << current_priority() << "\n"
              << "Method: MsgSend only (timeout setup excluded), "
              << warmup_exchanges << " warm-up exchanges\n"
              << "Round trip (us): min=" << s.min << " median=" << s.median
              << " p95=" << s.p95 << " p99=" << s.p99
              << " max=" << s.max << " mean=" << s.mean << '\n';
}

}  // namespace
#endif  // __QNXNTO__

int main(int argc, char** argv) {
    try {
        const std::vector<std::string> args(argv + 1, argv + argc);
        const std::string cmd = args.empty() ? "--info" : args[0];
        const std::vector<std::string> rest =
            args.empty() ? std::vector<std::string>{}
                         : std::vector<std::string>(args.begin() + 1, args.end());

        if (cmd == "--version" && rest.empty()) {
            std::cout << "Pulse " << pulse::version() << "\n";
        } else if (cmd == "--info" && rest.empty()) {
            std::cout << "Pulse " << pulse::version() << " | Real-Time Systems Laboratory\n";
            pulse::info();
        } else if (cmd == "--help" && rest.empty()) {
            usage();
        } else if (cmd == "--server") {
            const pulse::ServerArgs a = pulse::parse_server_args(rest);
#ifdef __QNXNTO__
            server(a);
#else
            (void)a;
            throw std::runtime_error("--server needs QNX");
#endif
        } else if (cmd == "--hog") {
            const pulse::HogArgs a = pulse::parse_hog_args(rest);
#ifdef __QNXNTO__
            hog(a);
#else
            (void)a;
            throw std::runtime_error("--hog needs QNX");
#endif
        } else if (cmd == "--client") {
            // Checked on every platform, so bad arguments get a clear error anywhere.
            const pulse::ClientArgs a = pulse::parse_client_args(rest);
#ifdef __QNXNTO__
            client(a);
#else
            (void)a;
            throw std::runtime_error("--client needs QNX");
#endif
        } else {
            throw std::invalid_argument("Invalid command; use --help");
        }
        return 0;
    } catch (const std::exception& e) {
        pulse::log("ERROR", e.what());
        return 1;
    }
}