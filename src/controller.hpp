#pragma once

#include <optional>
#include "src/clock.hpp"
#include "src/driver.hpp"
#include "src/guard.hpp"

struct MixCaps {
    double max_speed;   // m/s forward cap
    double max_turn;    // rad/s angular cap
    double max_wheel;   // m/s per-wheel cap (strictly < 2.0, Driver's hard limit)
    double track;       // m calibrated effective track width
};

// y = +1 forward, x = +1 turn left (CCW, +angular): L = v - w*track/2, R = v + w*track/2.
WheelSpeeds mix_sticks(double x, double y, const MixCaps& caps);

struct StepResult {
    TickOutput guard_output;                      // what Guard decided this tick
    std::optional<BoardFeedback> feedback;        // board line parsed in Step 1, if any
    std::optional<FaultReason> driver_fault;      // Driver::reason() at end of tick
    std::optional<WheelSpeeds> commanded_wheels;  // set only when drive() was called
    std::optional<DriveStatus> last_write_status; // status of last write attempted
    int writes_attempted = 0;                     // 1 for drive/latched_stop, 1..3 for burst
    bool rearmed = false;                         // true if rearm succeeded this tick
};

class Controller {
public:
    Controller(Guard& guard, Driver& driver, MixCaps caps)
        : guard_(guard), driver_(driver), caps_(caps) {}

    // Executes one deterministic tick in strict 4-step order:
    // 1. Read board via driver_.tick(now); if faulted, latch guard_.fault().
    // 2. If rearm_requested, attempt driver_.rearm() (guard stays latched).
    // 3. Advance guard_.tick(...) — withholding non-stop commands if driver is still faulted.
    // 4. Write to driver_: 1x drive(), 3x stop() burst (abort on write_timed_out/write_error),
    //    or 1x latched_stop. Any non-frame_written drive() immediately calls guard_.fault().
    StepResult step(std::optional<Command> command, bool rearm_requested, Time now);

private:

    void check_drive_status(DriveStatus drive_status);

    Guard& guard_;
    Driver& driver_;
    MixCaps caps_;
};