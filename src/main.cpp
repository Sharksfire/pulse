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

enum class Format { text, csv, json };

}  // namespace

#ifdef __QNXNTO__
#include <signal.h>
#include <stdlib.h>
#include <sys/neutrino.h>
#include <sys/netmgr.h>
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
    int id = ChannelCreate(0);
    ~Channel() { if (id >= 0) ChannelDestroy(id); }
};

struct Connection {
    int id;
    ~Connection() { if (id >= 0) ConnectDetach(id); }
};

// Echo server: receive a Request, validate it, reply with the same sequence number.
void server() {
    Channel channel;
    if (channel.id < 0)
        fail("ChannelCreate");
    std::cout << "Server PID: " << getpid() << " channel: " << channel.id << std::endl;

    for (;;) {
        union {
            struct _pulse pulse_msg;
            Request request;
        } msg{};
        struct _msg_info info{};

        const int rcvid = MsgReceive(channel.id, &msg, sizeof(msg), &info);
        if (rcvid < 0) {
            if (errno == EINTR)
                continue;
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
}

// Latency client: time MsgSend() round trips to the server and print statistics.
void client(int pid, int chid, pulse::Config cfg, Format format) {
    Connection conn{ConnectAttach(ND_LOCAL_NODE, pid, chid, _NTO_SIDE_CHANNEL, 0)};
    if (conn.id < 0)
        fail("ConnectAttach");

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

    const auto s = pulse::summarize(samples);
    std::cout << std::fixed << std::setprecision(3);
    if (format == Format::json) {
        std::cout << "{\"samples\":" << samples.size()
                  << ",\"warmup\":" << warmup_exchanges
                  << ",\"min_us\":" << s.min << ",\"median_us\":" << s.median
                  << ",\"p95_us\":" << s.p95 << ",\"p99_us\":" << s.p99
                  << ",\"max_us\":" << s.max << ",\"mean_us\":" << s.mean << "}\n";
        return;
    }
    std::cout << "Samples: " << samples.size() << "\n"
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
        std::vector<std::string> args(argv + 1, argv + argc);

        // Optional trailing output-format flag (only meaningful for --client).
        Format format = Format::text;
        if (!args.empty() && (args.back() == "--json" || args.back() == "--csv")) {
            format = args.back() == "--json" ? Format::json : Format::csv;
            args.pop_back();
        }

        const std::string cmd = args.empty() ? "--info" : args[0];
        const std::size_t n = args.size();  // command word plus its arguments
        if (format != Format::text && cmd != "--client")
            throw std::invalid_argument("--json/--csv only apply to --client");

        if (n <= 1 && cmd == "--version") {
            std::cout << "Pulse " << pulse::version() << "\n";
        } else if (n <= 1 && cmd == "--info") {
            std::cout << "Pulse " << pulse::version() << " | Real-Time Systems Laboratory\n";
            pulse::info();
        } else if (n <= 1 && cmd == "--help") {
            std::cout << "pulse --info | --version | --server | "
                         "--client PID CHANNEL [COUNT] [TIMEOUT_MS] [--json|--csv]\n";
#ifdef __QNXNTO__
        } else if (n == 1 && cmd == "--server") {
            server();
        } else if (n >= 3 && n <= 5 && cmd == "--client") {
            pulse::Config cfg;
            if (n >= 4)
                cfg.count = pulse::number(args[3].c_str(), 1, 100000);
            if (n == 5)
                cfg.timeout_ms = pulse::number(args[4].c_str(), 1, 60000);
            client(pulse::number(args[1].c_str(), 1, 2147483647),
                   pulse::number(args[2].c_str(), 0, 2147483647), cfg, format);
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