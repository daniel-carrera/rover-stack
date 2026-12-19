#include <cmath>
#include <stdexcept>
#include <limits>

#include "src/tests/check.hpp"
#include "src/tests/driver_helpers.hpp"
#include "src/tests/fake_port.hpp"
#include "src/tests/guard_helpers.hpp"

#include "src/clock.hpp"
#include "src/guard.hpp"
#include "src/driver.hpp"
#include "src/controller.hpp"

inline const std::string stop_feedback = "{\"L\":0,\"R\":0}\n";
const Duration guard_lease = std::chrono::milliseconds{300};
const Duration feedback_lease = std::chrono::milliseconds{165};
const MixCaps mix_caps = {.max_speed = 1.5, .max_turn = 1.0, .max_wheel = 1.8, .track = 2.0};

void compare_step_result(StepResult test, StepResult expected, const std::string& label, Time current, Time start){
    compare_tick_output(test.guard_output, expected.guard_output, at_ms(current, start, label));
    compare_board_feedback(test.feedback, expected.feedback, at_ms(current, start, label));
    compare_fault_reason(test.driver_fault, expected.driver_fault, at_ms(current, start, label));
    compare_wheel_speeds(test.commanded_wheels, expected.commanded_wheels, at_ms(current, start, label));
    compare_drive_status(test.last_write_status, expected.last_write_status, at_ms(current, start, label));
    CHECK_EQ_L(test.writes_attempted, expected.writes_attempted, at_ms(current, start, label));
    CHECK_EQ_L(test.rearmed, expected.rearmed, at_ms(current, start, label));
}

void check_new_writes(
    const FakePort& port,
    std::size_t before_count,
    const std::vector<std::string>& expected_new_frames,
    const std::string& label
) {
    const std::size_t got_new = port.bytes_attempted.size() - before_count;
    CHECK_EQ_L(got_new, expected_new_frames.size(), label + " (write count)");
    if (got_new == expected_new_frames.size()) {
        for (std::size_t i = 0; i < expected_new_frames.size(); ++i) {
            CHECK_EQ_L(port.bytes_attempted[before_count + i], expected_new_frames[i], label + " (frame " + std::to_string(i) + ")");
        }
    }
}

StepResult run_step(
    FakePort& port,
    Controller& controller,
    std::optional<std::string> rx_line,
    std::optional<Command> cmd,
    bool rearm_requested,
    Time now,
    Time start,
    const StepResult& expected,
    const std::vector<std::string>& expected_writes,
    const std::string& label
) {
    port.next_read_string = std::move(rx_line);
    const auto before = port.bytes_attempted.size();
    StepResult got = controller.step(cmd, rearm_requested, now);
    compare_step_result(got, expected, label, now, start);
    check_new_writes(port, before, expected_writes, at_ms(now, start, label));
    return got;
}

Time arm_controller(FakePort& port, Controller& controller, Time now, Time start, const std::string& label, FaultReason fault_reason = FaultReason::not_armed_yet){
    Time new_time = now;
    TickOutputType tick_type;
    int writes_attempted;
    std::vector<std::string> expected_writes;

    for (int i = 1; i <= 19; i++){
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(new_time - now).count();
        if (elapsed == 0 || (elapsed % 300) == 0){
            tick_type = TickOutputType::latched_burst;
            expected_writes = {stop_frame, stop_frame, stop_frame};
            writes_attempted = 3;
        } else {
            tick_type = TickOutputType::latched_stop;
            expected_writes = {stop_frame};
            writes_attempted = 1;
        }
        run_step(
            port, controller, stop_feedback, std::nullopt, false,
            new_time, start,
            {
                .guard_output = ended(tick_type),
                .feedback = BoardFeedback{0, 0},
                .driver_fault = fault_reason,
                .last_write_status = DriveStatus::frame_written,
                .writes_attempted = writes_attempted
            },
            expected_writes,
            label
        );
        new_time += std::chrono::milliseconds{50};
    }

    run_step(
        port, controller, stop_feedback, std::nullopt, true,
        new_time, start,
        {
            .guard_output = ended(TickOutputType::latched_stop),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1,
            .rearmed = true
        },
        {stop_frame},
        label
    );

    return new_time;
}

