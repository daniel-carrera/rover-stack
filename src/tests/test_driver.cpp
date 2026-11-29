#include <string>
#include <cstddef>

#include "src/tests/check.hpp"
#include "src/tests/fake_port.hpp"
#include "src/driver.hpp"

inline const std::string stop_frame = "{\"T\": 1, \"L\": 0, \"R\": 0}\n";

// 
void compare_fault_reason(std::optional<FaultReason> test_fault, std::optional<FaultReason> expected_fault, std::string label){
    if (!expected_fault.has_value()){
        CHECK_EQ_L(test_fault.has_value(), false, label);
        return;
    } else {
        CHECK_EQ_L(test_fault.has_value(), true, label);
        if (test_fault) { 
            CHECK_EQ_L(static_cast<int>(*test_fault), static_cast<int>(*expected_fault), label); 
        }
    }
}

// 
void compare_write_bytes_attempted(const std::vector<std::string>& test_bytes_attempted, std::string expected_frame, std::size_t expected_count, std::string label){
    CHECK_EQ_L(test_bytes_attempted.size(), expected_count, label);
    if (test_bytes_attempted.size() == expected_count && expected_count > 0 && expected_frame != ""){
        CHECK_EQ_L(test_bytes_attempted[expected_count - 1], expected_frame, label);
    }
}

// Test 10.
// before any feedback a drive is refused. Re-arm is refused before 20 on-time messages.
void test_startup(){
    kit::current_test = __func__;
    
    FakePort fake_port;
    Driver driver(fake_port);

    std::optional<FaultReason> fault_reason = driver.reason();
    compare_fault_reason(fault_reason, FaultReason::not_armed_yet, "Fault Reason on Startup Not Armed Yet");

    DriveStatus drive_status = driver.drive({.left = 0.5, .right = 0.5});
    fault_reason = driver.reason();
    CHECK_EQ_L(static_cast<int>(drive_status), static_cast<int>(DriveStatus::refused), "First Drive Command Refused");
    compare_fault_reason(fault_reason, FaultReason::not_armed_yet, "Fault Reason Not Armed Yet");
    compare_write_bytes_attempted(fake_port.bytes_attempted, "", 0, "No Written Frames");
    
}

// Test 11. 
// a stop is written while the driver is faulted.
void test_stop_while_faulted(){
    kit::current_test = __func__;

    FakePort fake_port;
    Driver driver(fake_port);

    std::optional<FaultReason> fault_reason = driver.reason();
    compare_fault_reason(fault_reason, FaultReason::not_armed_yet, "Fault Reason on Startup Not Armed Yet");

    DriveStatus drive_status = driver.stop();
    fault_reason = driver.reason();

    CHECK_EQ_L(static_cast<int>(drive_status), static_cast<int>(DriveStatus::frame_written), "Stop Frame Write Attempted");
    compare_write_bytes_attempted(fake_port.bytes_attempted, stop_frame, 1, "Written Stop Frame");
    compare_fault_reason(fault_reason, FaultReason::not_armed_yet, "Fault Reason Not Armed Yet");
}

// Test 13: 
// the port takes half a frame and answers timed out. 
// The fault is raised with the reason write timed out. 
// The next write is a whole stop frame, not the rest of the old one.
void test_partial_write(){
    kit::current_test = __func__;

    FakePort fake_port;
    Driver driver(fake_port);

    std::optional<FaultReason> fault_reason = driver.reason();
    compare_fault_reason(fault_reason, FaultReason::not_armed_yet, "Fault Reason on Startup Not Armed Yet");

    fake_port.next_write_status = PortStatus::timed_out;
    DriveStatus drive_status = driver.stop();
    fault_reason = driver.reason();

    CHECK_EQ_L(static_cast<int>(drive_status), static_cast<int>(DriveStatus::write_timed_out), "First Stop Frame Write Timed Out");
    compare_write_bytes_attempted(fake_port.bytes_attempted, stop_frame, 1, "First Written Stop Frame Timed Out");
    compare_fault_reason(fault_reason, FaultReason::write_timed_out, "First Fault Reason Write Timed Out");

    fake_port.next_write_status = PortStatus::written;
    drive_status = driver.stop();
    fault_reason = driver.reason();

    CHECK_EQ_L(static_cast<int>(drive_status), static_cast<int>(DriveStatus::frame_written), "Second Stop Frame Write Written");
    compare_write_bytes_attempted(fake_port.bytes_attempted, stop_frame, 2, "Second Written Stop Frame");
    compare_fault_reason(fault_reason, FaultReason::write_timed_out, "Second Fault Reason Write Timed Out");
}

// Test 14: 
// A stop answers with an error, and the reason becomes port error
void test_stop_error(){
    kit::current_test = __func__;

    FakePort fake_port;
    Driver driver(fake_port);

    std::optional<FaultReason> fault_reason = driver.reason();
    compare_fault_reason(fault_reason, FaultReason::not_armed_yet, "Fault Reason on Startup Not Armed Yet");

    fake_port.next_write_status = PortStatus::error;
    DriveStatus drive_status = driver.stop();
    fault_reason = driver.reason();

    CHECK_EQ_L(static_cast<int>(drive_status), static_cast<int>(DriveStatus::write_error), "First Stop Frame Write Error");
    compare_write_bytes_attempted(fake_port.bytes_attempted, stop_frame, 1, "First Written Stop Frame Attempt");
    compare_fault_reason(fault_reason, FaultReason::port_error, "First Fault Reason Write Error");

    fake_port.next_write_status = PortStatus::timed_out;
    drive_status = driver.stop();
    fault_reason = driver.reason();

    CHECK_EQ_L(static_cast<int>(drive_status), static_cast<int>(DriveStatus::write_timed_out), "Second Stop Frame Write Timed Out");
    compare_write_bytes_attempted(fake_port.bytes_attempted, stop_frame, 2, "Second Written Stop Frame Attempt");
    compare_fault_reason(fault_reason, FaultReason::port_error, "Second Fault Reason Write Error");
}

int main(){

    test_stop_while_faulted();
    test_partial_write();
    test_stop_error();
    test_startup();

    return kit::finish();
}