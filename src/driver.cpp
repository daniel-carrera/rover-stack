#include "src/driver.hpp"


void Driver::fault(FaultReason fault_reason) {
    rearm_count_ = 0;
    if (!reason_.has_value() || reason_ == FaultReason::not_armed_yet){
        reason_ = fault_reason;
    }
}

DriveStatus Driver::drive(WheelSpeeds wheel_speeds){
    std::optional<FaultReason> fault_reason = reason();
    if (
        !std::isfinite(wheel_speeds.left)    || 
        !std::isfinite(wheel_speeds.right)   ||
        wheel_speeds.left >= max_wheel_speed  || 
        wheel_speeds.left <= min_wheel_speed  ||
        wheel_speeds.right >= max_wheel_speed ||
        wheel_speeds.right <= min_wheel_speed
    ) {
        fault(FaultReason::bad_speed);
        return DriveStatus::refused;
    }

    if (fault_reason.has_value()){
        return DriveStatus::refused;
    }
    // placeholder 
    return DriveStatus::refused;
}

DriveStatus Driver::stop() {
    // build the zero frame
    std::string zero_frame = "{\"T\": 1, \"L\": 0, \"R\": 0}\n";
    PortStatus port_status = port_.write(zero_frame);

    // The reason kept is the first one. A fault raised while the driver is already faulted does not replace it
    // The one exception is not armed yet: any other reason replaces it
    if (port_status == PortStatus::timed_out) {
        fault(FaultReason::write_timed_out);
        return DriveStatus::write_timed_out;
    } else if (port_status == PortStatus::error){
        fault(FaultReason::port_error);
        return DriveStatus::write_error;
    } else {
        return DriveStatus::frame_written;
    }
}


// std::optional<BoardFeedback> tick(Time now){
//     return std::nullopt;
// }



std::optional<FaultReason> Driver::reason() const {
    return reason_;
}

