#include <string>
#include <cstddef>

#include "src/tests/check.hpp"
#include "src/tests/fake_port.hpp"
#include "src/driver.hpp"
#include "src/wire.hpp"

inline const std::string stop_frame = "{\"T\": 1, \"L\": 0, \"R\": 0}\n";

// 
void compare_fault_reason(std::optional<FaultReason> test_fault, std::optional<FaultReason> expected_fault, std::string label){
    if (!expected_fault.has_value()){
        CHECK_EQ_L(test_fault.has_value(), false, label);
        return;
    } else {
        CHECK_EQ_L(test_fault.has_value(), true, label);
        if (test_fault) { 
            CHECK_EQ_E(*test_fault, *expected_fault, label); 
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

//
void compare_board_feedback(const std::optional<BoardFeedback>& test_feedback, const std::optional<BoardFeedback>& expected_feedback, std::string label){
    if (!expected_feedback.has_value()){
        CHECK_EQ_L(test_feedback.has_value(), false, label);
        return;
    } else {
        CHECK_EQ_L(test_feedback.has_value(), true, label);
        if (test_feedback){
            check_double_equal(test_feedback->L, expected_feedback->L, label);
            check_double_equal(test_feedback->R, expected_feedback->R, label);
        }
        return;
    }
}

// Test 9.
// a line split across two reads
void test_feedback_pieces(){
    kit::current_test = __func__;

    FakePort fake_port;
    Driver driver(fake_port);

    std::optional<FaultReason> fault_reason = driver.reason();
    compare_fault_reason(fault_reason, FaultReason::not_armed_yet, "Fault Reason on Startup Not Armed Yet");

    // line split across two reads
    std::string first_half = "{\"L\": 0.1";
    std::string second_half = "2, \"R\": 3.5}\n";
    fake_port.next_read_string = first_half;
    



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
    CHECK_EQ_E(drive_status, DriveStatus::refused, "First Drive Command Refused");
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

    CHECK_EQ_E(drive_status, DriveStatus::frame_written, "Stop Frame Write Attempted");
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

    CHECK_EQ_E(drive_status, DriveStatus::write_timed_out, "First Stop Frame Write Timed Out");
    compare_write_bytes_attempted(fake_port.bytes_attempted, stop_frame, 1, "First Written Stop Frame Timed Out");
    compare_fault_reason(fault_reason, FaultReason::write_timed_out, "First Fault Reason Write Timed Out");

    fake_port.next_write_status = PortStatus::written;
    drive_status = driver.stop();
    fault_reason = driver.reason();

    CHECK_EQ_E(drive_status, DriveStatus::frame_written, "Second Stop Frame Write Written");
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

    CHECK_EQ_E(drive_status, DriveStatus::write_error, "First Stop Frame Write Error");
    compare_write_bytes_attempted(fake_port.bytes_attempted, stop_frame, 1, "First Written Stop Frame Attempt");
    compare_fault_reason(fault_reason, FaultReason::port_error, "First Fault Reason Write Error");

    fake_port.next_write_status = PortStatus::timed_out;
    drive_status = driver.stop();
    fault_reason = driver.reason();

    CHECK_EQ_E(drive_status, DriveStatus::write_timed_out, "Second Stop Frame Write Timed Out");
    compare_write_bytes_attempted(fake_port.bytes_attempted, stop_frame, 2, "Second Written Stop Frame Attempt");
    compare_fault_reason(fault_reason, FaultReason::port_error, "Second Fault Reason Write Error");
}

// Wire Parsing Tests
void test_parse_feedback(){
    kit::current_test = __func__;

    // Healthy json line
    compare_board_feedback(
        parse_feedback("{\"L\": 0.12, \"R\": 0.12}"), 
        BoardFeedback{0.12, 0.12}, "Healthy Board Feedback"
    );

    // Healthy json line, different order
    compare_board_feedback(
        parse_feedback("{\"R\": 0.15, \"L\": 0.1}"), 
        BoardFeedback{0.1, 0.15}, "Healthy Board Feedback Different Order"
    );

    // Healthy json line extra keys
    compare_board_feedback(
        parse_feedback("{\"L\": 0.12, \"R\": 0.12, \"X\": 123, \"Y\": \"test\"}"), 
        BoardFeedback{0.12, 0.12}, "Healthy Board Feedback Extra Keys"
    );

    // Healthy 0 values
    compare_board_feedback(
        parse_feedback("{\"L\": 0, \"R\": 0}"), 
        BoardFeedback{0, 0}, "Healthy Board Feedback Zero Values"
    );

    // Missing field
    compare_board_feedback(
        parse_feedback("{\"R\": 0.12}"), 
        std::nullopt, "Missing Field Board Feedback"
    );

    // Invalid number
    compare_board_feedback(
        parse_feedback("{\"L\": \"not a number\", \"R\": 0.12}"), 
        std::nullopt, "Invalid Number Board Feedback"
    );

    // Not JSON
    compare_board_feedback(
        parse_feedback("This is not JSON"), 
        std::nullopt, "Invalid JSON Board Feedback"
    );

}

int main(){

    test_stop_while_faulted();
    test_partial_write();
    test_stop_error();
    test_startup();
    test_parse_feedback();

    return kit::finish();
}