bool construction_throws(MixCaps caps){
    FakePort fake_port;
    Guard guard(guard_lease);
    Driver driver(fake_port);
    try {
        Controller controller(guard, driver, caps);
    } catch (const std::invalid_argument&){
        return true;
    }
    return false;
}

// Returns the error message, or an empty string when construction succeeds.
std::string construction_error(MixCaps caps){
    FakePort fake_port;
    Guard guard(guard_lease);
    Driver driver(fake_port);
    try {
        Controller controller(guard, driver, caps);
    } catch (const std::invalid_argument& error){
        return error.what();
    }
    return "";
}

void test_startup_latched_unarmed(){
    kit::current_test = __func__;

    FakePort fake_port;
    Guard guard(guard_lease);
    Driver driver(fake_port);

    Controller controller(guard, driver, mix_caps);
    Time current_time {};
    Time start_time {};

    run_step(
        fake_port, controller, stop_feedback, std::nullopt, false,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_burst),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = FaultReason::not_armed_yet,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 3
        },
        {stop_frame, stop_frame, stop_frame},
        "First Tick On Startup"
    );
    current_time += std::chrono::milliseconds{15};

    run_step(
        fake_port, controller, stop_feedback, drive("p0", 0, 0), false,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_stop),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = FaultReason::not_armed_yet,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Drive Command Witheld While Unarmed"
    );


    return;
}

