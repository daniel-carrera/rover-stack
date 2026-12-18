#pragma once

#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "src/driver.hpp"
#include "src/tests/check.hpp"
#include "src/wire.hpp"

inline const std::string stop_frame = "{\"T\": 1, \"L\": 0.00, \"R\": 0.00}\n";
inline constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
inline constexpr double kInf = std::numeric_limits<double>::infinity();

// Builds a drive frame from wheel speeds given in hundredths of a m/s: drive_frame(-20, 80) is L -0.20, R 0.80.
inline std::string drive_frame(int left_hundredths, int right_hundredths) {
    auto field = [](int hundredths) {
        char buf[16];
        std::snprintf(buf, sizeof buf, "%s%d.%02d", hundredths < 0 ? "-" : "", std::abs(hundredths) / 100, std::abs(hundredths) % 100);
        return std::string(buf);
    };
    return "{\"T\": 1, \"L\": " + field(left_hundredths) + ", \"R\": " + field(right_hundredths) + "}\n";
}

inline void compare_fault_reason(
    std::optional<FaultReason> test_fault,
    std::optional<FaultReason> expected_fault,
    const std::string& label
) {
    if (!expected_fault.has_value()) {
        CHECK_EQ_L(test_fault.has_value(), false, label);
        return;
    }
    CHECK_EQ_L(test_fault.has_value(), true, label);
    if (test_fault) {
        CHECK_EQ_E(*test_fault, *expected_fault, label);
    }
}

inline void compare_drive_status(
    std::optional<DriveStatus> test_status,
    std::optional<DriveStatus> expected_status,
    const std::string& label
) {
    if (!expected_status.has_value()) {
        CHECK_EQ_L(test_status.has_value(), false, label);
        return;
    }
    CHECK_EQ_L(test_status.has_value(), true, label);
    if (test_status) {
        CHECK_EQ_E(*test_status, *expected_status, label);
    }
}

inline void compare_wheel_speeds(
    const std::optional<WheelSpeeds>& test_wheels,
    const std::optional<WheelSpeeds>& expected_wheels,
    const std::string& label
) {
    if (!expected_wheels.has_value()) {
        CHECK_EQ_L(test_wheels.has_value(), false, label);
        return;
    }
    CHECK_EQ_L(test_wheels.has_value(), true, label);
    if (test_wheels) {
        check_double_equal(test_wheels->left, expected_wheels->left, label);
        check_double_equal(test_wheels->right, expected_wheels->right, label);
    }
}

inline void compare_write_bytes_attempted(
    const std::vector<std::string>& test_bytes_attempted,
    const std::string& expected_frame,
    std::size_t expected_count,
    const std::string& label
) {
    CHECK_EQ_L(test_bytes_attempted.size(), expected_count, label);
    if (test_bytes_attempted.size() == expected_count && expected_count > 0 && !expected_frame.empty()) {
        CHECK_EQ_L(test_bytes_attempted[expected_count - 1], expected_frame, label);
    }
}

inline void compare_board_feedback(
    const std::optional<BoardFeedback>& test_feedback,
    const std::optional<BoardFeedback>& expected_feedback,
    const std::string& label
) {
    if (!expected_feedback.has_value()) {
        CHECK_EQ_L(test_feedback.has_value(), false, label);
        return;
    }
    CHECK_EQ_L(test_feedback.has_value(), true, label);
    if (test_feedback) {
        check_double_equal(test_feedback->L, expected_feedback->L, label);
        check_double_equal(test_feedback->R, expected_feedback->R, label);
    }
}

inline void compare_drive_frame(
    const std::optional<DriveCommand>& test_frame,
    const std::optional<DriveCommand>& expected_frame,
    const std::string& label
) {
    if (!expected_frame.has_value()) {
        CHECK_EQ_L(test_frame.has_value(), false, label);
        return;
    }
    CHECK_EQ_L(test_frame.has_value(), true, label);
    if (test_frame) {
        CHECK_EQ_L(test_frame->T, expected_frame->T, label);
        check_double_equal(test_frame->L, expected_frame->L, label);
        check_double_equal(test_frame->R, expected_frame->R, label);
    }
}
