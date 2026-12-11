#include <string>
#include <cstddef>
#include <cstdio>
#include <cmath>
#include <limits>

#include "src/tests/check.hpp"
#include "src/tests/fake_port.hpp"
#include "src/driver.hpp"
#include "src/wire.hpp"
#include "src/serial_port.hpp"
#include "src/tests/pty.cpp"


inline const std::string stop_frame = "{\"T\": 1, \"L\": 0.00, \"R\": 0.00}\n";
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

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

// 
void compare_drive_frame(const std::optional<DriveCommand>& test_frame, const std::optional<DriveCommand>& expected_frame, std::string label){
    if (!expected_frame.has_value()){
        CHECK_EQ_L(test_frame.has_value(), false, label);
        return;
    } else {
        CHECK_EQ_L(test_frame.has_value(), true, label);
        if (test_frame){
            CHECK_EQ_L(test_frame->T, expected_frame->T, label);
            check_double_equal(test_frame->L, expected_frame->L, label);
            check_double_equal(test_frame->R, expected_frame->R, label);
        }
        return;
    }
}

//
void tick_helper(FakePort& fake_port, Driver& driver, std::optional<std::string> read_string, Time current_time, Time start_time, std::optional<FaultReason> expected_fault, std::optional<BoardFeedback> expected_feedback, std::string label){
    fake_port.next_read_string = read_string;
    std::optional<BoardFeedback> board_feedback = driver.tick(current_time);
    compare_fault_reason(driver.reason(), expected_fault, at_ms(current_time, start_time, label));
    compare_board_feedback(board_feedback, expected_feedback, at_ms(current_time, start_time, label));
}

void tick_helper_real_port(PtyPair& pty, Driver& driver, std::string read_string, Time current_time, Time start_time, std::optional<FaultReason> expected_fault, std::optional<BoardFeedback> expected_feedback, std::string label){
    CHECK_EQ_L(pty.board_sends(read_string), true, label);
    std::optional<BoardFeedback> board_feedback = driver.tick(current_time);
    compare_fault_reason(driver.reason(), expected_fault, at_ms(current_time, start_time, label));
    compare_board_feedback(board_feedback, expected_feedback, at_ms(current_time, start_time, label));
}

//
Time rearming_helper(FakePort& fake_port, Driver& driver, std::optional<std::string> read_string, Time current_time, Time start_time, FaultReason fault_reason, BoardFeedback rearm_feedback, std::string label){
    // skip to rearm_count_ = 20
    for (int i = 0; i < 20; i++){
        current_time += std::chrono::milliseconds{50};
        tick_helper(fake_port, driver, read_string, current_time, start_time, fault_reason, rearm_feedback, label + ". Good Line, Not Armed, Valid Feedback");
    }
    CHECK_EQ_L(driver.rearm(), true, at_ms(current_time, start_time, label + ". Re-armed, Count = 20"));
    compare_fault_reason(driver.reason(), std::nullopt, at_ms(current_time, start_time, label + ". Armed after count = 20"));
    return current_time;
}

//
void process_drive_command_helper(FakePort& fake_port, Driver& driver, WheelSpeeds wheel_speeds, Time current_time, Time start_time, DriveStatus drive_status, std::size_t expected_size, DriveCommand expected_drive_command, std::string expected_drive_frame, std::string label){
    CHECK_EQ_E(driver.drive(wheel_speeds), drive_status, at_ms(current_time, start_time, label));
    // check the frame was written 
    CHECK_EQ_L(fake_port.bytes_attempted.size(), expected_size, at_ms(current_time, start_time, label + ". Bytes Attempted Matches."));
    // unexpected fault, skip parsing bytes attempted
    if (fake_port.bytes_attempted.size() != expected_size){
        return;
    }
    compare_drive_frame(parse_drive_frame(fake_port.bytes_attempted[expected_size - 1]), expected_drive_command, label + ". Written Drive Frame Matches Intended Drive Command at Drive Iteration: " + std::to_string(expected_size));
    CHECK_EQ_L(fake_port.bytes_attempted[expected_size - 1], expected_drive_frame, at_ms(current_time, start_time, label + ". Written Frame Matches Byte for Byte"));
}

void process_drive_command_helper_real_port(PtyPair& pty, Driver& driver, WheelSpeeds wheel_speeds, Time current_time, Time start_time, DriveStatus drive_status, std::size_t expected_size, DriveCommand expected_drive_command, std::string expected_drive_frame, std::string label){
    CHECK_EQ_E(driver.drive(wheel_speeds), drive_status, at_ms(current_time, start_time, label));
    // check the frame was written
    std::string recieved_frame = pty.board_receives();
    CHECK_EQ_L(recieved_frame.size(), expected_size, label + ". Recieved Drive Frame Matches Size Expected");
    CHECK_EQ_L(recieved_frame, expected_drive_frame, at_ms(current_time, start_time, label + ". Bytes Recieved on PTY Match."));
    compare_drive_frame(parse_drive_frame(recieved_frame), expected_drive_command, label + ". Written Drive Frame Matches Intended Drive Command");
    CHECK_EQ_L(recieved_frame, expected_drive_frame, at_ms(current_time, start_time, label + ". Written Frame Matches Byte for Byte"));
}

void process_drive_command_failure_helper(FakePort& fake_port, Driver& driver, WheelSpeeds wheel_speeds, Time current_time, Time start_time, PortStatus port_status, DriveStatus drive_status, FaultReason fault_reason, std::size_t expected_size, DriveCommand expected_drive_command, std::string expected_drive_frame, std::string label){
    fake_port.next_write_status = port_status;
    // Stop Frame times out, Timeout Fault raised
    CHECK_EQ_E(driver.drive(wheel_speeds), drive_status, at_ms(current_time, start_time, label + ". Drive Status Failure"));
    compare_fault_reason(driver.reason(), fault_reason, at_ms(current_time, start_time, label + ". Fault Reason"));
    // check the frame was attempted 
    CHECK_EQ_L(fake_port.bytes_attempted.size(), expected_size, at_ms(current_time, start_time, label + ". Bytes Attempted Matches after Drive Failure"));
    // unexpected fault, skip parsing bytes attempted
    if (fake_port.bytes_attempted.size() != expected_size || expected_size == 0){
        return;
    }
    compare_drive_frame(parse_drive_frame(fake_port.bytes_attempted[expected_size - 1]), expected_drive_command, label + ". Previous Drive Frame Matches previous Drive Command.");
    CHECK_EQ_L(fake_port.bytes_attempted[expected_size - 1], expected_drive_frame, at_ms(current_time, start_time, label + ". Previous Drive Frame Matches Byte for Byte"));
}

//
void process_stop_command_helper(FakePort& fake_port, Driver& driver, Time current_time, Time start_time, std::size_t expected_size, std::string label){
    // Stop Frame is Accepted while remaining faulted
    CHECK_EQ_E(driver.stop(), DriveStatus::frame_written, at_ms(current_time, start_time, label + ". Drive Status is Frame Written."));
    // check the frame was written 
    CHECK_EQ_L(fake_port.bytes_attempted.size(), expected_size, at_ms(current_time, start_time, label + ". Bytes Attempted Matches after Stop"));
    // unexpected fault, skip parsing bytes attempted
    if (fake_port.bytes_attempted.size() != expected_size){
        return;
    }
    compare_drive_frame(parse_drive_frame(fake_port.bytes_attempted[expected_size - 1]), DriveCommand{1, 0, 0}, label + ". Written Stop Frame Matches Intended Stop Command.");
    CHECK_EQ_L(fake_port.bytes_attempted[expected_size - 1], stop_frame, at_ms(current_time, start_time, label + ". Written Stop Frame Matches Byte for Byte"));
}