void test_arming_and_recovery(){
    kit::current_test = __func__;

    FakePort fake_port;
    Guard guard(guard_lease);
    Driver driver(fake_port);

    Controller controller(guard, driver, mix_caps);
    Time current_time {};
    Time start_time {};

    // arming on startup
    current_time = arm_controller(fake_port, controller, current_time, start_time, "Rearming Procedure on Startup");
    current_time += std::chrono::milliseconds{25};

    // armed. deflected command is rejected 
    run_step(
        fake_port, controller, stop_feedback, drive("p0", 0.5, 0.5), false,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_stop),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .last_write_status = DriveStatus::frame_written, // command is skipped, stop frame written instead
            .writes_attempted = 1
        },
        {stop_frame},
        "Guard is still latched, deflected command is rejected"
    );
    current_time += std::chrono::milliseconds{25};

    // centered command is accepted 
    Command p1_command = drive("p1", 0, 0);
    run_step(
        fake_port, controller, stop_feedback, p1_command, false,
        current_time, start_time,
        {
            .guard_output = expect(TickOutputType::regular_command, p1_command),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .commanded_wheels = WheelSpeeds{0, 0},
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Reset Sticks Command Accepted and Drives"
    );
    current_time += std::chrono::milliseconds{25};

    // deflected command is accepted 
    p1_command = drive("p1", 0.5, 0.2);
    WheelSpeeds wheel_speeds{-0.2, 0.8};
    run_step(
        fake_port, controller, stop_feedback, p1_command, false,
        current_time, start_time,
        {
            .guard_output = expect(TickOutputType::regular_command, p1_command),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .commanded_wheels = wheel_speeds,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {drive_frame(-20, 80)},
        "Deflected Command Accepted and Drives"
    );
    current_time += std::chrono::milliseconds{25};

    // after a fault it stays stopped until you deliberately re-arm

    // port error, driver faults
    p1_command = drive("p1", 0.5, 0.2);
    fake_port.next_write_status = PortStatus::error;
    run_step(
        fake_port, controller, stop_feedback, p1_command, false,
        current_time, start_time,
        {
            .guard_output = expect(TickOutputType::regular_command, p1_command),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = FaultReason::port_error,
            .commanded_wheels = wheel_speeds,
            .last_write_status = DriveStatus::write_error,
            .writes_attempted = 1
        },
        {drive_frame(-20, 80)},
        "Write Port Error"
    );
    current_time += std::chrono::milliseconds{25};

    // Port opens, drive command is refused
    p1_command = drive("p1", 0.5, 0.2);
    fake_port.next_write_status = PortStatus::written;
    const Time burst_time = current_time;
    run_step(
        fake_port, controller, stop_feedback, p1_command, false,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_burst),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = FaultReason::port_error,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 3
        },
        {stop_frame, stop_frame, stop_frame},
        "After Port Error: Driver faulted, guard latched"
    );
    current_time += std::chrono::milliseconds{25};

    p1_command = drive("p1", 0.5, 0.2);
    fake_port.next_write_status = PortStatus::written;
    run_step(
        fake_port, controller, stop_feedback, p1_command, false,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_stop),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = FaultReason::port_error,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Latched Stop Tick After Latched Burst"
    );
    current_time += std::chrono::milliseconds{25};

    // Wait out the 300 ms until the guard's next burst, one latched stop per tick
    while (current_time < burst_time + guard_lease){
        run_step(
            fake_port, controller, stop_feedback, std::nullopt, false,
            current_time, start_time,
            {
                .guard_output = ended(TickOutputType::latched_stop),
                .feedback = BoardFeedback{0, 0},
                .driver_fault = FaultReason::port_error,
                .last_write_status = DriveStatus::frame_written,
                .writes_attempted = 1
            },
            {stop_frame},
            "Latched Stop While Waiting For Next Burst"
        );
        current_time += std::chrono::milliseconds{25};
    }

    // Rearm
    current_time = arm_controller(fake_port, controller, current_time, start_time, "Rearming After Port Error", FaultReason::port_error);
    current_time += std::chrono::milliseconds{25};

    // Spent Press ID is ignored
    p1_command = drive("p1", 0, 0);
    run_step(
        fake_port, controller, stop_feedback, p1_command, false,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_stop),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Spent Press is ignored, stop command repeated"
    );
    current_time += std::chrono::milliseconds{25};

    // New Press ID Centered
    Command p2_command = drive("p2", 0, 0);
    run_step(
        fake_port, controller, stop_feedback, p2_command, false,
        current_time, start_time,
        {
            .guard_output = expect(TickOutputType::regular_command, p2_command),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .commanded_wheels = WheelSpeeds{0, 0},
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Centered Command is Accepted"
    );
    current_time += std::chrono::milliseconds{25};

    // Deflected Drive Command Passes
    p2_command = drive("p2", 0.5, 0.2);
    run_step(
        fake_port, controller, stop_feedback, p2_command, false,
        current_time, start_time,
        {
            .guard_output = expect(TickOutputType::regular_command, p2_command),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .commanded_wheels = wheel_speeds,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {drive_frame(-20, 80)},
        "Deflected Command is Accepted"
    );

}

void test_repeat_and_lapse(){
    kit::current_test = __func__;

    FakePort fake_port;
    Guard guard(guard_lease);
    Driver driver(fake_port);

    Controller controller(guard, driver, mix_caps);
    Time current_time {};
    Time start_time {};

    // arming on startup
    current_time = arm_controller(fake_port, controller, current_time, start_time, "Rearming Procedure on Startup");
    current_time += std::chrono::milliseconds{25};

    Command p0_drive = drive("p0", 0, 0);
    run_step(
        fake_port, controller, stop_feedback, p0_drive, false,
        current_time, start_time,
        {
            .guard_output = expect(TickOutputType::regular_command, p0_drive),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .commanded_wheels = WheelSpeeds{0, 0},
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Sticks centered drive"
    );
    current_time += std::chrono::milliseconds{25};
    
    Time last_command_time = current_time;
    p0_drive = drive("p0", 0.5, 0.2);
    run_step(
        fake_port, controller, stop_feedback, p0_drive, false,
        current_time, start_time,
        {
            .guard_output = expect(TickOutputType::regular_command, p0_drive),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .commanded_wheels = WheelSpeeds{-0.2, 0.8},
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {drive_frame(-20, 80)},
        "Sticks deflected drive"
    );
    current_time += std::chrono::milliseconds{25};

    while (current_time - last_command_time < guard_lease){
        run_step(
            fake_port, controller, stop_feedback, std::nullopt, false,
            current_time, start_time,
            {
                .guard_output = expect(TickOutputType::repeat_command, p0_drive),
                .feedback = BoardFeedback{0, 0},
                .driver_fault = std::nullopt,
                .commanded_wheels = WheelSpeeds{-0.2, 0.8},
                .last_write_status = DriveStatus::frame_written,
                .writes_attempted = 1
            },
            {drive_frame(-20, 80)},
            "Repeat Drive Command"
        );
        current_time += std::chrono::milliseconds{25};
    }

    // Lease lapses here
    run_step(
        fake_port, controller, stop_feedback, std::nullopt, false,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::lapse),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 3
        },
        {stop_frame, stop_frame, stop_frame},
        "Lease lapsed"
    );
    current_time += std::chrono::milliseconds{25};

    // Latched stop after lapse
    p0_drive = drive("p0", 0, 0);
    run_step(
        fake_port, controller, stop_feedback, p0_drive, false,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_stop),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Spent press is rejected, latched stop repeats"
    );
    current_time += std::chrono::milliseconds{25};
}

