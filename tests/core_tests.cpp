#include "pulse/core.hpp"

#include <cstdint>
#include <iostream>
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
    check(throws([] { pulse::parse_client_args({"1234", "5", "100", "--count", "200"}); }),
          "count given twice");
    check(throws([] { pulse::parse_client_args({"1234", "5", "1", "2", "3"}); }),
          "too many bare numbers");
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
    test_clock();

    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "Core tests passed\n";
    return 0;
}