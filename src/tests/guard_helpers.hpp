#pragma once

#include <cstdint>
#include <iostream>
#include <optional>
#include <string>

#include "src/guard.hpp"
#include "src/tests/check.hpp"

inline constexpr std::uint64_t PAGE_SENDER_START = 1;

inline void compare_command(Command test, Command expected, const std::string& label) {
    if (!check_double_equal(test.x, expected.x, label)) {
        std::cout << "Invalid x value found for Command\n";
    }
    if (!check_double_equal(test.y, expected.y, label)) {
        std::cout << "Invalid y value found for Command\n";
    }
    CHECK_EQ_L(test.press_id, expected.press_id, label);
    CHECK_EQ_L(test.is_stop, expected.is_stop, label);
}

inline void compare_tick_output(TickOutput test, TickOutput expected, const std::string& label) {
    compare_command(test.command, expected.command, label);
    CHECK_EQ_L(static_cast<int>(test.kind), static_cast<int>(expected.kind), label);
}

// Monotonic sender counter shared across factory helpers.
inline std::uint64_t get_sender_counter() {
    static std::uint64_t counter = 0;
    return ++counter;
}

// Drive command: is_stop false, fresh sender_counter.
inline Command drive(const std::string& id, double x, double y) {
    return {
        .x = x,
        .y = y,
        .press_id = id,
        .is_stop = false,
        .sender_start = PAGE_SENDER_START,
        .sender_counter = get_sender_counter()
    };
}

// Explicit stop command: zero sticks, is_stop true, fresh sender_counter.
inline Command stop(const std::optional<std::string>& id = std::nullopt) {
    return {
        .x = 0.0,
        .y = 0.0,
        .press_id = id,
        .is_stop = true,
        .sender_start = PAGE_SENDER_START,
        .sender_counter = get_sender_counter()
    };
}

// Echo cases (regular_command, repeat_command) where output matches the command sent.
inline TickOutput expect(TickOutputType kind, const Command& command) {
    return {
        .command = command,
        .kind = kind
    };
}

// Ended cases (stop_command, lapse, latched_stop, latched_burst): zero sticks, is_stop true.
inline TickOutput ended(TickOutputType kind, const std::optional<std::string>& id = std::nullopt) {
    return expect(
        kind,
        {
            .x = 0.0,
            .y = 0.0,
            .press_id = id,
            .is_stop = true,
            .sender_start = PAGE_SENDER_START,
            .sender_counter = 0
        }
    );
}
