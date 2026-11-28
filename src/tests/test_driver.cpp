#include <string>
#include <cstddef>

#include "src/tests/check.hpp"
#include "src/tests/fake_port.hpp"
#include "src/driver.hpp"

// Test 11.
void test_stop_while_faulted(){
    kit::current_test = __func__;

    FakePort fake_port;
    Driver driver(fake_port);

    std::optional<FaultReason> fault_reason = driver.reason();
    CHECK_EQ_L(fault_reason.has_value(), true, "Driver Reason has Value");
    if (fault_reason) { CHECK_EQ_L(static_cast<int>(*fault_reason), static_cast<int>(FaultReason::not_armed_yet), "Driver Reason Check before Write"); }
    DriveStatus drive_status = driver.stop();
    CHECK_EQ_L(static_cast<int>(drive_status), static_cast<int>(DriveStatus::frame_written), "Stop Frame Write Attempted");
    CHECK_EQ_L(fake_port.bytes_attempted.size(), std::size_t{1}, "Check Bytes Attempted Size after Write");
    std::string expected_stop_frame = "{\"T\": 1, \"L\": 0, \"R\": 0}\n";
    if (fake_port.bytes_attempted.size() == std::size_t{1}){
        CHECK_EQ_L(fake_port.bytes_attempted[0], expected_stop_frame, "Check Written Stop Frame");
    }
    fault_reason = driver.reason();
    CHECK_EQ_L(fault_reason.has_value(), true, "Driver Reason has Value after Stop Frame");
   if (fault_reason) { CHECK_EQ_L(static_cast<int>(*fault_reason), static_cast<int>(FaultReason::not_armed_yet), "Driver Reason Check after Stop Frame"); }
}

int main(){

    test_stop_while_faulted();

    return kit::finish();
}