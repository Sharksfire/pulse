#include "pulse/core.hpp"

#include <algorithm>
#include <chrono>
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

ClientArgs parse_client_args(const std::vector<std::string>& args) {
    ClientArgs out;
    std::vector<std::string> positional;
    bool format_set = false;
    bool count_set = false;
    bool timeout_set = false;

    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];

        if (a == "--json" || a == "--csv") {
            if (format_set)
                throw std::invalid_argument("Use only one of --json and --csv");
            format_set = true;
            out.format = (a == "--json") ? Format::json : Format::csv;
        } else if (a == "--count" || a == "--timeout-ms") {
            if (i + 1 >= args.size())
                throw std::invalid_argument(a + " needs a value");
            const std::string& value = args[++i];
            if (a == "--count") {
                if (count_set)
                    throw std::invalid_argument("--count given twice");
                out.config.count = number(value.c_str(), 1, 100000);
                count_set = true;
            } else {
                if (timeout_set)
                    throw std::invalid_argument("--timeout-ms given twice");
                out.config.timeout_ms = number(value.c_str(), 1, 60000);
                timeout_set = true;
            }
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
            "Usage: --client PID CHANNEL [--count N] [--timeout-ms N] [--json|--csv]");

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