//
void process_stop_command_failure_helper(FakePort& fake_port, Driver& driver, Time current_time, Time start_time, PortStatus port_status, DriveStatus drive_status, FaultReason fault_reason, std::size_t expected_size, std::string label){
    fake_port.next_write_status = port_status;
    // Stop Frame times out, Timeout Fault raised
    CHECK_EQ_E(driver.stop(), drive_status, at_ms(current_time, start_time, label + ". Drive Status is Refused"));
    compare_fault_reason(driver.reason(), fault_reason, at_ms(current_time, start_time, label + ". Fault Reason"));
    // check the frame was attempted 
    CHECK_EQ_L(fake_port.bytes_attempted.size(), expected_size, at_ms(current_time, start_time, label + ". Bytes Attempted Matches after Stop Failure"));
    // unexpected fault, skip parsing bytes attempted
    if (fake_port.bytes_attempted.size() != expected_size){
        return;
    }
    compare_drive_frame(parse_drive_frame(fake_port.bytes_attempted[expected_size - 1]), DriveCommand{1, 0, 0}, label + ". Failed Stop Frame Matches Intended Stop Command.");
    CHECK_EQ_L(fake_port.bytes_attempted[expected_size - 1], stop_frame, at_ms(current_time, start_time, label + ". Failed Stop Frame Matches Byte for Byte"));
}

// Test 1.
// test healthy command
void test_healthy_command(){
    kit::current_test = __func__;

    FakePort fake_port;
    Driver driver(fake_port);
    Time current_time {};
    Time start_time {};

    // At startup, Not armed yet
    compare_fault_reason(driver.reason(), FaultReason::not_armed_yet, at_ms(current_time, start_time, "Fault Reason on Startup Not Armed Yet"));

    // skip to rearm_count_ = 20
    current_time = rearming_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::not_armed_yet, BoardFeedback{0, 0}, "Rearm Procedure at Startup.");

    // valid after arming
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");

    // a drive on every tick for 10s (10s / 0.025s = 400)
    double left_speed = 0;
    double right_speed = 0.01;
    for (size_t i = 0; i < 400; i++){
        char buf[64];
        char buf_drive[64];
        const int n = std::snprintf(buf, sizeof buf, "{\"L\": %.2f, \"R\": %.2f}\n", left_speed, right_speed);
        const int z = std::snprintf(buf_drive, sizeof buf_drive, "{\"T\": 1, \"L\": %.2f, \"R\": %.2f}\n", left_speed, right_speed);
        if (n < 0 || z < 0 || n >= static_cast<int>(sizeof buf) || z >= static_cast<int>(sizeof buf_drive)){
            CHECK_EQ_L(false, true, at_ms(current_time, start_time, "Error Creating Expected Frame String"));
        } else {
            current_time += std::chrono::milliseconds{25};
            std::string drive_frame(buf_drive, static_cast<std::size_t>(z));
            process_drive_command_helper(fake_port, driver, WheelSpeeds{left_speed, right_speed}, current_time, start_time, DriveStatus::frame_written, i + 1, DriveCommand{1, left_speed, right_speed}, drive_frame, "Drive Procedure");
            std::string feedback_frame(buf, static_cast<std::size_t>(n));
            tick_helper(fake_port, driver, feedback_frame, current_time, start_time, std::nullopt, BoardFeedback{left_speed, right_speed}, "Good Line, No Fault, Valid Feedback");
        }
        left_speed += 0.01;
        right_speed += 0.01;
        if (std::abs(left_speed) >= 1.99 || std::abs(right_speed) >= 1.99) {
            left_speed = 0.0;
            right_speed = 0.1;
        }
    }
}

// Test 2.
// drives and stops interleaved on every tick for 10 s. One frame per call and no fault.
void test_healthy_stop_command(){
    kit::current_test = __func__;

    FakePort fake_port;
    Driver driver(fake_port);
    Time start_time {};
    Time current_time {};

    // At startup, Not armed yet
    compare_fault_reason(driver.reason(), FaultReason::not_armed_yet, at_ms(current_time, start_time, "Fault Reason on Startup Not Armed Yet"));

    // skip to rearm_count_ = 20
    current_time = rearming_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::not_armed_yet, BoardFeedback{0, 0}, "Rearm Procedure at Startup.");

    // valid after arming
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");
    
    // Send interleaved drive and stop commands between ticks for 10s, no faults
    std::size_t i = 1;
    while (current_time - start_time < std::chrono::milliseconds{11050}){     
        
        // Drive command
        process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, 0.4}, current_time, start_time, DriveStatus::frame_written, i, DriveCommand{1, 0.5, 0.4}, "{\"T\": 1, \"L\": 0.50, \"R\": 0.40}\n", "Drive Procedure");
        i++; 

        // one tick
        current_time += std::chrono::milliseconds{50};
        tick_helper(fake_port, driver, "{\"L\":0.50,\"R\":0.40}\n", current_time, start_time, std::nullopt, BoardFeedback{0.5, 0.4}, "Good Line, Armed, Valid Feedback");

        // Stop Command
        process_stop_command_helper(fake_port, driver, current_time, start_time, i, "Stop Command Procedure");
        i++;

        // Second tick
        current_time += std::chrono::milliseconds{50};
        tick_helper(fake_port, driver, "{\"L\":0.00,\"R\":0.00}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");
    }

    compare_fault_reason(driver.reason(), std::nullopt, at_ms(current_time, start_time, "Still Armed and no faults after 10s"));
}

// Test 3.
void test_timeout(){
    kit::current_test = __func__;

    FakePort fake_port;
    Driver driver(fake_port);
    Time start_time {};
    Time current_time {};

    // At startup, Not armed yet
    compare_fault_reason(driver.reason(), FaultReason::not_armed_yet, at_ms(current_time, start_time, "Fault Reason on Startup Not Armed Yet"));
    // re-arm
    current_time = rearming_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::not_armed_yet, BoardFeedback{0, 0}, "Arming procedure while fault is Not Armed Yet");
    // valid after arming
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");
    
    // Stop command timeout
    std::size_t i = 1;
    process_stop_command_failure_helper(fake_port, driver, current_time, start_time, PortStatus::timed_out, DriveStatus::write_timed_out, FaultReason::write_timed_out, i, "Stop Command Failure Procedure with Port Timed Out");
    current_time += std::chrono::milliseconds{25};

    // Valid stop commands goes through
    i++;
    fake_port.next_write_status = PortStatus::written;
    process_stop_command_helper(fake_port, driver, current_time, start_time, i, "Stop Command Passes while faulted");    
    compare_fault_reason(driver.reason(), FaultReason::write_timed_out, at_ms(current_time, start_time, "Fault Reason Write Timed Out after Port Fails"));
    current_time += std::chrono::milliseconds{25};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::write_timed_out, BoardFeedback{0, 0}, "Good Line, Faulted on Port Timeout, Valid Feedback");
    i++;
    process_stop_command_helper(fake_port, driver, current_time, start_time, i, "Stop Command Passes while faulted");   
    compare_fault_reason(driver.reason(), FaultReason::write_timed_out, at_ms(current_time, start_time, "Fault Reason Write Timed Out after Port Succeeds"));
    
    // one tick
    current_time += std::chrono::milliseconds{25};
    tick_helper(fake_port, driver, "{\"L\":0.00,\"R\":0.00}\n", current_time, start_time, FaultReason::write_timed_out, BoardFeedback{0.0, 0.0}, "Good Line, Fault Write Timed Out, Valid Feedback");

    // Rearm
    current_time = rearming_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::write_timed_out, BoardFeedback{0, 0}, "Arming procedure while fault is write timed out");
    // valid after arming
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");
    
    // Stop command write failure
    i++;
    process_stop_command_failure_helper(fake_port, driver, current_time, start_time, PortStatus::error, DriveStatus::write_error, FaultReason::port_error, i, "Stop Command Failure Procedure with Port Error");
    current_time += std::chrono::milliseconds{25};
    // Valid stop commands goes through
    i++;
    fake_port.next_write_status = PortStatus::written;
    process_stop_command_helper(fake_port, driver, current_time, start_time, i, "Stop Command Passes while faulted with port error");    
    compare_fault_reason(driver.reason(), FaultReason::port_error, at_ms(current_time, start_time, "Fault Reason Port Error after Port Fails"));
    current_time += std::chrono::milliseconds{25};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::port_error, BoardFeedback{0, 0}, "Good Line, Faulted on Port Error, Valid Feedback");
    i++;
    process_stop_command_helper(fake_port, driver, current_time, start_time, i, "Stop Command Passes while faulted");   
    compare_fault_reason(driver.reason(), FaultReason::port_error, at_ms(current_time, start_time, "Fault Reason Port Error after Port Succeeds"));
    
    // one tick
    current_time += std::chrono::milliseconds{25};
    tick_helper(fake_port, driver, "{\"L\":0.00,\"R\":0.00}\n", current_time, start_time, FaultReason::port_error, BoardFeedback{0.0, 0.0}, "Good Line, Port Error, Valid Feedback");
}