void test_explicit_stop(){
    kit::current_test = __func__;

    FakePort fake_port;
    Guard guard(guard_lease);
    Driver driver(fake_port);

    Controller controller(guard, driver, mix_caps);
    Time current_time {};
    Time start_time {};

    // arming on startup
    current_time = arm_controller(fake_port, controller, current_time, start_time, "Rearming Procedure on Startup");
    current_time += std::chrono::milliseconds{25};

    Command p0_drive = drive("p0", 0, 0);
    run_step(
        fake_port, controller, stop_feedback, p0_drive, false,
        current_time, start_time,
        {
            .guard_output = expect(TickOutputType::regular_command, p0_drive),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .commanded_wheels = WheelSpeeds{0, 0},
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Sticks centered drive"
    );
    current_time += std::chrono::milliseconds{25};
    
    p0_drive = drive("p0", 0.5, 0.2);
    run_step(
        fake_port, controller, stop_feedback, p0_drive, false,
        current_time, start_time,
        {
            .guard_output = expect(TickOutputType::regular_command, p0_drive),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .commanded_wheels = WheelSpeeds{-0.2, 0.8},
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {drive_frame(-20, 80)},
        "Sticks deflected drive"
    );
    current_time += std::chrono::milliseconds{25};

    p0_drive = stop(std::nullopt);
    run_step(
        fake_port, controller, stop_feedback, p0_drive, false,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::stop_command),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 3
        },
        {stop_frame, stop_frame, stop_frame},
        "Stop command while live"
    );
    current_time += std::chrono::milliseconds{25};

    run_step(
        fake_port, controller, stop_feedback, std::nullopt, false,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_stop),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Latched stop after stop command"
    );
    current_time += std::chrono::milliseconds{25};

    p0_drive = stop(std::nullopt);
    run_step(
        fake_port, controller, stop_feedback, p0_drive, false,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::stop_command),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 3
        },
        {stop_frame, stop_frame, stop_frame},
        "Stop command while latched"
    );
    current_time += std::chrono::milliseconds{25};

    p0_drive = drive("p0", 0, 0);
    run_step(
        fake_port, controller, stop_feedback, p0_drive, false,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_stop),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Drive rejected for spent press, latched stop remains"
    );
    current_time += std::chrono::milliseconds{25};
    
    Command p1_drive = drive("p1", 0, 0);
    run_step(
        fake_port, controller, stop_feedback, p1_drive, false,
        current_time, start_time,
        {
            .guard_output = expect(TickOutputType::regular_command, p1_drive),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .commanded_wheels = WheelSpeeds{0, 0},
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Sticks centered drive"
    );
    current_time += std::chrono::milliseconds{25};

    // Part 2
    Guard second_guard(guard_lease);
    Driver second_driver(fake_port);
    Controller second_controller(second_guard, second_driver, mix_caps);
    Time second_current_time {};

    Command p2_drive = stop(std::nullopt);
    run_step(
        fake_port, second_controller, stop_feedback, p2_drive, false,
        second_current_time, start_time,
        {
            .guard_output = ended(TickOutputType::stop_command),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = FaultReason::not_armed_yet,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 3
        },
        {stop_frame, stop_frame, stop_frame},
        "Stop command while unarmed succeeds"
    );
    second_current_time += std::chrono::milliseconds{25};

    p2_drive = drive("p2", 0, 0);
    run_step(
        fake_port, second_controller, stop_feedback, p2_drive, false,
        second_current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_stop),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = FaultReason::not_armed_yet,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Latched stop while unarmed"
    );
    second_current_time += std::chrono::milliseconds{25};
}

