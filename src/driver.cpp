#include "src/driver.hpp"


DriveStatus Driver::stop() {
    // build the zero frame
    std::string zero_frame = "{\"T\": 1, \"L\": 0, \"R\": 0}\n";
    PortStatus port_status = port_.write(zero_frame);
    if (port_status == PortStatus::timed_out) {
        rearm_count_ = 0;
        reason_ = FaultReason::write_timed_out;
        return DriveStatus::write_timed_out;
    } else if (port_status == PortStatus::error){
        rearm_count_ = 0;
        reason_ = FaultReason::port_error;
        return DriveStatus::write_error;
    } else {
        return DriveStatus::frame_written;
    }
}



std::optional<FaultReason> Driver::reason() const {
    return reason_;
}


