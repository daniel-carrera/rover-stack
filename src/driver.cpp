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

std::optional<BoardFeedback> Driver::tick(Time now){
    // is the feedback stale?
    if (last_good_feedback_ && now - *last_good_feedback_ >= feedback_lease) {
        fault(FaultReason::feedback_silent);
    }

    // what arrived on the port?
    std::optional<std::string> port_str = port_.read();
    if (!port_str){
        fault(FaultReason::port_error);
        return std::nullopt;
    }

    // Is there a good line and/or unfinished bytes?
    std::optional<BoardFeedback> latest_line;
    std::optional<BoardFeedback> parsed_line;
    bool seen = false;
    while (!port_str->empty()){
        const auto pos = port_str->find('\n');
        if (pos == std::string_view::npos){
            // last piece without a new line
            if (!seen){
                unfinished_line_ += *port_str;
            } else {
                unfinished_line_ = *port_str;
            }
            break;
        } else {
            std::string candidate = port_str->substr(0, pos);
            if (!seen){
                parsed_line = parse_feedback(unfinished_line_ + candidate);
                unfinished_line_ = "";
                seen = true;
            } else {
                parsed_line = parse_feedback(candidate);
            }
            if (parsed_line){
                latest_line = parsed_line;
            }
            port_str->erase(0, pos + 1);
        }
    }

    // update last good feedback to now
    if (latest_line){
        rearm_count_++;
        last_good_feedback_ = now;
    }

    // return valid line or nothing
    if (latest_line){
        return latest_line;
    } else {
        return std::nullopt;
    }
}

std::optional<FaultReason> Driver::reason() const {
    return reason_;
}

bool Driver::rearm(){
    if (rearm_count_ >= rearm_count_threshold){
        reason_ = std::nullopt;
        return true;
    }
    return false;
}