#include "pulse/core.hpp"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::cerr << "FAIL: " << what << '\n';
        ++failures;
    }
}

// True if f() throws any standard exception.
template <typename F>
bool throws(F&& f) {
    try {
        f();
    } catch (const std::exception&) {
        return true;
    }
    return false;
}

void test_number() {
    check(pulse::number("42", 1, 100) == 42, "number accepts a valid value");
    check(pulse::number("1", 1, 100) == 1, "number accepts the minimum");
    check(pulse::number("100", 1, 100) == 100, "number accepts the maximum");
    check(throws([] { pulse::number("-1", 1, 100); }), "number rejects a negative");
    check(throws([] { pulse::number("abc", 1, 100); }), "number rejects text");
    check(throws([] { pulse::number("", 1, 100); }), "number rejects an empty string");
    check(throws([] { pulse::number("0", 1, 100); }), "number rejects below the minimum");
    check(throws([] { pulse::number("101", 1, 100); }), "number rejects above the maximum");
}

void test_summarize() {
    // Samples are nanoseconds, results are microseconds.
    const auto s = pulse::summarize({1000, 2000, 3000, 4000});
    check(s.min == 1 && s.max == 4, "min and max");
    check(s.median == 2, "median is the lower middle value");
    check(s.p95 == 4 && s.p99 == 4, "high percentiles on four samples");
    check(s.mean == 2.5, "mean");

    const auto u = pulse::summarize({4000, 1000, 3000, 2000});
    check(u.min == 1 && u.median == 2 && u.max == 4, "input order does not matter");

    const auto one = pulse::summarize({7000});
    check(one.min == 7 && one.median == 7 && one.p99 == 7 && one.max == 7,
          "a single sample");

    // 1 us to 100 us: nearest rank picks the value at that rank.
    std::vector<std::uint64_t> hundred;
    for (std::uint64_t i = 1; i <= 100; ++i)
        hundred.push_back(i * 1000);
    const auto h = pulse::summarize(hundred);
    check(h.median == 50 && h.p95 == 95 && h.p99 == 99, "100 samples");

    // 1 us to 140 us. 95% of 140 is exactly 133, so p95 must be 133 and not 134.
    std::vector<std::uint64_t> many;
    for (std::uint64_t i = 1; i <= 140; ++i)
        many.push_back(i * 1000);
    check(pulse::summarize(many).p95 == 133, "p95 rank is exact when N * 0.95 is whole");

    check(throws([] { pulse::summarize({}); }), "summarize rejects no samples");
}

void test_client_args() {
    const auto a = pulse::parse_client_args({"1234", "5"});
    check(a.pid == 1234 && a.channel == 5, "pid and channel");
    check(a.config.count == 100 && a.config.timeout_ms == 1000, "defaults");
    check(a.format == pulse::Format::text, "default format is text");

    const auto b = pulse::parse_client_args(
        {"1234", "5", "--count", "500", "--timeout-ms", "2000", "--json"});
    check(b.config.count == 500 && b.config.timeout_ms == 2000, "named options");
    check(b.format == pulse::Format::json, "json flag");

    // Options can come before the pid and channel too.
    const auto c = pulse::parse_client_args({"--csv", "--count", "10", "1234", "0"});
    check(c.pid == 1234 && c.channel == 0 && c.config.count == 10, "options first");
    check(c.format == pulse::Format::csv, "csv flag");

    const auto h = pulse::parse_client_args({"1234", "5", "--histogram", "--count", "50"});
    check(h.format == pulse::Format::histogram && h.config.count == 50, "histogram flag");

    // The older form with bare numbers still works.
    const auto d = pulse::parse_client_args({"1234", "5", "1000", "1000", "--json"});
    check(d.config.count == 1000 && d.config.timeout_ms == 1000, "bare count and timeout");

    check(throws([] { pulse::parse_client_args({}); }), "missing pid and channel");
    check(throws([] { pulse::parse_client_args({"1234"}); }), "missing channel");
    check(throws([] { pulse::parse_client_args({"0", "5"}); }), "pid below 1");
    check(throws([] { pulse::parse_client_args({"abc", "5"}); }), "pid is not a number");
    check(throws([] { pulse::parse_client_args({"1234", "5", "--count"}); }),
          "option without a value");
    check(throws([] { pulse::parse_client_args({"1234", "5", "--count", "0"}); }),
          "count below 1");
    check(throws([] { pulse::parse_client_args({"1234", "5", "--count", "100001"}); }),
          "count above the limit");
    check(throws([] { pulse::parse_client_args({"1234", "5", "--bogus"}); }),
          "unknown option");
    check(throws([] { pulse::parse_client_args({"1234", "5", "--json", "--csv"}); }),
          "two formats");
    check(throws([] { pulse::parse_client_args({"1234", "5", "--csv", "--histogram"}); }),
          "histogram and csv together");
    check(throws([] { pulse::parse_client_args({"1234", "5", "100", "--count", "200"}); }),
          "count given twice");
    check(throws([] { pulse::parse_client_args({"1234", "5", "1", "2", "3"}); }),
          "too many bare numbers");
}