// Test 4.
// with the last message 164 ms old there is no fault. At 165 ms there is, whether or not a line arrives on that tick.
void test_feedback_lease(){
    kit::current_test = __func__;

    FakePort fake_port;
    Driver driver(fake_port);
    Time current_time {};
    Time start_time {};

    // At startup, Not armed yet
    compare_fault_reason(driver.reason(), FaultReason::not_armed_yet, at_ms(current_time, start_time, "Fault Reason on Startup Not Armed Yet"));

    // skip to rearm_count_ = 20
    current_time = rearming_helper(fake_port, driver, "{\"L\":0.10,\"R\":0.10}\n", current_time, start_time, FaultReason::not_armed_yet, BoardFeedback{0.10, 0.10}, "Arming procedure while fault is not armed yet");

    // t = 525, wait right before lease lapses t = 689
    current_time += std::chrono::milliseconds{164};
    tick_helper(fake_port, driver, "", current_time, start_time, std::nullopt, std::nullopt, "Empty Line, Armed, No Feedback, Count = 20");
    
    // t = 690, lapsed
    current_time += std::chrono::milliseconds{1};
    tick_helper(fake_port, driver, "{\"L\":0.13,\"R\":0.13}\n", current_time, start_time, FaultReason::feedback_silent, BoardFeedback{0.13, 0.13}, "Good Line, Lapsed, Valid Feedback, Count = 1");
    CHECK_EQ_L(driver.rearm(), false, at_ms(current_time, start_time, "Not Armed, Count = 1"));
    compare_fault_reason(driver.reason(), FaultReason::feedback_silent, at_ms(current_time, start_time, "Feedback Silent, count = 1"));

    // t = 715, feedback silent fault held, valid feedback arrives, adds to rearm count
    current_time += std::chrono::milliseconds{25};
    tick_helper(fake_port, driver, "{\"L\":0.14,\"R\":0.14}\n", current_time, start_time, FaultReason::feedback_silent, BoardFeedback{0.14, 0.14}, "Good Line, Lapsed, Valid Feedback, Count = 2"); // count = 2

    // skip again to rearm_count_ = 20
    for (int i = 0; i < 18; i++){
        current_time += std::chrono::milliseconds{25};
        CHECK_EQ_L(driver.rearm(), false, at_ms(current_time, start_time, "Not armed yet, Count = " + std::to_string(i)));
        tick_helper(fake_port, driver, "{\"L\":0.10,\"R\":0.10}\n", current_time, start_time, FaultReason::feedback_silent, BoardFeedback{0.10, 0.10}, "Good Line, Lapsed, Valid Feedback");
    }
    CHECK_EQ_L(driver.rearm(), true, at_ms(current_time, start_time, "Re-armed a second time, Count = 20"));
    compare_fault_reason(driver.reason(), std::nullopt, at_ms(current_time, start_time, "Armed again after count = 20"));

    // t = 1140, wait right before lease lapses at t = 1304
    current_time += std::chrono::milliseconds{164};
    tick_helper(fake_port, driver, "", current_time, start_time, std::nullopt, std::nullopt, "Empty Line, Armed, No Feedback, Count = 20");

    // t = 1305, lapsed, nothing in the tick
    current_time += std::chrono::milliseconds{1};
    tick_helper(fake_port, driver, "", current_time, start_time, FaultReason::feedback_silent, std::nullopt, "Empty Line, Lapsed, No Feedback, Count = 0");
    CHECK_EQ_L(driver.rearm(), false, at_ms(current_time, start_time, "Not Armed, Count = 0"));
    compare_fault_reason(driver.reason(), FaultReason::feedback_silent, at_ms(current_time, start_time, "Feedback Silent, count = 0"));

}

// Test 5.
// a fault, then feedback returns on time. The driver stays faulted.
void test_latching(){
    kit::current_test = __func__;

    FakePort fake_port;
    Driver driver(fake_port);
    Time current_time {};
    Time start_time {};

    // At startup, Not armed yet
    compare_fault_reason(driver.reason(), FaultReason::not_armed_yet, at_ms(current_time, start_time, "Fault Reason on Startup Not Armed Yet"));

    // good reads then a failed port read, fault reason updates above not armed yet, then more good reads, fault remains
    // skip to rearm_count_ = 10, t = 250
    for (int i = 0; i < 10; i++){
        current_time += std::chrono::milliseconds{25};
        CHECK_EQ_L(driver.rearm(), false, at_ms(current_time, start_time, "Not armed yet, Count = " + std::to_string(i)));
        tick_helper(fake_port, driver, "{\"L\":0.10,\"R\":0.10}\n", current_time, start_time, FaultReason::not_armed_yet, BoardFeedback{0.10, 0.10}, "Good Line, Not Armed, Valid Feedback");
    }
    // Bad port read at t = 275, fault reason updated, count reset to 0
    current_time += std::chrono::milliseconds{25};
    tick_helper(fake_port, driver, std::nullopt, current_time, start_time, FaultReason::port_error, std::nullopt, "Bad Port, Port Error, No Feedback");
    CHECK_EQ_L(driver.rearm(), false, at_ms(current_time, start_time, "Port Error, Count = 0"));
    compare_fault_reason(driver.reason(), FaultReason::port_error, at_ms(current_time, start_time, "Fault Reason Port Error"));

    // good feedback returns at t = 300, fault remains
    current_time += std::chrono::milliseconds{25};
    tick_helper(fake_port, driver, "{\"L\":0.10,\"R\":0.10}\n", current_time, start_time, FaultReason::port_error, BoardFeedback{0.10, 0.10}, "Good Line, Port Error, Valid Feedback");

    // empty reads and faults again, does not update to feedback silent
    // t = 300 last good read -> 450 + 15 = lapse
    for (int i = 0; i < 6; i++){
        current_time += std::chrono::milliseconds{25};
        CHECK_EQ_L(driver.rearm(), false, at_ms(current_time, start_time, "Port Error, Count = 0"));
        tick_helper(fake_port, driver, "", current_time, start_time, FaultReason::port_error, std::nullopt, "Empty Line, Port Error, No Feedback");
    }
    current_time += std::chrono::milliseconds{25};
    tick_helper(fake_port, driver, "", current_time, start_time, FaultReason::port_error, std::nullopt, "No Line, Port Error Stays, No Feedback");
    CHECK_EQ_L(driver.rearm(), false, at_ms(current_time, start_time, "Port Error, Count = 0"));
    compare_fault_reason(driver.reason(), FaultReason::port_error, at_ms(current_time, start_time, "Fault Reason Port Error"));

    // clean returns for 20, port error before arming, resets to 0
    for (int i = 0; i < 20; i++){
        current_time += std::chrono::milliseconds{25};
        CHECK_EQ_L(driver.rearm(), false, at_ms(current_time, start_time, "Port Error, Count = " + std::to_string(i)));
        tick_helper(fake_port, driver, "{\"L\":0.10,\"R\":0.10}\n", current_time, start_time, FaultReason::port_error, BoardFeedback{0.10, 0.10}, "Good Line, Port Error, Valid Feedback");
    }
    current_time += std::chrono::milliseconds{25};
    tick_helper(fake_port, driver, std::nullopt, current_time, start_time, FaultReason::port_error, std::nullopt, "Bad Port, Port Error at count = 20, No Feedback");
    CHECK_EQ_L(driver.rearm(), false, at_ms(current_time, start_time, "Port Error, Count = 0"));
    compare_fault_reason(driver.reason(), FaultReason::port_error, at_ms(current_time, start_time, "Fault Reason Port Error"));
}

