#include <cmath>

#include "src/clock.hpp"
#include "src/guard.hpp"
#include "src/driver.hpp"
#include "src/controller.hpp"


WheelSpeeds mix_sticks(double x, double y, const MixCaps& caps){
    double linear = y * caps.max_speed;
    double angular = x * caps.max_turn;
    const double half_track = caps.track / 2.0;
    const double faster = std::abs(linear) + std::abs(angular) * half_track;
    if (faster > 0.0 && faster > caps.max_wheel){
        const double scale = caps.max_wheel / faster;
        linear *= scale;
        angular *= scale;
    }
    const double half_diff = angular * half_track;
    return WheelSpeeds{linear - half_diff, linear + half_diff};
}

void Controller::check_drive_status(DriveStatus drive_status){
    if (drive_status != DriveStatus::frame_written) guard_.fault();
}

StepResult Controller::step(std::optional<Command> command, bool rearm_requested, Time now){
    std::optional<BoardFeedback> feedback = driver_.tick(now);
    std::optional<FaultReason> fault_reason = driver_.reason();
    bool rearmed = false;
    TickOutput guard_output;

    if (fault_reason) guard_.fault();
    if (rearm_requested){
        rearmed = driver_.rearm();
        fault_reason = driver_.reason();
    }
    if ((command.has_value() && command->is_stop) || !fault_reason){
        guard_output = guard_.tick(command, now);
    } else {
        guard_output = guard_.tick(std::nullopt, now);
    }

    DriveStatus drive_status;
    std::optional<WheelSpeeds> commanded_wheels;
    int writes_attempted = 0;
    if (guard_output.kind == TickOutputType::latched_burst || 
        guard_output.kind == TickOutputType::lapse         || 
        guard_output.kind == TickOutputType::stop_command
    ){
        for (size_t i = 0; i < 3; i++){
            drive_status = driver_.stop();
            writes_attempted++;
            check_drive_status(drive_status);
            if (drive_status == DriveStatus::write_timed_out || drive_status == DriveStatus::write_error) break;            
        }
    } else if (guard_output.kind == TickOutputType::latched_stop){
        drive_status = driver_.stop();
        writes_attempted++;
        check_drive_status(drive_status);
    } else {
        commanded_wheels = mix_sticks(guard_output.command.x, guard_output.command.y, caps_);
        drive_status = driver_.drive(*commanded_wheels);
        writes_attempted++;
        check_drive_status(drive_status);
    }

    return {
        guard_output,
        feedback,
        driver_.reason(),
        commanded_wheels,
        drive_status,
        writes_attempted,
        rearmed
    };
}