void test_burst_stops_early_on_failed_write(){
    kit::current_test = __func__;

    FakePort fake_port;
    Guard guard(guard_lease);
    Driver driver(fake_port);

    Controller controller(guard, driver, mix_caps);
    Time current_time {};
    Time start_time {};

    // arming on startup
    current_time = arm_controller(fake_port, controller, current_time, start_time, "Rearming Procedure on Startup");
    current_time += std::chrono::milliseconds{25};

    Command p0_drive = drive("p0", 0, 0);
    run_step(
        fake_port, controller, stop_feedback, p0_drive, false,
        current_time, start_time,
        {
            .guard_output = expect(TickOutputType::regular_command, p0_drive),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .commanded_wheels = WheelSpeeds{0, 0},
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Sticks centered drive"
    );
    current_time += std::chrono::milliseconds{25};
    
    p0_drive = drive("p0", 0.5, 0.2);
    run_step(
        fake_port, controller, stop_feedback, p0_drive, false,
        current_time, start_time,
        {
            .guard_output = expect(TickOutputType::regular_command, p0_drive),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .commanded_wheels = WheelSpeeds{-0.2, 0.8},
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {drive_frame(-20, 80)},
        "Sticks deflected drive"
    );
    current_time += std::chrono::milliseconds{25};

    Time last_command_time = current_time;
    fake_port.next_write_status = PortStatus::timed_out;
    p0_drive = stop(std::nullopt);
    run_step(
        fake_port, controller, stop_feedback, p0_drive, false,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::stop_command),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = FaultReason::write_timed_out,
            .last_write_status = DriveStatus::write_timed_out,
            .writes_attempted = 1
        },
        {stop_frame},
        "Port timed out during stop command"
    );
    current_time += std::chrono::milliseconds{25};

    fake_port.next_write_status = PortStatus::written;
    run_step(
        fake_port, controller, stop_feedback, std::nullopt, false,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_stop),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = FaultReason::write_timed_out,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Empty tick latched stop after timeout, port is healthy again"
    );
    current_time += std::chrono::milliseconds{25};

    while (current_time - last_command_time < guard_lease){
        run_step(
            fake_port, controller, stop_feedback, std::nullopt, false,
            current_time, start_time,
            {
                .guard_output = ended(TickOutputType::latched_stop),
                .feedback = BoardFeedback{0, 0},
                .driver_fault = FaultReason::write_timed_out,
                .last_write_status = DriveStatus::frame_written,
                .writes_attempted = 1
            },
            {stop_frame},
            "Empty tick latched stop after timeout, port is healthy again"
        );
        current_time += std::chrono::milliseconds{25};
    }

    run_step(
        fake_port, controller, stop_feedback, std::nullopt, false,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_burst),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = FaultReason::write_timed_out,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 3
        },
        {stop_frame, stop_frame, stop_frame},
        "Latched burst, lease expired while driver is faulted"
    );
    current_time += std::chrono::milliseconds{25};

    // Part 2
    Guard second_guard(guard_lease);
    Driver second_driver(fake_port);

    Controller second_controller(second_guard, second_driver, mix_caps);
    Time second_current_time {};
    
    // arming on startup
    second_current_time = arm_controller(fake_port, second_controller, second_current_time, start_time, "Rearming Procedure on Startup");
    second_current_time += std::chrono::milliseconds{25};

    Command p1_drive = drive("p1", 0, 0);
    run_step(
        fake_port, second_controller, stop_feedback, p1_drive, false,
        second_current_time, start_time,
        {
            .guard_output = expect(TickOutputType::regular_command, p1_drive),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .commanded_wheels = WheelSpeeds{0, 0},
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Sticks centered drive"
    );
    second_current_time += std::chrono::milliseconds{25};
    
    fake_port.next_write_status = PortStatus::timed_out;
    p1_drive = drive("p1", 0.5, 0.2);
    run_step(
        fake_port, second_controller, stop_feedback, p1_drive, false,
        second_current_time, start_time,
        {
            .guard_output = expect(TickOutputType::regular_command, p1_drive),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = FaultReason::write_timed_out,
            .commanded_wheels = WheelSpeeds{-0.2, 0.8},
            .last_write_status = DriveStatus::write_timed_out,
            .writes_attempted = 1
        },
        {drive_frame(-20, 80)},
        "Deflected command fails due to port timeout"
    );
    second_current_time += std::chrono::milliseconds{25};
    
    run_step(
        fake_port, second_controller, stop_feedback, std::nullopt, false,
        second_current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_burst),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = FaultReason::write_timed_out,
            .last_write_status = DriveStatus::write_timed_out,
            .writes_attempted = 1
        },
        {stop_frame},
        "Latched burst fails to write due to port timeout"
    );
    second_current_time += std::chrono::milliseconds{25};

    fake_port.next_write_status = PortStatus::written;
    run_step(
        fake_port, second_controller, stop_feedback, std::nullopt, false,
        second_current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_stop),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = FaultReason::write_timed_out,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Latched stop after failed burst, port is healthy"
    );

}