// Test 6.
void test_rearm(){
    kit::current_test = __func__;

    FakePort fake_port;
    Driver driver(fake_port);
    Time start_time {};
    Time current_time {};

    // At startup, Not armed yet
    compare_fault_reason(driver.reason(), FaultReason::not_armed_yet, at_ms(current_time, start_time, "Fault Reason on Startup Not Armed Yet"));
    // re-arm
    current_time = rearming_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::not_armed_yet, BoardFeedback{0, 0}, "Arming procedure while fault is Not Armed Yet");
    // valid after arming
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");

    // Drive Command Success
    std::size_t i = 1;
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, 0.5}, current_time, start_time, DriveStatus::frame_written, i, DriveCommand{1, 0.5, 0.5}, "{\"T\": 1, \"L\": 0.50, \"R\": 0.50}\n", "Process Drive Command Procedure");

    // Stop command timeout, faulted
    i++;
    current_time += std::chrono::milliseconds{25};
    // stop frame written into expected bytes vectors
    process_stop_command_failure_helper(fake_port, driver, current_time, start_time, PortStatus::timed_out, DriveStatus::write_timed_out, FaultReason::write_timed_out, i, "Stop Command Failure Procedure with Port Timed Out");
    compare_fault_reason(driver.reason(), FaultReason::write_timed_out, at_ms(current_time, start_time, "Fault Reason Write Timed Out"));

    // Drive command refused, nothing is written
    current_time += std::chrono::milliseconds{25};
    fake_port.next_write_status = PortStatus::written;
    // expected frame is the stop frame from the failed stop
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.4, 0.4}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.0, 0.0}, "{\"T\": 1, \"L\": 0.00, \"R\": 0.00}\n", "Process Drive Command while Refused on Port Write Timed Out");
    
    // skip to rearm_count_ = 20
    for (int j = 1; j <= 20; j++){
        current_time += std::chrono::milliseconds{50};
        tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::write_timed_out, BoardFeedback{0, 0}, "Good Line, Write Timed Out, Valid Feedback");
        // at rearm_count_ = 19, try to rearm and expect to fail
        if (j == 19) {
            CHECK_EQ_L(driver.rearm(), false, at_ms(current_time, start_time, "Failed to Re-armed, Count = 19"));
            compare_fault_reason(driver.reason(), FaultReason::write_timed_out, at_ms(current_time, start_time, "Fault Reason Write Timed Out"));

        }
    }
    CHECK_EQ_L(driver.rearm(), true, at_ms(current_time, start_time, "Re-armed, Count = 20"));
    compare_fault_reason(driver.reason(), std::nullopt, at_ms(current_time, start_time, "Armed after count = 20"));
        
    // Drive Command Success
    i++;
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.6, 0.6}, current_time, start_time, DriveStatus::frame_written, i, DriveCommand{1, 0.6, 0.6}, "{\"T\": 1, \"L\": 0.60, \"R\": 0.60}\n", "Process Drive Command Procedure");


}

// Test 7.
// a late message during the count starts it again at 1. Re-arm is refused until 19 more have arrived on time.
void test_re_arm_restart(){
    kit::current_test = __func__;

    FakePort fake_port;
    Driver driver(fake_port);
    Time current_time {};
    Time start_time {};

    // Startup and feedback silence past lapse, reason stays not armed
    compare_fault_reason(driver.reason(), FaultReason::not_armed_yet, at_ms(current_time, start_time, "Fault Reason on Startup Not Armed Yet"));
    // t = 164 no feedback yet
    current_time += std::chrono::milliseconds{164};
    tick_helper(fake_port, driver, "", current_time, start_time, FaultReason::not_armed_yet, std::nullopt, "Fault Reason on Startup Not Armed Yet");
    // t = 165 still not armed
    current_time += std::chrono::milliseconds{1};
    tick_helper(fake_port, driver, "", current_time, start_time, FaultReason::not_armed_yet, std::nullopt, "Fault Reason on Startup Not Armed Yet");
    // two lapses in a row, still not armed
    current_time += std::chrono::milliseconds{165};
    tick_helper(fake_port, driver, "", current_time, start_time, FaultReason::not_armed_yet, std::nullopt, "Fault Reason on Startup Not Armed Yet");

    // t = 355, start recieving good messages until count = 19
    for (int i = 0; i < 19; i++){
        current_time += std::chrono::milliseconds{25};
        CHECK_EQ_L(driver.rearm(), false, at_ms(current_time, start_time, "Not armed yet, Count = " + std::to_string(i)));
        tick_helper(fake_port, driver, "{\"L\":0.10,\"R\":0.10}\n", current_time, start_time, FaultReason::not_armed_yet, BoardFeedback{0.10, 0.10}, "Good Line, Not armed yet, Valid Feedback");
    }
    CHECK_EQ_L(driver.rearm(), false, at_ms(current_time, start_time, "Not armed yet, Count = 19"));
    compare_fault_reason(driver.reason(), FaultReason::not_armed_yet, at_ms(current_time, start_time, "Not Armed Yet, count = 19"));

    // t = 805 + (25 * 6) of silence, still not armed but last_feedback_line_ is live and will lapse soon
    for (int i = 0; i < 6; i++){
        current_time += std::chrono::milliseconds{25};
        CHECK_EQ_L(driver.rearm(), false, at_ms(current_time, start_time, "Not armed yet, Count = " + std::to_string(i)));
        tick_helper(fake_port, driver, "", current_time, start_time, FaultReason::not_armed_yet, std::nullopt, "No Line, Not Armed Yet, No Feedback");
    }

    // t = 955 + 15 lapses
    current_time += std::chrono::milliseconds{15};
    tick_helper(fake_port, driver, "{\"L\":0.10,\"R\":0.10}\n", current_time, start_time, FaultReason::feedback_silent, BoardFeedback{0.10, 0.10}, "Good Line, Lapsed, Valid Feedback");
    CHECK_EQ_L(driver.rearm(), false, at_ms(current_time, start_time, "Feedback is silent, Count = 1"));
    compare_fault_reason(driver.reason(), FaultReason::feedback_silent, at_ms(current_time, start_time, "Feedback Silent, count = 1"));

    // 19 on time messages, then we can re-arm
    for (int i = 0; i < 19; i++){
        current_time += std::chrono::milliseconds{25};
        CHECK_EQ_L(driver.rearm(), false, at_ms(current_time, start_time, "Feedback is silent, Count = " + std::to_string(i)));
        tick_helper(fake_port, driver, "{\"L\":0.10,\"R\":0.10}\n", current_time, start_time, FaultReason::feedback_silent, BoardFeedback{0.10, 0.10}, "Good Line, Feedback Silent, Valid Feedback");
    }
    CHECK_EQ_L(driver.rearm(), true, at_ms(current_time, start_time, "Re-armed after silence, Count = 20"));
    compare_fault_reason(driver.reason(), std::nullopt, at_ms(current_time, start_time, "Empty Reason, just re-armed after silence, count = 20"));
}