void test_malformed_args() {
    check(!pulse::parse_client_args({"1234", "5"}).malformed, "malformed defaults to off");

    const auto a = pulse::parse_client_args({"1234", "5", "--malformed"});
    check(a.malformed && a.pid == 1234 && a.channel == 5, "malformed flag");

    // The flag can come first, and can sit next to other options.
    const auto b = pulse::parse_client_args({"--malformed", "1234", "5"});
    check(b.malformed && b.pid == 1234 && b.channel == 5, "malformed flag first");
    const auto c = pulse::parse_client_args({"1234", "5", "--malformed", "--timeout-ms", "500"});
    check(c.malformed && c.config.timeout_ms == 500, "malformed with a timeout");

    check(throws([] { pulse::parse_client_args({"1234", "5", "--malformed", "--malformed"}); }),
          "malformed given twice");
    check(throws([] { pulse::parse_server_args({"--malformed"}); }),
          "malformed is not a server option");
}

void test_priority_args() {
    const auto c = pulse::parse_client_args({"1234", "5", "--priority", "30"});
    check(c.priority == 30, "client priority");
    check(pulse::parse_client_args({"1234", "5"}).priority == 0, "client priority defaults to unset");
    check(throws([] { pulse::parse_client_args({"1234", "5", "--priority", "0"}); }),
          "client priority below 1");
    check(throws([] { pulse::parse_client_args({"1234", "5", "--priority", "256"}); }),
          "client priority above 255");
    check(throws([] { pulse::parse_client_args({"1234", "5", "--priority"}); }),
          "client priority without a value");
    check(throws([] {
              pulse::parse_client_args({"1234", "5", "--priority", "5", "--priority", "6"});
          }),
          "client priority given twice");

    const auto s0 = pulse::parse_server_args({});
    check(s0.priority == 0 && !s0.fixed_priority, "server defaults");
    const auto s1 = pulse::parse_server_args({"--priority", "10", "--fixed-priority"});
    check(s1.priority == 10 && s1.fixed_priority, "server priority and fixed priority");
    const auto s2 = pulse::parse_server_args({"--fixed-priority"});
    check(s2.priority == 0 && s2.fixed_priority, "fixed priority alone");
    check(throws([] { pulse::parse_server_args({"--fixed-priority", "--fixed-priority"}); }),
          "fixed priority given twice");
    check(throws([] { pulse::parse_server_args({"--priority", "x"}); }),
          "server priority is not a number");
    check(s0.threads == 1, "server defaults to one thread");
    check(pulse::parse_server_args({"--threads", "8"}).threads == 8, "server threads");
    check(pulse::parse_server_args({"--threads", "64"}).threads == 64, "server threads upper limit");
    check(throws([] { pulse::parse_server_args({"--threads", "0"}); }), "server zero threads");
    check(throws([] { pulse::parse_server_args({"--threads", "65"}); }), "server too many threads");
    check(throws([] { pulse::parse_server_args({"--threads", "2", "--threads", "3"}); }),
          "server threads given twice");
    check(throws([] { pulse::parse_server_args({"--bogus"}); }), "server unknown option");
    check(throws([] { pulse::parse_server_args({"1234"}); }), "server stray argument");

    const auto h0 = pulse::parse_hog_args({});
    check(h0.priority == 0 && h0.seconds == 10 && h0.busy_ms == 5 && h0.idle_ms == 5,
          "hog defaults");
    const auto h1 = pulse::parse_hog_args(
        {"--priority", "20", "--seconds", "30", "--busy-ms", "8", "--idle-ms", "0"});
    check(h1.priority == 20 && h1.seconds == 30 && h1.busy_ms == 8 && h1.idle_ms == 0,
          "hog options, including an idle time of 0");
    check(throws([] { pulse::parse_hog_args({"--seconds", "0"}); }), "hog seconds below 1");
    check(throws([] { pulse::parse_hog_args({"--seconds", "3601"}); }), "hog seconds above limit");
    check(throws([] { pulse::parse_hog_args({"--busy-ms", "0"}); }), "hog busy time below 1");
    check(throws([] { pulse::parse_hog_args({"--idle-ms", "1001"}); }), "hog idle time above limit");
    check(throws([] { pulse::parse_hog_args({"--busy-ms"}); }), "hog option without a value");
    check(throws([] { pulse::parse_hog_args({"--bogus"}); }), "hog unknown option");
}