void test_feedback_goes_silent_mid_drive(){
    kit::current_test = __func__;

    FakePort fake_port;
    Guard guard(guard_lease);
    Driver driver(fake_port);

    Controller controller(guard, driver, mix_caps);
    Time current_time {};
    Time start_time {};

    // arming on startup
    current_time = arm_controller(fake_port, controller, current_time, start_time, "Rearming Procedure on Startup");
    current_time += std::chrono::milliseconds{25};

    Time last_feedback_time = current_time;
    Command p0_drive = drive("p0", 0, 0);
    run_step(
        fake_port, controller, stop_feedback, p0_drive, false,
        current_time, start_time,
        {
            .guard_output = expect(TickOutputType::regular_command, p0_drive),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .commanded_wheels = WheelSpeeds{0, 0},
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Sticks centered drive"
    );
    current_time += std::chrono::milliseconds{25};

    Time last_valid_command_time = current_time;
    while (current_time - last_feedback_time < feedback_lease){
        p0_drive = drive("p0", 0.5, 0.2);
        run_step(
            fake_port, controller, "", p0_drive, false,
            current_time, start_time,
            {
                .guard_output = expect(TickOutputType::regular_command, p0_drive),
                .feedback = std::nullopt,
                .driver_fault = std::nullopt,
                .commanded_wheels = WheelSpeeds{-0.2, 0.8},
                .last_write_status = DriveStatus::frame_written,
                .writes_attempted = 1
            },
            {drive_frame(-20, 80)},
            "Deflected Drive"
        );
        current_time += std::chrono::milliseconds{25};
    }

    last_valid_command_time = current_time;
    p0_drive = drive("p0", 0.5, 0.2);
    run_step(
        fake_port, controller, "", p0_drive, false,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_burst),
            .feedback = std::nullopt,
            .driver_fault = FaultReason::feedback_silent,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 3
        },
        {stop_frame, stop_frame, stop_frame},
        "Feedback Silent, latched burst"
    );
    current_time += std::chrono::milliseconds{25};

    run_step(
        fake_port, controller, "", std::nullopt, false,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_stop),
            .feedback = std::nullopt,
            .driver_fault = FaultReason::feedback_silent,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Feedback Silent, latched stop after latched burst"
    );
    current_time += std::chrono::milliseconds{25};

    run_step(
        fake_port, controller, "", std::nullopt, false,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_stop),
            .feedback = std::nullopt,
            .driver_fault = FaultReason::feedback_silent,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Feedback Silent, latched stop after latched burst"
    );
    current_time += std::chrono::milliseconds{25};

    for (int i = 1; i <= 18; i++) {
        if (current_time - last_valid_command_time == guard_lease){
            run_step(
                fake_port, controller, stop_feedback, std::nullopt, false,
                current_time, start_time,
                {
                    .guard_output = ended(TickOutputType::latched_burst),
                    .feedback = BoardFeedback{0, 0},
                    .driver_fault = FaultReason::feedback_silent,
                    .last_write_status = DriveStatus::frame_written,
                    .writes_attempted = 3
                },
                {stop_frame, stop_frame, stop_frame},
                "Latched burst from lease lapse. rearming process 1 -> 18 ticks with healthy feedback: " + std::to_string(i)
            ); 
            current_time += std::chrono::milliseconds{25};
            continue;
        }
        run_step(
            fake_port, controller, stop_feedback, std::nullopt, false,
            current_time, start_time,
            {
                .guard_output = ended(TickOutputType::latched_stop),
                .feedback = BoardFeedback{0, 0},
                .driver_fault = FaultReason::feedback_silent,
                .last_write_status = DriveStatus::frame_written,
                .writes_attempted = 1
            },
            {stop_frame},
            "rearming process 1 -> 18 ticks with healthy feedback: " + std::to_string(i)
        ); 
        current_time += std::chrono::milliseconds{25};
    }

    run_step(
        fake_port, controller, stop_feedback, std::nullopt, true,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_stop),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = FaultReason::feedback_silent,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1
        },
        {stop_frame},
        "Rearm denied"
    ); 
    current_time += std::chrono::milliseconds{25};

    run_step(
        fake_port, controller, stop_feedback, std::nullopt, true,
        current_time, start_time,
        {
            .guard_output = ended(TickOutputType::latched_stop),
            .feedback = BoardFeedback{0, 0},
            .driver_fault = std::nullopt,
            .last_write_status = DriveStatus::frame_written,
            .writes_attempted = 1,
            .rearmed = true
        },
        {stop_frame},
        "Armed, still latched"
    ); 
}