// Test 8.
void test_port_disappear(){
    kit::current_test = __func__;

    FakePort fake_port;
    Driver driver(fake_port);
    Time start_time {};
    Time current_time {};

    // At startup, Not armed yet
    compare_fault_reason(driver.reason(), FaultReason::not_armed_yet, at_ms(current_time, start_time, "Fault Reason on Startup Not Armed Yet"));
    // re-arm
    current_time = rearming_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::not_armed_yet, BoardFeedback{0, 0}, "Arming procedure while fault is Not Armed Yet");
    // valid after arming
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");

    // Port Failure on Drive
    std::size_t i = 1;
    fake_port.next_read_string = std::nullopt;
    process_drive_command_failure_helper(fake_port, driver, WheelSpeeds{0.5, 0.5}, current_time, start_time, PortStatus::error, DriveStatus::write_error, FaultReason::port_error, i, DriveCommand{1, 0.5, 0.5}, "{\"T\": 1, \"L\": 0.50, \"R\": 0.50}\n", "Drive Command Failure Procedure");
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, std::nullopt, current_time, start_time, FaultReason::port_error, std::nullopt, "Bad Line, Fault is Port Error, Invalid Feedback");

    // Port Failure on Drive Again
    fake_port.next_read_string = std::nullopt;
    process_drive_command_failure_helper(fake_port, driver, WheelSpeeds{1.5, 0.8}, current_time, start_time, PortStatus::error, DriveStatus::refused, FaultReason::port_error, i, DriveCommand{1, 0.5, 0.5}, "{\"T\": 1, \"L\": 0.50, \"R\": 0.50}\n", "Drive Command Fails Again and Refused");
    compare_fault_reason(driver.reason(), FaultReason::port_error, at_ms(current_time, start_time, "Fault Reason on Port Error Remains"));
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, std::nullopt, current_time, start_time, FaultReason::port_error, std::nullopt, "Bad Line, Port Read Error, Invalid Feedback");

    // Stop command port error
    i++;
    fake_port.next_read_string = std::nullopt;
    process_stop_command_failure_helper(fake_port, driver, current_time, start_time, PortStatus::error, DriveStatus::write_error, FaultReason::port_error, i, "Stop Command Failure Procedure with Port Error");
    current_time += std::chrono::milliseconds{25};
    compare_fault_reason(driver.reason(), FaultReason::port_error, at_ms(current_time, start_time, "Fault Reason on Port Error Remains"));
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, std::nullopt, current_time, start_time, FaultReason::port_error, std::nullopt, "Bad Line, Port Read Error, Invalid Feedback");

    // Port Opens, Drive command refused while faulted
    fake_port.next_write_status = PortStatus::written;
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, 0.5}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0, 0}, "{\"T\": 1, \"L\": 0.00, \"R\": 0.00}\n", "Drive Command Procedure");
    compare_fault_reason(driver.reason(), FaultReason::port_error, at_ms(current_time, start_time, "Fault Reason on Port Error Remains"));
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::port_error, BoardFeedback{0, 0}, "Good Line, Fault is Port Error, Valid Feedback");

    // re-arm
    current_time = rearming_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::port_error, BoardFeedback{0, 0}, "Arming procedure while Fault is Port Error");
    // valid after arming
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");
    compare_fault_reason(driver.reason(), std::nullopt, at_ms(current_time, start_time, "No Fault, Armed"));

    // Drive command accepted, no faults
    i++;
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.6, 0.6}, current_time, start_time, DriveStatus::frame_written, i, DriveCommand{1, 0.6, 0.6}, "{\"T\": 1, \"L\": 0.60, \"R\": 0.60}\n", "Drive Command Procedure");
    compare_fault_reason(driver.reason(), std::nullopt, at_ms(current_time, start_time, "No Fault, Armed"));
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0.60,\"R\":0.60}\n", current_time, start_time, std::nullopt, BoardFeedback{0.6, 0.6}, "Good Line, No Faults, Valid Feedback");

}

