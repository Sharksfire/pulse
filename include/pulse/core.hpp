#pragma once
#include <cstdint>
#include <string>
#include <vector>

#ifndef PULSE_VERSION
#define PULSE_VERSION "unknown"
#endif

namespace pulse {

inline const char* version() { return PULSE_VERSION; }

struct Config {
    unsigned count = 100;
    unsigned timeout_ms = 1000;
};

unsigned number(const char* text, unsigned min, unsigned max);
void log(const char* level, const std::string& message);
std::uint64_t now_ns();

// All values are in microseconds.
struct Stats {
    double min, median, p95, p99, max, mean;
};
Stats summarize(std::vector<std::uint64_t> samples);  // samples in nanoseconds

void info();

}  // namespace pulse