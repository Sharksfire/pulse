#include "pulse/core.hpp"

#include <algorithm>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <stdlib.h>
#include <sys/utsname.h>
#include <unistd.h>

namespace pulse {

unsigned number(const char* text, unsigned min, unsigned max) {
    const std::string s(text);
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos)
        throw std::invalid_argument("Expected unsigned integer");

    const auto n = std::stoul(s);
    if (n < min || n > max)
        throw std::out_of_range("Value outside allowed range");
    return static_cast<unsigned>(n);
}

namespace {

// The value after an option such as "--count 5". Moves i onto the value.
const std::string& option_value(const std::vector<std::string>& args, std::size_t& i) {
    if (i + 1 >= args.size())
        throw std::invalid_argument(args[i] + " needs a value");
    return args[++i];
}

// Reads a number for an option that may only be given once.
void set_number(unsigned& target, bool& seen, const std::string& name,
                const std::string& value, unsigned min, unsigned max) {
    if (seen)
        throw std::invalid_argument(name + " given twice");
    target = number(value.c_str(), min, max);
    seen = true;
}

}  // namespace

ClientArgs parse_client_args(const std::vector<std::string>& args) {
    ClientArgs out;
    std::vector<std::string> positional;
    bool format_set = false;
    bool count_set = false;
    bool timeout_set = false;
    bool priority_set = false;

    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];

        if (a == "--json" || a == "--csv" || a == "--histogram") {
            if (format_set)
                throw std::invalid_argument("Use only one of --json, --csv and --histogram");
            format_set = true;
            out.format = (a == "--json")  ? Format::json
                         : (a == "--csv") ? Format::csv
                                          : Format::histogram;
        } else if (a == "--count") {
            set_number(out.config.count, count_set, a, option_value(args, i), 1, 100000);
        } else if (a == "--timeout-ms") {
            set_number(out.config.timeout_ms, timeout_set, a, option_value(args, i), 1, 60000);
        } else if (a == "--priority") {
            set_number(out.priority, priority_set, a, option_value(args, i), 1, 255);
        } else if (a == "--malformed") {
            if (out.malformed)
                throw std::invalid_argument("--malformed given twice");
            out.malformed = true;
        } else if (a.rfind("--", 0) == 0) {
            throw std::invalid_argument("Unknown option: " + a);
        } else {
            positional.push_back(a);
        }
    }

    // PID and CHANNEL come first. The older form also allowed COUNT and
    // TIMEOUT_MS as bare numbers after them, so that still works.
    if (positional.size() < 2 || positional.size() > 4)
        throw std::invalid_argument(
            "Usage: --client PID CHANNEL [--count N] [--timeout-ms N] [--priority N] "
            "[--json|--csv|--histogram] [--malformed]");

    out.pid = static_cast<int>(number(positional[0].c_str(), 1, 2147483647));
    out.channel = static_cast<int>(number(positional[1].c_str(), 0, 2147483647));

    if (positional.size() >= 3) {
        if (count_set)
            throw std::invalid_argument("COUNT given twice");
        out.config.count = number(positional[2].c_str(), 1, 100000);
    }
    if (positional.size() == 4) {
        if (timeout_set)
            throw std::invalid_argument("TIMEOUT_MS given twice");
        out.config.timeout_ms = number(positional[3].c_str(), 1, 60000);
    }
    return out;
}

ServerArgs parse_server_args(const std::vector<std::string>& args) {
    ServerArgs out;
    bool priority_set = false, threads_set = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--threads") {
            set_number(out.threads, threads_set, a, option_value(args, i), 1, 64);
        } else if (a == "--fixed-priority") {
            if (out.fixed_priority)
                throw std::invalid_argument("--fixed-priority given twice");
            out.fixed_priority = true;
        } else if (a == "--priority") {
            set_number(out.priority, priority_set, a, option_value(args, i), 1, 255);
        } else {
            throw std::invalid_argument("Usage: --server [--priority N] [--fixed-priority] [--threads N]");
        }
    }
    return out;
}