// Test 9.
// a line split across two reads
void test_feedback_pieces(){
    kit::current_test = __func__;

    FakePort fake_port;
    Driver driver(fake_port);
    Time current_time {};
    Time start_time {};

    // At startup, Not armed yet
    compare_fault_reason(driver.reason(), FaultReason::not_armed_yet, at_ms(current_time, start_time, "Fault Reason on Startup Not Armed Yet"));

    // line split across two reads
    tick_helper(fake_port, driver, "{\"L\": 0.1", current_time, start_time, FaultReason::not_armed_yet, std::nullopt, "First Half, Not Armed, Empty Feedback");
    
    current_time += std::chrono::milliseconds{25};
    tick_helper(fake_port, driver, "2, \"R\": 0.35}\n", current_time, start_time, FaultReason::not_armed_yet, BoardFeedback{0.12, 0.35}, "Second Half, Not Armed, Complete Feedback");
    // at this point rearm_count_ = 1

    // noise is skipped, empty tick result
    current_time += std::chrono::milliseconds{25};
    tick_helper(fake_port, driver, "xx#!\n", current_time, start_time, FaultReason::not_armed_yet, std::nullopt, "Noise with New Line, Not Armed, Empty Feedback");

    // skip to rearm_count_ = 17
    for (int i = 0; i < 16; i++){
        current_time += std::chrono::milliseconds{25};
        tick_helper(fake_port, driver, "{\"L\":0.10,\"R\":0.10}\n", current_time, start_time, FaultReason::not_armed_yet, BoardFeedback{0.10, 0.10}, "Good Line, Not Armed, Valid Feedback");
    }

    // three good lines in one read count once toward Re-arm, and the newest is the one handed back
    current_time += std::chrono::milliseconds{25};
    tick_helper(fake_port, driver, "{\"L\":0.10,\"R\":0.10}\n{\"L\":0.12,\"R\":0.12}\n{\"L\":0.12,\"R\":0.15}\nxy}!\n{\"L\":0.14,", current_time, start_time, FaultReason::not_armed_yet, BoardFeedback{0.12, 0.15}, "Three Good Lines, Not Armed -> Armed, Valid Feedback, Count = 18");
    CHECK_EQ_L(driver.rearm(), false, at_ms(current_time, start_time, "Not Re-armed Yet, Count = 18"));

    // Re-arm Count = 19
    current_time += std::chrono::milliseconds{25};
    tick_helper(fake_port, driver, "xy}!\n{\"L\":0.10,\"R\":0.10}\n{\"L\":0.12,\"R\":0.12}\n{\"L\":0.13,\"R\":0.16}\n\"R\":0.14}\n", current_time, start_time, FaultReason::not_armed_yet, BoardFeedback{0.13, 0.16}, "Three Good Lines, Not Armed -> Armed, Valid Feedback, Count = 19");
    CHECK_EQ_L(driver.rearm(), false, at_ms(current_time, start_time, "Not Re-armed Yet, Count = 19"));

    // Re-arm Count = 20
    current_time += std::chrono::milliseconds{25};
    tick_helper(fake_port, driver, "{\"L\":0.10,\"R\":0.10}\n{\"L\":0.12,\"R\":0.12}\nxy}!\n{\"L\":0.14,\"R\":0.17}\n", current_time, start_time, FaultReason::not_armed_yet, BoardFeedback{0.14, 0.17}, "Three Good Lines, Not Armed -> Armed, Valid Feedback, Count = 20");
    CHECK_EQ_L(driver.rearm(), true, at_ms(current_time, start_time, "Re-armed, Count = 20"));
    compare_fault_reason(driver.reason(), std::nullopt, at_ms(current_time, start_time, "Armed after count = 20"));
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

// Test 12.
void test_speed_limit(){
    kit::current_test = __func__;

    FakePort fake_port;
    Driver driver(fake_port);
    Time start_time {};
    Time current_time {};

    // At startup, Not armed yet
    compare_fault_reason(driver.reason(), FaultReason::not_armed_yet, at_ms(current_time, start_time, "Fault Reason on Startup Not Armed Yet"));

    current_time = rearming_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::not_armed_yet, BoardFeedback{0, 0}, "Arming procedure while fault is Not Armed Yet");

    // valid after arming
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");
    
    // Valid Drive command
    std::size_t i = 1;
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, 0.4}, current_time, start_time, DriveStatus::frame_written, i, DriveCommand{1, 0.5, 0.4}, "{\"T\": 1, \"L\": 0.50, \"R\": 0.40}\n", "Process Drive Command Procedure");

    // one tick
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0.50,\"R\":0.40}\n", current_time, start_time, std::nullopt, BoardFeedback{0.5, 0.4}, "Good Line, Armed, Valid Feedback");

    // Bad drive command 
    process_drive_command_helper(fake_port, driver, WheelSpeeds{2.0, 0.4}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.5, 0.4}, "{\"T\": 1, \"L\": 0.50, \"R\": 0.40}\n", "Process Drive Command Procedure");

    // one tick
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0.50,\"R\":0.40}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0.5, 0.4}, "Good Line, Faulted Bad Speed, Valid Feedback, count = 1");

    // Faulted, drive command refused
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, 0.4}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.5, 0.4}, "{\"T\": 1, \"L\": 0.50, \"R\": 0.40}\n", "Process Drive Command Procedure");

    // one tick
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0.00,\"R\":0.00}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0, 0}, "Good Line, Faulted Bad Speed, Valid Feedback, count = 2");

    // Stop Frame is Accepted while remaining faulted
    i++;
    process_stop_command_helper(fake_port, driver, current_time, start_time, i, "Stop Command Procedure");
    
    // one tick
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0.00,\"R\":0.00}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0, 0}, "Good Line, Faulted Bad Speed, Valid Feedback, count = 3");

    // skip to rearm_count_ = 20
    for (int j = 1; j <= 17; j++){
        current_time += std::chrono::milliseconds{50};
        tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0, 0}, "Good Line, Not Armed, Valid Feedback");
        // at rearm_count_ = 19, try to rearm and expect to fail
        if (j == 16) {
            CHECK_EQ_L(driver.rearm(), false, at_ms(current_time, start_time, "Failed to Re-armed, Count = 19"));
        }
    }
    CHECK_EQ_L(driver.rearm(), true, at_ms(current_time, start_time, "Re-armed, Count = 20"));
    compare_fault_reason(driver.reason(), std::nullopt, at_ms(current_time, start_time, "Armed after count = 20"));
    
    // valid after arming
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");
    
    i++;
    // Valid Drive command
    process_drive_command_helper(fake_port, driver, WheelSpeeds{1.0, -1.5}, current_time, start_time, DriveStatus::frame_written, i, DriveCommand{1, 1.0, -1.5}, "{\"T\": 1, \"L\": 1.00, \"R\": -1.50}\n", "Process Drive Command Procedure");
    // Bad drive command 
    process_drive_command_helper(fake_port, driver, WheelSpeeds{-2.0, 0.5}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 1.0, -1.5}, "{\"T\": 1, \"L\": 1.00, \"R\": -1.50}\n", "Process Drive Command Procedure with Bad Speed. count = 0");
    // Stop Frame is Accepted while remaining faulted
    i++;
    process_stop_command_helper(fake_port, driver, current_time, start_time, i, "Stop Command Procedure");
    // Faulted, drive command refused
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, 0.4}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.0, 0.0}, stop_frame, "Process Drive Command Procedure");

    // rearm again
    current_time = rearming_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0, 0}, "Arming procedure while fault is Bad Speed");
    // valid after arming
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");
    
    i++;
    // Valid Drive command
    process_drive_command_helper(fake_port, driver, WheelSpeeds{-1.0, 1.5}, current_time, start_time, DriveStatus::frame_written, i, DriveCommand{1, -1.0, 1.5}, "{\"T\": 1, \"L\": -1.00, \"R\": 1.50}\n", "Process Drive Command Procedure");
    // Bad drive command 
    process_drive_command_helper(fake_port, driver, WheelSpeeds{-1.2, 2.0}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, -1.0, 1.5}, "{\"T\": 1, \"L\": -1.00, \"R\": 1.50}\n", "Process Drive Command Procedure with Bad Speed. count = 0");
    // Stop Frame is Accepted while remaining faulted
    i++;
    process_stop_command_helper(fake_port, driver, current_time, start_time, i, "Stop Command Procedure");
    // Faulted, drive command refused
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, 0.4}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.0, 0.0}, stop_frame, "Process Drive Command Procedure");

    // rearm again
    current_time = rearming_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0, 0}, "Arming procedure while fault is Bad Speed");
    // valid after arming
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");
    
    i++;
    // Valid Drive command
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.2, 0.4}, current_time, start_time, DriveStatus::frame_written, i, DriveCommand{1, 0.2, 0.4}, "{\"T\": 1, \"L\": 0.20, \"R\": 0.40}\n", "Process Drive Command Procedure");
    // Bad drive command 
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, -2.0}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.2, 0.4}, "{\"T\": 1, \"L\": 0.20, \"R\": 0.40}\n", "Process Drive Command Procedure with Bad Speed. count = 0");
    // Faulted, drive command refused
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, 0.4}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.2, 0.4}, "{\"T\": 1, \"L\": 0.20, \"R\": 0.40}\n", "Process Drive Command Procedure");
    // Stop Frame is Accepted while remaining faulted
    i++;
    process_stop_command_helper(fake_port, driver, current_time, start_time, i, "Stop Command Procedure");
    // one tick
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0.00,\"R\":0.00}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0, 0}, "Good Line, Faulted Bad Speed, Valid Feedback, count = 0");

    // rearm again
    current_time = rearming_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0, 0}, "Arming procedure while fault is Bad Speed");
    // valid after arming
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");
    
    // Test Not a number on left 
    i++;
    // Valid Drive command
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.3, 0.5}, current_time, start_time, DriveStatus::frame_written, i, DriveCommand{1, 0.3, 0.5}, "{\"T\": 1, \"L\": 0.30, \"R\": 0.50}\n", "Process Drive Command Procedure");
    // Bad drive command 
    process_drive_command_helper(fake_port, driver, WheelSpeeds{kNaN, 1.0}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.3, 0.5}, "{\"T\": 1, \"L\": 0.30, \"R\": 0.50}\n", "Process Drive Command Procedure with Bad Speed. count = 0");
    // Faulted, drive command refused
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, 0.4}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.3, 0.5}, "{\"T\": 1, \"L\": 0.30, \"R\": 0.50}\n", "Process Drive Command Procedure");
    // one tick
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0.30,\"R\":0.50}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0.3, 0.5}, "Good Line, Faulted Bad Speed, Valid Feedback, count = 0");
    // Stop Frame is Accepted while remaining faulted
    i++;
    process_stop_command_helper(fake_port, driver, current_time, start_time, i, "Stop Command Procedure");

    // rearm again
    current_time = rearming_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0, 0}, "Arming procedure while fault is Bad Speed");
    // valid after arming
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");
    
    // Test Not a number on right 
    i++;
    // Valid Drive command
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, 0.6}, current_time, start_time, DriveStatus::frame_written, i, DriveCommand{1, 0.5, 0.6}, "{\"T\": 1, \"L\": 0.50, \"R\": 0.60}\n", "Process Drive Command Procedure");
    // Bad drive command 
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.1, kNaN}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.5, 0.6}, "{\"T\": 1, \"L\": 0.50, \"R\": 0.60}\n", "Process Drive Command Procedure with Bad Speed. count = 0");
    // Faulted, drive command refused
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, 0.4}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.5, 0.6}, "{\"T\": 1, \"L\": 0.50, \"R\": 0.60}\n", "Process Drive Command Procedure");
    // Stop Frame is Accepted while remaining faulted
    i++;
    process_stop_command_helper(fake_port, driver, current_time, start_time, i, "Stop Command Procedure");
    // one tick
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0.00,\"R\":0.00}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0, 0}, "Good Line, Faulted Bad Speed, Valid Feedback, count = 0");

    // rearm again
    current_time = rearming_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0, 0}, "Arming procedure while fault is Bad Speed");
    // valid after arming
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");
    
    // Test Not a number on both 
    i++;
    // Valid Drive command
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, 0.6}, current_time, start_time, DriveStatus::frame_written, i, DriveCommand{1, 0.5, 0.6}, "{\"T\": 1, \"L\": 0.50, \"R\": 0.60}\n", "Process Drive Command Procedure");
    // Bad drive command 
    process_drive_command_helper(fake_port, driver, WheelSpeeds{kNaN, kNaN}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.5, 0.6}, "{\"T\": 1, \"L\": 0.50, \"R\": 0.60}\n", "Process Drive Command Procedure with Bad Speed. count = 0");
    // Faulted, drive command refused
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, 0.4}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.5, 0.6}, "{\"T\": 1, \"L\": 0.50, \"R\": 0.60}\n", "Process Drive Command Procedure");
    // Stop Frame is Accepted while remaining faulted
    i++;
    process_stop_command_helper(fake_port, driver, current_time, start_time, i, "Stop Command Procedure");
    // one tick
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0.00,\"R\":0.00}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0, 0}, "Good Line, Faulted Bad Speed, Valid Feedback, count = 0");
    

    // rearm again
    current_time = rearming_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0, 0}, "Arming procedure while fault is Bad Speed");
    // valid after arming
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");
    

    // Test inf speed on both 
    i++;
    // Valid Drive command
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, 0.6}, current_time, start_time, DriveStatus::frame_written, i, DriveCommand{1, 0.5, 0.6}, "{\"T\": 1, \"L\": 0.50, \"R\": 0.60}\n", "Process Drive Command Procedure");
    // Bad drive command 
    process_drive_command_helper(fake_port, driver, WheelSpeeds{kInf, kInf}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.5, 0.6}, "{\"T\": 1, \"L\": 0.50, \"R\": 0.60}\n", "Process Drive Command Procedure with Bad Speed. count = 0");
    // Faulted, drive command refused
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, 0.4}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.5, 0.6}, "{\"T\": 1, \"L\": 0.50, \"R\": 0.60}\n", "Process Drive Command Procedure");
    // Stop Frame is Accepted while remaining faulted
    i++;
    process_stop_command_helper(fake_port, driver, current_time, start_time, i, "Stop Command Procedure");
    // one tick
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0.00,\"R\":0.00}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0, 0}, "Good Line, Faulted Bad Speed, Valid Feedback, count = 0");

    // rearm again
    current_time = rearming_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0, 0}, "Arming procedure while fault is Bad Speed");
    // valid after arming
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");
    

    // Test inf speed on left 
    i++;
    // Valid Drive command
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.02, 0.06}, current_time, start_time, DriveStatus::frame_written, i, DriveCommand{1, 0.02, 0.06}, "{\"T\": 1, \"L\": 0.02, \"R\": 0.06}\n", "Process Drive Command Procedure");
    // Bad drive command 
    process_drive_command_helper(fake_port, driver, WheelSpeeds{kInf, 0.7}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.02, 0.06}, "{\"T\": 1, \"L\": 0.02, \"R\": 0.06}\n", "Process Drive Command Procedure with Bad Speed. count = 0");
    // Faulted, drive command refused
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, 0.4}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.02, 0.06}, "{\"T\": 1, \"L\": 0.02, \"R\": 0.06}\n", "Process Drive Command Procedure");
    // Stop Frame is Accepted while remaining faulted
    i++;
    process_stop_command_helper(fake_port, driver, current_time, start_time, i, "Stop Command Procedure");
    // one tick
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0.00,\"R\":0.00}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0, 0}, "Good Line, Faulted Bad Speed, Valid Feedback, count = 0");

    // rearm again
    current_time = rearming_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0, 0}, "Arming procedure while fault is Bad Speed");
    // valid after arming
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");
    
    // Test inf speed on right 
    i++;
    // Valid Drive command
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.03, 0.04}, current_time, start_time, DriveStatus::frame_written, i, DriveCommand{1, 0.03, 0.04}, "{\"T\": 1, \"L\": 0.03, \"R\": 0.04}\n", "Process Drive Command Procedure");
    // Bad drive command 
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.9, kInf}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.03, 0.04}, "{\"T\": 1, \"L\": 0.03, \"R\": 0.04}\n", "Process Drive Command Procedure with Bad Speed. count = 0");
    // Faulted, drive command refused
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, 0.4}, current_time, start_time, DriveStatus::refused, i, DriveCommand{1, 0.03, 0.04}, "{\"T\": 1, \"L\": 0.03, \"R\": 0.04}\n", "Process Drive Command Procedure");
    // Stop Frame is Accepted while remaining faulted
    i++;
    process_stop_command_helper(fake_port, driver, current_time, start_time, i, "Stop Command Procedure");
    // one tick
    current_time += std::chrono::milliseconds{50};
    tick_helper(fake_port, driver, "{\"L\":0.00,\"R\":0.00}\n", current_time, start_time, FaultReason::bad_speed, BoardFeedback{0, 0}, "Good Line, Faulted Bad Speed, Valid Feedback, count = 0");
    
}

