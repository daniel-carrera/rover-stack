// CHECK_EQ(got, expected) counts a failure and prints both; kit::finish() prints the tally and gives the exit status.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <type_traits>
#include <cmath>

// local dependency
#include "src/clock.hpp"

namespace kit {

inline int checks = 0;
inline int failures = 0;
inline const char* current_test = "";

template <typename T>
std::string show(const T& value) {
    std::ostringstream out;
    if constexpr (std::is_same_v<T, bool>) {
        out << (value ? "true" : "false");
    } else if constexpr (std::is_integral_v<T>) {
        const auto wide = static_cast<unsigned long long>(value);
        out << wide << " (0x" << std::hex << std::setw(static_cast<int>(2 * sizeof(T))) << std::setfill('0') << wide
            << ")";
    } else {
        out << value;
    }
    return out.str();
}

template <typename T>
std::string show(const std::optional<T>& value) {
    return value ? show(*value) : std::string("nothing");
}

template <typename T>
void equal(const T& got, const T& expected, const char* what, const std::string& label, const char* file, int line) {
    ++checks;
    if (got == expected) {
        return;
    }
    ++failures;
    if (failures <= 10) {
        std::cout << "  " << current_test << " / " << label << "\n"
                  << "  " << what << "    (" << file << ":" << line << ")\n"
                  << "         got: " << show(got) << "\n"
                  << "    expected: " << show(expected) << "\n";
    }
}

template <typename E> requires std::is_enum_v<E>
void equal_enum(const E& got, const E& expected, const char* what, const std::string& label, const char* file, int line){
    return equal(static_cast<int>(got), static_cast<int>(expected), what, label, file, line);
}

inline int finish() {
    if (failures > 6) {
        std::cout << "  ... and " << failures - 6 << " more\n";
    }
    std::cout << checks - failures << " of " << checks << " checks pass\n";
    return failures == 0 ? 0 : 1;
}


}  // namespace kit

#define CHECK_EQ(got, expected) kit::equal((got), (expected), #got, "", __FILE__, __LINE__)
#define CHECK_EQ_L(got, expected, label) kit::equal((got), (expected), #got, (label), __FILE__, __LINE__)
#define CHECK_EQ_E(got, expected, label) kit::equal_enum((got), (expected), #got, (label), __FILE__, __LINE__)

inline bool check_double_equal(const double test, const double correct, const std::string& label) {
    double abs_diff = std::abs(test - correct);
    bool same = abs_diff < 1e-9;
    CHECK_EQ_L(same, true, label);
    if (!same){
        std::printf("Doubles are not equal: %.17g doesn't match %.17g by %.17g\n", test, correct, abs_diff);
        return false;
    }
    return true;
}

// Taking the time point, the start, and the reason, returning the string
inline std::string at_ms(Time now, Time start, const std::string& what){
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count();
    return "tick " + std::to_string(ms) + " ms. " + what;
}
