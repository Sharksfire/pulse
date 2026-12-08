#pragma once
#include <cstddef>
#include <cstdint>
#include <iosfwd>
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

enum class Format { text, csv, json, histogram };

// What "--client" needs, taken from the command line.
struct ClientArgs {
    int pid = 0;
    int channel = 0;
    Config config;
    Format format = Format::text;
};

// args is everything after "--client". Throws std::invalid_argument or
// std::out_of_range if something is missing or wrong.
ClientArgs parse_client_args(const std::vector<std::string>& args);

unsigned number(const char* text, unsigned min, unsigned max);
void log(const char* level, const std::string& message);
std::uint64_t now_ns();

// All values are in microseconds.
struct Stats {
    double min, median, p95, p99, max, mean;
};
Stats summarize(std::vector<std::uint64_t> samples);  // samples in nanoseconds

// One bar of the latency histogram: samples with lower_ns <= value < upper_ns.
struct Bucket {
    std::uint64_t lower_ns, upper_ns;
    std::size_t count;
};

// Log-spaced buckets, four per doubling (edges 4, 5, 6, 7, 8, 10, 12, 14, 16, 20, ...
// nanoseconds). The edges are fixed, so two runs can be compared bucket for bucket.
// Returns only the buckets that have samples, lowest first. samples are nanoseconds.
std::vector<Bucket> histogram(const std::vector<std::uint64_t>& samples);

// Prints the buckets as a table: range in microseconds, count, percent, running
// percent and a bar.
void print_histogram(std::ostream& out, const std::vector<Bucket>& buckets);

void info();

}  // namespace pulse