HogArgs parse_hog_args(const std::vector<std::string>& args) {
    HogArgs out;
    bool priority_set = false, seconds_set = false, busy_set = false, idle_set = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--priority")
            set_number(out.priority, priority_set, a, option_value(args, i), 1, 255);
        else if (a == "--seconds")
            set_number(out.seconds, seconds_set, a, option_value(args, i), 1, 3600);
        else if (a == "--busy-ms")
            set_number(out.busy_ms, busy_set, a, option_value(args, i), 1, 1000);
        else if (a == "--idle-ms")
            set_number(out.idle_ms, idle_set, a, option_value(args, i), 0, 1000);
        else
            throw std::invalid_argument(
                "Usage: --hog [--priority N] [--seconds N] [--busy-ms N] [--idle-ms N]");
    }
    return out;
}

void log(const char* level, const std::string& message) {
    std::cerr << '[' << level << "] " << message << '\n';
}

std::uint64_t now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// Nearest-rank percentiles on the sorted samples: the value at rank
// ceil(p * N). For an even N the median is therefore the lower of the two
// middle values.
Stats summarize(std::vector<std::uint64_t> s) {
    if (s.empty())
        throw std::invalid_argument("No samples");
    std::sort(s.begin(), s.end());

    // permille is the percentile times ten (500 = median, 950 = p95). Working
    // out the rank in whole numbers means it can't be off by one from
    // floating-point rounding.
    auto percentile = [&](std::size_t permille) {
        const std::size_t rank = (permille * s.size() + 999) / 1000;
        return s[rank - 1] / 1000.0;
    };
    const double mean = std::accumulate(s.begin(), s.end(), 0.0) / s.size() / 1000.0;

    return {s.front() / 1000.0, percentile(500), percentile(950),
            percentile(990),    s.back() / 1000.0, mean};
}

namespace {

// Bucket n starts at (4 + n % 4) << (n / 4): four buckets per doubling.
std::uint64_t bucket_edge(std::size_t n) { return (4 + n % 4) << (n / 4); }

std::size_t bucket_index(std::uint64_t ns) {
    if (ns < 4)
        return 0;  // bucket 0 also takes everything below its first edge
    unsigned k = 2;  // k = floor(log2(ns))
    while ((ns >> (k + 1)) != 0)
        ++k;
    // The two bits under the top bit pick one of the four buckets in this doubling.
    return 4 * (k - 2) + ((ns >> (k - 2)) & 3);
}

}  // namespace

std::vector<Bucket> histogram(const std::vector<std::uint64_t>& samples) {
    std::vector<std::size_t> counts;
    for (const std::uint64_t ns : samples) {
        const std::size_t i = bucket_index(ns);
        if (i >= counts.size())
            counts.resize(i + 1, 0);
        ++counts[i];
    }

    std::vector<Bucket> out;
    for (std::size_t i = 0; i < counts.size(); ++i) {
        if (counts[i] == 0)
            continue;
        out.push_back({i == 0 ? 0 : bucket_edge(i), bucket_edge(i + 1), counts[i]});
    }
    return out;
}

void print_histogram(std::ostream& out, const std::vector<Bucket>& buckets) {
    std::size_t total = 0, biggest = 0;
    for (const Bucket& b : buckets) {
        total += b.count;
        biggest = std::max(biggest, b.count);
    }

    out << "Latency histogram: " << total << " samples, log-spaced buckets\n"
        << "  from_us     to_us      count   percent  cumulative\n";
    constexpr std::size_t bar_width = 40;
    std::size_t running = 0;
    out << std::fixed;
    for (const Bucket& b : buckets) {
        running += b.count;
        // Every bucket that has samples gets at least one '#', so the tail is visible.
        const std::size_t bar = std::max<std::size_t>(1, b.count * bar_width / biggest);
        out << std::setprecision(3) << std::setw(10) << b.lower_ns / 1000.0 << ' '
            << std::setw(9) << b.upper_ns / 1000.0 << ' ' << std::setw(10) << b.count
            << std::setprecision(2) << ' ' << std::setw(8) << 100.0 * b.count / total << '%'
            << ' ' << std::setw(10) << 100.0 * running / total << "%  "
            << std::string(bar, '#') << '\n';
    }
}

void info() {
    struct utsname u {};
    if (uname(&u) != 0)
        throw std::runtime_error("uname failed");
    std::cout << "OS: " << u.sysname << " " << u.release
              << "\nMachine: " << u.machine
              << "\nHost: " << u.nodename
              << "\nPID: " << getpid() << '\n';
}

}  // namespace pulse