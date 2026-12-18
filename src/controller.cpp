#include <cmath>
#include <stdexcept>

#include "src/clock.hpp"
#include "src/guard.hpp"
#include "src/driver.hpp"
#include "src/controller.hpp"

// Reference driver.hpp for max and min wheel speeds
Controller::Controller(Guard& guard, Driver& driver, MixCaps caps)
: guard_(guard), driver_(driver), caps_(caps) {
    if (
        !std::isfinite(caps.max_speed)   ||
        !std::isfinite(caps.max_turn)    ||
        !std::isfinite(caps.max_wheel)   ||
        !std::isfinite(caps.track)       
    ) throw std::invalid_argument("MixCaps: values must be finite");
    
    if (caps.max_wheel <= 0 || caps.max_wheel >= Driver::max_wheel_speed) throw std::invalid_argument("MixCaps: max_wheel must be greater than zero and less than the Driver's max_wheel_speed");
    if (caps.max_wheel < caps.max_speed) throw std::invalid_argument("MixCaps: max_wheel must be at least max_speed");
    if (caps.track <= 0) throw std::invalid_argument("MixCaps: track must be greater than zero");
    if (caps.max_speed < 0 || caps.max_turn  < 0) throw std::invalid_argument("MixCaps: max_speed and max_turn must be non-negative");
}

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

    if (fault_reason) guard_.fault(); // check for fault
    if (rearm_requested){ // try to rearm 
        rearmed = driver_.rearm();
        fault_reason = driver_.reason();
    }
    
    // process requested command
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

