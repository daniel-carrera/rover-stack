// The only part of the rover-stack that talks with the motor board.
// Takes drive and stop from the core loop, writes one frame per call
// with the port it was given, reads the board's feedback and keeps the fault.
// Knows nothing about the guard.
// The core loop hands it the time, never reads a clock. 
// Design: docs/driver.md

#pragma once

#include <string>
#include <string_view>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <optional>
#include <cmath>
#include <algorithm>

#include "src/port.hpp"
#include "src/clock.hpp"
#include "src/wire.hpp"

// The answer to one write call.
// refused: a driver's answer only while:
//  faulted
//  bad speed
// timed_out and write_error means the core loop skips the rest of the tick's writes.
enum class DriveStatus {
    frame_written,
    write_timed_out,
    write_error,
    refused
};

// Why the driver is latched
enum class FaultReason {
    not_armed_yet,
    feedback_silent,
    bad_speed,
    write_timed_out,
    port_error
};

// What the core loop sends after converting sticks to L R velocities
// Either value at or above max_wheel_speed is a bad speed
struct WheelSpeeds {
    double left;
    double right;
};

class Driver {
public:
    explicit Driver(Port& port) : port_(port) {}
    
    // Writes one frame, or refuses it
    // refused while faulted or for a bad speed, which also raises a fault
    DriveStatus drive(WheelSpeeds wheel_speeds);

    // writes the zero frame. Always attempted, even while faulted or not, re-armed or not.
    DriveStatus stop();

    // the one call that takes time.
    // reads the port, assembles lines, parses, renews the lease, advances the re-arm count,
    // checks the 165ms
    // returns a feedback if a whole line arrived.
    // called first in a guard tick before any write
    std::optional<BoardFeedback> tick(Time now); 

    // nullopt means healthy, faulted is has_value()
    std::optional<FaultReason> reason() const;

    // Accepted only when on-time count has reached the threshold, and clears the fault
    // refused otherwise
    // The only way out of a fault, the first one is the arming step
    bool rearm();


private:

    void fault(FaultReason fault_reason);
    std::string format_hundredths(long h, long min_clamp, long max_clamp);

    Port& port_;
    // bytes of a line whose newline has not arrived
    std::string unfinished_line_;
    // starts as not armed yet
    std::optional<FaultReason> reason_ = FaultReason::not_armed_yet;
    // nullopt until the first good line, so the lease is not checked before any feedback has arrived
    std::optional<Time> last_good_feedback_;
    // consecutive on-time feedback lines. Every late line resets it to 0. Every fault resets it to 0.
    int rearm_count_ = 0;

    static constexpr double max_wheel_speed = 2.0;
    static constexpr double min_wheel_speed = -2.0;
    static constexpr long max_speed_format_clamp = 199L; 
    static constexpr long min_speed_format_clamp = -199L; 
    static constexpr int rearm_count_threshold = 20;
    static constexpr Duration feedback_lease = std::chrono::milliseconds{165};
};