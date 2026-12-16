#include "src/tests/check.hpp"
#include "src/tests/driver_helpers.hpp"
#include "src/tests/fake_port.hpp"
#include "src/tests/guard_helpers.hpp"

#include "src/clock.hpp"
#include "src/guard.hpp"
#include "src/driver.hpp"
#include "src/controller.hpp"

inline const std::string stop_feedback = "{\"L\":0,\"R\":0}\n";
inline const Duration guard_lease = std::chrono::milliseconds{300};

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


void test_startup_latched_unarmed(){
    kit::current_test = __func__;

    FakePort fake_port;
    Guard guard(guard_lease);
    Driver driver(fake_port);

    MixCaps mix_caps = {
        .max_speed = 1.0,
        .max_turn = 1.0,
        .max_wheel = 1.0,
        .track = 1.0
    };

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
}



int main(){

    test_startup_latched_unarmed(); // 1
    test_arming_and_recovery(); // 2


    return kit::finish();
}