void test_mix_sticks(){
    kit::current_test = __func__;

    compare_wheel_speeds(mix_sticks(0, 0, mix_caps), WheelSpeeds{0, 0}, "centered, no motion");
    compare_wheel_speeds(mix_sticks(0, 1, mix_caps), WheelSpeeds{1.5, 1.5}, "full forward");
    compare_wheel_speeds(mix_sticks(0,-1, mix_caps), WheelSpeeds{-1.5, -1.5}, "full reverse");
    compare_wheel_speeds(mix_sticks(1, 0, mix_caps), WheelSpeeds{-1, 1}, "spin left in place");
    compare_wheel_speeds(mix_sticks(-1, 0, mix_caps), WheelSpeeds{1, -1}, "spin right in place");
    compare_wheel_speeds(mix_sticks(0.5, 0.2, mix_caps), WheelSpeeds{-0.2, 0.8}, "throttle and turn together, under the cap");
    compare_wheel_speeds(mix_sticks(-0.5, 0.2, mix_caps), WheelSpeeds{0.8, -0.2}, "throttle and turn together, under the cap mirrored");
    compare_wheel_speeds(mix_sticks(0.6, 0.8, mix_caps), WheelSpeeds{0.6, 1.8}, "faster wheel lands on the cap");
    compare_wheel_speeds(mix_sticks(1, 1, mix_caps), WheelSpeeds{0.36, 1.8}, "scale-down: would be 2.5 scaled by 0.72");
    compare_wheel_speeds(mix_sticks(-1, -1, mix_caps), WheelSpeeds{-0.36, -1.8}, "reverse scale-down: would be 2.5 scaled by 0.72");
    
    MixCaps zero_max_turn_caps = {1.5, 0, 1.8, 2.0};
    compare_wheel_speeds(mix_sticks(1, 0.5, zero_max_turn_caps), WheelSpeeds{0.75, 0.75}, "zero max_turn: steering does nothing");
    MixCaps narrow_track_caps = {0.3, 1.5, 0.4, 0.2};
    compare_wheel_speeds(mix_sticks(1, 1, narrow_track_caps), WheelSpeeds{0.4/3, 0.4}, "narrow track and scale factor that isn't round");
}