// Test 13. 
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

// Wire Drive Parsing
void test_parse_drive_frame(){
    kit::current_test = __func__;

    // Healhty line
    compare_drive_frame(
        parse_drive_frame("{\"T\": 1, \"L\": 0.12, \"R\": 0.12}\n"), 
        DriveCommand{1, 0.12, 0.12}, "Healthy Drive Frame"
    );

    // Healthy line, zero
    compare_drive_frame(
        parse_drive_frame("{\"T\": 1, \"L\": 0, \"R\": 0}\n"), 
        DriveCommand{1, 0, 0}, "Healthy Drive Frame"
    );

    // Healthy different order
    compare_drive_frame(
        parse_drive_frame("{\"R\": 0.13, \"T\": 1, \"L\": 0.11}\n"), 
        DriveCommand{1, 0.11, 0.13}, "Different Order Healthy Drive Frame"
    );

    // Different keys
    compare_drive_frame(
        parse_drive_frame("{\"T\": 1, \"Z\": 123, \"L\": 0.12, \"Y\": \"Hello\", \"R\": 0.12}\n"), 
        DriveCommand{1, 0.12, 0.12}, "More Keys Healthy Drive Frame"
    );

    // No new line, Bad
    compare_drive_frame(
        parse_drive_frame("{\"T\": 1, \"L\": 0.12, \"R\": 0.12}"), 
        std::nullopt, "Bad Drive Frame, Missing New Line"
    );

    // Wrong Type, Bad
    compare_drive_frame(
        parse_drive_frame("{\"T\": 2, \"L\": 0.12, \"R\": 0.12}\n"), 
        std::nullopt, "Bad Drive Frame, Wrong Type"
    );

    // Missing Type
    compare_drive_frame(
        parse_drive_frame("{\"L\": 0.12, \"R\": 0.12}\n"), 
        std::nullopt, "Bad Drive Frame, Missing T"
    );

    // Missing L
    compare_drive_frame(
    parse_drive_frame("{\"T\": 1, \"R\": 0.12}\n"), 
    std::nullopt, "Bad Drive Frame, Missing L"
    );

    // Missing R
    compare_drive_frame(
        parse_drive_frame("{\"T\": 1, \"L\": 0.12}\n"), 
        std::nullopt, "Bad Drive Frame, Missing R"
    );
}

// Drive Frame Building Tests
void test_drive_framing(){
    kit::current_test = __func__;

    FakePort fake_port;
    Driver driver(fake_port);
    Time current_time {};
    Time start_time {};

    // At startup, Not armed yet
    compare_fault_reason(driver.reason(), FaultReason::not_armed_yet, at_ms(current_time, start_time, "Fault Reason on Startup Not Armed Yet"));

    // skip to rearm_count_ = 20
    current_time = rearming_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, FaultReason::not_armed_yet, BoardFeedback{0, 0}, "Arming procedure while fault is Not Armed Yet");
    
    // valid after arming
    current_time += std::chrono::milliseconds{25};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");

    // Drive and compare written frame
    std::size_t i = 1;
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0, 0}, current_time, start_time, DriveStatus::frame_written, i, DriveCommand{1, 0, 0}, "{\"T\": 1, \"L\": 0.00, \"R\": 0.00}\n", "Process Drive Command Procedure");
    i++;

    current_time += std::chrono::milliseconds{25};
    process_drive_command_helper(fake_port, driver, WheelSpeeds{0.5, 1}, current_time, start_time, DriveStatus::frame_written, i, DriveCommand{1, 0.5, 1}, "{\"T\": 1, \"L\": 0.50, \"R\": 1.00}\n", "Process Drive Command Procedure");
    i++;

    current_time += std::chrono::milliseconds{25};
    process_drive_command_helper(fake_port, driver, WheelSpeeds{-0.2987, -0.2999}, current_time, start_time, DriveStatus::frame_written, i, DriveCommand{1, -0.29, -0.29}, "{\"T\": 1, \"L\": -0.29, \"R\": -0.29}\n", "Process Drive Command Procedure");
    i++;

    current_time += std::chrono::milliseconds{25};
    process_drive_command_helper(fake_port, driver, WheelSpeeds{-0.004, -0.0}, current_time, start_time, DriveStatus::frame_written, i,  DriveCommand{1, 0, 0}, "{\"T\": 1, \"L\": 0.00, \"R\": 0.00}\n", "Process Drive Command Procedure");
    i++;

    current_time += std::chrono::milliseconds{25};
    process_drive_command_helper(fake_port, driver, WheelSpeeds{-1.9999, 1.99999999}, current_time, start_time, DriveStatus::frame_written, i,  DriveCommand{1, -1.99, 1.99}, "{\"T\": 1, \"L\": -1.99, \"R\": 1.99}\n", "Process Drive Command Procedure");
    i++;

    // update feedback
    current_time += std::chrono::milliseconds{25};
    tick_helper(fake_port, driver, "{\"L\":0,\"R\":0}\n", current_time, start_time, std::nullopt, BoardFeedback{0, 0}, "Good Line, Armed, Valid Feedback");
    
    double left_speed = std::nextafter(2.0, 0.0);
    double right_speed = std::nextafter(-2.0, 0.0);
    process_drive_command_helper(fake_port, driver, WheelSpeeds{left_speed, right_speed}, current_time, start_time, DriveStatus::frame_written, i,  DriveCommand{1, 1.99, -1.99}, "{\"T\": 1, \"L\": 1.99, \"R\": -1.99}\n", "Process Drive Command Procedure");
    i++;

    // Bad drive command is refused
    current_time += std::chrono::milliseconds{25};
    CHECK_EQ_E(driver.drive(WheelSpeeds{-2.0, 2.5}), DriveStatus::refused, at_ms(current_time, start_time, "Drive Status is Refused bad speed"));
    CHECK_EQ_L(fake_port.bytes_attempted.size(), static_cast<std::size_t>(i - 1), at_ms(current_time, start_time, "Bytes Attempted Matches Drive Iteration: " + std::to_string(i)));
}