void test_histogram() {
    check(pulse::histogram({}).empty(), "no samples, no buckets");

    // 1000 falls in [896, 1024), 1100 in [1024, 1280), 2000 in [1792, 2048).
    const auto a = pulse::histogram({2000, 1000, 1100});
    check(a.size() == 3, "three separate buckets");
    check(a.size() == 3 && a[0].lower_ns == 896 && a[0].upper_ns == 1024 && a[0].count == 1,
          "first bucket, and input order does not matter");
    check(a.size() == 3 && a[1].lower_ns == 1024 && a[1].upper_ns == 1280, "second bucket");
    check(a.size() == 3 && a[2].lower_ns == 1792 && a[2].upper_ns == 2048, "third bucket");

    // 1300, 1400 and 1500 are all in [1280, 1536).
    const auto b = pulse::histogram({1300, 1400, 1500});
    check(b.size() == 1 && b[0].count == 3 && b[0].lower_ns == 1280 && b[0].upper_ns == 1536,
          "samples in one bucket are counted together");

    // A value on an edge belongs to the bucket that starts there.
    const auto c = pulse::histogram({7, 8});
    check(c.size() == 2 && c[0].lower_ns == 7 && c[0].upper_ns == 8 && c[1].lower_ns == 8 &&
              c[1].upper_ns == 10,
          "edge value goes in the bucket above it");

    // Anything under the first edge goes in the lowest bucket, which starts at 0.
    const auto d = pulse::histogram({0, 3});
    check(d.size() == 1 && d[0].lower_ns == 0 && d[0].upper_ns == 5 && d[0].count == 2,
          "tiny values share the lowest bucket");

    // Every sample is counted once, and the buckets run in order with no gaps
    // or overlaps.
    std::vector<std::uint64_t> many;
    for (std::uint64_t i = 1; i <= 5000; ++i)
        many.push_back(i);
    const auto e = pulse::histogram(many);
    std::size_t total = 0;
    bool ordered = true;
    for (std::size_t i = 0; i < e.size(); ++i) {
        total += e[i].count;
        if (e[i].lower_ns >= e[i].upper_ns || (i > 0 && e[i].lower_ns != e[i - 1].upper_ns))
            ordered = false;
    }
    check(total == many.size(), "bucket counts add up to the sample count");
    check(ordered, "buckets are in order and touch each other");

    // Largest bucket ratio stays at 1.25 or less, so the spacing really is log-like.
    bool ratio_ok = true;
    for (const auto& x : e)
        if (x.lower_ns >= 4 && x.upper_ns * 4 > x.lower_ns * 5)
            ratio_ok = false;
    check(ratio_ok, "each bucket is at most 25% wider than its lower edge");

    std::ostringstream text;
    pulse::print_histogram(text, a);
    const std::string t = text.str();
    check(t.find("3 samples") != std::string::npos, "printed table has the sample count");
    check(t.find("100.00%") != std::string::npos, "last cumulative value is 100%");
    check(std::count(t.begin(), t.end(), '\n') == 5, "header (2 lines) plus one line per bucket");
}

void test_clock() {
    const auto a = pulse::now_ns();
    const auto b = pulse::now_ns();
    check(b >= a, "clock does not go backwards");
}

}  // namespace

int main() {
    test_number();
    test_summarize();
    test_client_args();
    test_malformed_args();
    test_priority_args();
    test_histogram();
    test_clock();

    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "Core tests passed\n";
    return 0;
}