void test_mix_cap(){
    kit::current_test = __func__;

    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();

    MixCaps good = {1.5, 0.5, 1.8, 2};
    CHECK_EQ_L(construction_throws(good), false, "good caps accepted");

    MixCaps bad_max_wheel = {1.5, 0.5, 2, 2};
    CHECK_EQ_L(construction_throws(bad_max_wheel), true, "bad caps, max_wheel over driver's limit, rejected");
    bad_max_wheel.max_wheel = 0;
    CHECK_EQ_L(construction_throws(bad_max_wheel), true, "bad caps, max_wheel zero");
    bad_max_wheel.max_wheel = -2;
    CHECK_EQ_L(construction_throws(bad_max_wheel), true, "bad caps, max_wheel negative");
    CHECK_EQ_L(
        construction_error(bad_max_wheel),
        std::string("MixCaps: max_wheel must be greater than zero and less than the Driver's max_wheel_speed"),
        "bad caps, max_wheel negative"
    );
    bad_max_wheel.max_wheel = inf;
    CHECK_EQ_L(construction_throws(bad_max_wheel), true, "bad caps, max_wheel inf");
    bad_max_wheel.max_wheel = nan;
    CHECK_EQ_L(construction_throws(bad_max_wheel), true, "bad caps, max_wheel nan");

    // The largest double below the driver's limit is still a valid max_wheel.
    MixCaps edge_max_wheel = good;
    edge_max_wheel.max_wheel = std::nextafter(Driver::max_wheel_speed, 0.0);
    CHECK_EQ_L(construction_throws(edge_max_wheel), false, "max_wheel just under driver's limit accepted");

    // max_speed: every case below starts from the good caps and changes max_speed only.
    MixCaps max_speed_caps = good;
    max_speed_caps.max_speed = good.max_wheel;
    CHECK_EQ_L(construction_throws(max_speed_caps), false, "max_speed equal to max_wheel accepted");
    max_speed_caps.max_speed = 0;
    CHECK_EQ_L(construction_throws(max_speed_caps), false, "max_speed zero accepted");
    max_speed_caps.max_speed = 1.9;
    CHECK_EQ_L(construction_throws(max_speed_caps), true, "bad caps, max_speed over max_wheel");
    max_speed_caps.max_speed = -0.1;
    CHECK_EQ_L(construction_throws(max_speed_caps), true, "bad caps, max_speed negative");
    max_speed_caps.max_speed = inf;
    CHECK_EQ_L(construction_throws(max_speed_caps), true, "bad caps, max_speed inf");
    max_speed_caps.max_speed = nan;
    CHECK_EQ_L(construction_throws(max_speed_caps), true, "bad caps, max_speed nan");

    // max_turn: zero means a rover that cannot turn, which is allowed.
    MixCaps max_turn_caps = good;
    max_turn_caps.max_turn = 0;
    CHECK_EQ_L(construction_throws(max_turn_caps), false, "max_turn zero accepted");
    max_turn_caps.max_turn = -0.1;
    CHECK_EQ_L(construction_throws(max_turn_caps), true, "bad caps, max_turn negative");
    max_turn_caps.max_turn = inf;
    CHECK_EQ_L(construction_throws(max_turn_caps), true, "bad caps, max_turn inf");
    max_turn_caps.max_turn = nan;
    CHECK_EQ_L(construction_throws(max_turn_caps), true, "bad caps, max_turn nan");

    // track: must be strictly positive.
    MixCaps track_caps = good;
    track_caps.track = 0.01;
    CHECK_EQ_L(construction_throws(track_caps), false, "small positive track accepted");
    track_caps.track = 0;
    CHECK_EQ_L(construction_throws(track_caps), true, "bad caps, track zero");
    track_caps.track = -0.2;
    CHECK_EQ_L(construction_throws(track_caps), true, "bad caps, track negative");
    track_caps.track = inf;
    CHECK_EQ_L(construction_throws(track_caps), true, "bad caps, track inf");
    track_caps.track = nan;
    CHECK_EQ_L(construction_throws(track_caps), true, "bad caps, track nan");

    // max_speed and max_turn both zero: a rover that never moves, accepted today.
    MixCaps both_zero = good;
    both_zero.max_speed = 0;
    both_zero.max_turn = 0;
    CHECK_EQ_L(construction_throws(both_zero), false, "max_speed and max_turn both zero accepted");
}

int main(){

    test_startup_latched_unarmed(); // 1
    test_arming_and_recovery(); // 2
    test_repeat_and_lapse(); // 3
    test_explicit_stop(); // 4
    test_burst_stops_early_on_failed_write(); // 5
    test_feedback_goes_silent_mid_drive(); // 6

    test_mix_sticks();
    test_mix_cap();

    return kit::finish();
}