// Serial Port Integration
void test_serial_port_happy(){
    kit::current_test = __func__;

    PtyPair pty;
    SerialPort port(std::chrono::milliseconds{10}, pty.path);
    
    check_bytes_read(port.read(), 0, "", "Empty First Read");
    CHECK_EQ_L(port.is_open(), true, "Port is Open After First Empty Read");
    pty.close_slave();

    Driver driver(port);
    Time current_time {};
    Time start_time {};

    compare_fault_reason(driver.reason(), FaultReason::not_armed_yet, at_ms(current_time, start_time, "Fault Reason on Startup Not Armed Yet"));

    std::string json_frame = "{\"L\":0,\"R\":0}\n";
    std::string drive_frame = "{\"T\": 1, \"L\": 0.50, \"R\": 0.50}\n";
    for (int i = 0; i < 20; i++){
        current_time += std::chrono::milliseconds{50};
        tick_helper_real_port(pty, driver, json_frame, current_time, start_time, FaultReason::not_armed_yet, BoardFeedback{0, 0}, "Good Line, Not Armed, Valid Feedback");
    }

    CHECK_EQ_L(driver.rearm(), true, at_ms(current_time, start_time, "Re-armed, Count = 20"));
    compare_fault_reason(driver.reason(), std::nullopt, at_ms(current_time, start_time,"Armed after count = 20"));

    process_drive_command_helper_real_port(pty, driver, WheelSpeeds{0.5, 0.5}, current_time, start_time, DriveStatus::frame_written, drive_frame.size(), DriveCommand{1, 0.5, 0.5}, drive_frame, "Process Drive Command");

}

void test_serial_port_disconnect(){
    kit::current_test = __func__;

    PtyPair pty;
    SerialPort port(std::chrono::milliseconds{10}, pty.path);
    
    check_bytes_read(port.read(), 0, "", "Empty First Read");
    CHECK_EQ_L(port.is_open(), true, "Port is Open After First Empty Read");
    pty.close_slave();

    Driver driver(port);
    Time current_time {};
    Time start_time {};

    compare_fault_reason(driver.reason(), FaultReason::not_armed_yet, at_ms(current_time, start_time, "Fault Reason on Startup Not Armed Yet"));

    std::string json_frame = "{\"L\":0,\"R\":0}\n";
    for (int i = 0; i < 20; i++){
        current_time += std::chrono::milliseconds{50};
        tick_helper_real_port(pty, driver, json_frame, current_time, start_time, FaultReason::not_armed_yet, BoardFeedback{0, 0}, "Good Line, Not Armed, Valid Feedback");
    }

    CHECK_EQ_L(driver.rearm(), true, at_ms(current_time, start_time, "Re-armed, Count = 20"));
    compare_fault_reason(driver.reason(), std::nullopt, at_ms(current_time, start_time,"Armed after count = 20"));

    pty.close_master();
    CHECK_EQ_E(driver.drive(WheelSpeeds{0.5, 0.5}), DriveStatus::write_error, "Drive Write Error After Closing Master");
    compare_fault_reason(driver.reason(), FaultReason::port_error, at_ms(current_time, start_time, "Port Error after Closing Master"));
    CHECK_EQ_L(port.is_open(), false, "Port Closed After Closing Master");
    
    CHECK_EQ_E(driver.drive(WheelSpeeds{0.5, 0.5}), DriveStatus::refused, "Drive Refused While Faulted");
    CHECK_EQ_E(driver.stop(), DriveStatus::write_error, "Stop Failed While Port is Closed");
}

void test_serial_port_recovery(){
    kit::current_test = __func__;

    PtyPair pty;
    const char* target = pty.path.c_str();
    const char* link = "/tmp/dummy_link.txt"; 
    ::unlink(link);
    CHECK_EQ_L(::symlink(target, link), 0, "First Symlink Success");

    SerialPort port(std::chrono::milliseconds{10}, std::string(link));
    check_bytes_read(port.read(), 0, "", "Empty First Read");
    CHECK_EQ_L(port.is_open(), true, "Port is Open After First Empty Read");
    pty.close_slave();

    Driver driver(port);
    Time current_time {};
    Time start_time {};

    compare_fault_reason(driver.reason(), FaultReason::not_armed_yet, at_ms(current_time, start_time, "Fault Reason on Startup Not Armed Yet"));

    std::string json_frame = "{\"L\":0,\"R\":0}\n";
    for (int i = 0; i < 20; i++){
        current_time += std::chrono::milliseconds{50};
        tick_helper_real_port(pty, driver, json_frame, current_time, start_time, FaultReason::not_armed_yet, BoardFeedback{0, 0}, "Good Line, Not Armed, Valid Feedback");
    }

    CHECK_EQ_L(driver.rearm(), true, at_ms(current_time, start_time, "Re-armed, Count = 20"));
    compare_fault_reason(driver.reason(), std::nullopt, at_ms(current_time, start_time,"Armed after count = 20"));

    pty.close_master();
    CHECK_EQ_E(driver.drive(WheelSpeeds{0.5, 0.5}), DriveStatus::write_error, "Drive Write Error After Closing Master");
    compare_fault_reason(driver.reason(), FaultReason::port_error, at_ms(current_time, start_time, "Port Error after Closing Master"));
    CHECK_EQ_L(port.is_open(), false, "Port Closed After Closing Master");
    
    // Replug
    PtyPair pty2;
    const char* second_target = pty2.path.c_str();
    ::unlink(link);
    CHECK_EQ_L(::symlink(second_target, link), 0, "Second Symlink Success");
    check_bytes_read(port.read(), 0, "", "Empty First Read on New Symlink");
    CHECK_EQ_L(port.is_open(), true, "Port is Open After First Empty Read on New Symlink");
    pty.close_slave();

    for (int i = 0; i < 20; i++){
        current_time += std::chrono::milliseconds{50};
        tick_helper_real_port(pty2, driver, json_frame, current_time, start_time, FaultReason::port_error, BoardFeedback{0, 0}, "Good Line, Faulted Port Error, Valid Feedback");
    }

    CHECK_EQ_L(driver.rearm(), true, at_ms(current_time, start_time, "Re-armed Again, Count = 20"));
    compare_fault_reason(driver.reason(), std::nullopt, at_ms(current_time, start_time,"Armed Again after count = 20"));

    std::string drive_frame = "{\"T\": 1, \"L\": 0.50, \"R\": 0.50}\n";
    process_drive_command_helper_real_port(pty2, driver, WheelSpeeds{0.5, 0.5}, current_time, start_time, DriveStatus::frame_written, drive_frame.size(), DriveCommand{1, 0.5, 0.5}, drive_frame, "Process Drive Command After Replug");

    ::unlink(link);
}

int main(){

    test_healthy_command(); // 1
    test_healthy_stop_command(); // 2
    test_timeout(); // 3 
    test_feedback_lease(); // 4
    test_latching(); // 5
    test_rearm(); // 6
    test_re_arm_restart(); // 7
    test_port_disappear(); // 8
    test_feedback_pieces(); // 9
    test_startup(); // 10 
    test_stop_while_faulted(); // 11
    test_speed_limit(); // 12
    test_partial_write(); // 13
    test_stop_error(); // 14
    test_parse_feedback(); // wire 
    test_parse_drive_frame(); // wire
    test_drive_framing(); // drive frame

    // testing with Serial Port
    test_serial_port_happy();
    test_serial_port_disconnect();
    test_serial_port_recovery();


    return kit::finish();
}