// The Port is the driver's only way to communicate through the serial line.
// The port carries bytes and does not know anything about frames, lines or JSON.
// There are two implementations for the port, the real serial port, and the tests' fake port.
// For the real serial port, when writing it opens the device non-blocking: a stalled line must not stall the loop.

#pragma once
#include <string_view>
#include <string>
#include <optional>

// The answer to one write.
// written: every byte went out on the serial line
// timed_out: port waited its limit for the operating system to take the bytes, and it did not.
// error: operating system refused, the cable not being plugged in is the usual case.
// Anything less than all bytes is timed_out or error: a frame is never resumed
enum class PortStatus {
    written,
    timed_out,
    error
};

// The Driver class that uses this interface holds a Port&.
// Whoever builds the driver chooses which Port it gets.
class Port {
public: 
    // destroying through Port pointer should be safe
    // a FakePort destroyed through Port& would otherwise skip its own destructor
    virtual ~Port() = default;

    // no body here, every port supplies one

    // Takes the bytes of one frame and doesn't keep them.
    // The port owns the waiting: wait limit is given to the real port when built
    // The driver never knows the wait limit.
    // Returns when the bytes are with the operating system, not when they are on the wire.
    virtual PortStatus write(std::string_view) = 0; 

    // Returns at once with whatever has arrived since the last read.
    // Never waits.
    // An empty string return is "nothing arrived".
    // An empty optional return is "the port failed".
    // Bytes are delivered once, a second read returns nothing new.
    virtual std::optional<std::string> read() = 0;
};
