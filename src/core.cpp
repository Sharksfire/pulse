#include "pulse/core.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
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

void log(const char* level, const std::string& message) {
    std::cerr << '[' << level << "] " << message << '\n';
}

std::uint64_t now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// Nearest-rank percentiles on the sorted samples: value at index ceil(q*N)-1.
// For an even N the median is therefore the lower of the two middle values.
Stats summarize(std::vector<std::uint64_t> s) {
    if (s.empty())
        throw std::invalid_argument("No samples");
    std::sort(s.begin(), s.end());

    auto percentile = [&](double q) {
        const auto rank = static_cast<std::size_t>(std::ceil(q * s.size()));
        return s[rank - 1] / 1000.0;
    };
    const double mean = std::accumulate(s.begin(), s.end(), 0.0) / s.size() / 1000.0;

    return {s.front() / 1000.0, percentile(.5), percentile(.95),
            percentile(.99),    s.back() / 1000.0, mean};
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