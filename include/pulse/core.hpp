#pragma once
#include <cstdint>
#include <string>
#include <vector>
namespace pulse {
struct Config { unsigned count=100; unsigned timeout_ms=1000; };
unsigned number(const char* text, unsigned min, unsigned max);
void log(const char* level, const std::string& message);
std::uint64_t now_ns();
struct Stats { double min, median, p95, p99, max, mean; };
Stats summarize(std::vector<std::uint64_t> samples);
void info();
}
