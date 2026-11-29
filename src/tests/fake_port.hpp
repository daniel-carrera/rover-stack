// The tests' port.
// It is a recorder and a puppet:
//  It keeps every frame the driver hands it, and answers what the test set before the call.
//  Never waits, never reads the clock, never touches a device.
// The test sets a knob, calls one driver function, reads the record.

#pragma once

#include "src/port.hpp"
#include <vector>

class FakePort : public Port {
public:

    // Records the frame for what the answer will be.
    // The test counts the attempts made, success and failures.
    // Frame is copied, the string_view from the driver is not kept.
    PortStatus write(std::string_view bytes) override {
        bytes_attempted.push_back(std::string(bytes));
        return next_write_status;
    }

    // Hands back the queued value, then sets "" as the queued value.
    // Bytes are delivered once.
    // A failing port stays failing, nullopt doesn't set "".
    // A test that wants a second line must queue it again.
    std::optional<std::string> read() override {
        std::optional<std::string> out = next_read_string;
        if (next_read_string.has_value()){
            next_read_string = "";
        }
        return out;
    }

    // Members are public because the fake port exists to be tweaked by the tests
    // The driver cannot see them through the Port&

    // The answer every write call returns until the test changes it.
    // timed_out and error status are the fake blocking and failing set by the tests ahead of the call.
    PortStatus next_write_status = PortStatus::written;
    // The encoding from port.hpp.
    // Empty string means nothing arrived, nullopt means the port failed,
    // text is delivered, default is nothing arrived ""
    std::optional<std::string> next_read_string = "";
    // Every frame written, in order, one entry per call.
    // The driver's observable output, tests will parse this
    std::vector<std::string> bytes_attempted;
};