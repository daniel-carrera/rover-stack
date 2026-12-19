# rover-stack

The C++ rewrite of my rover's safety path. The first version is in Python. I am rewriting the part that decides whether the rover may move and the part that talks to the motor board, so the timing is predictable and every rule has a test.

The rover is driven from a web page. The operator holds the drive stick on the page, and while it is held the page posts a command every 50 ms. A Raspberry Pi takes the commands and writes wheel speeds to an ESP32 motor board over a serial line. The board keeps the vendor's firmware.

This code has not driven the rover yet. The tests run it against a fake port, pseudo-terminals, and made-up time.

## What is here

| Part | What it does | Status |
|---|---|---|
| Guard | Decides, for every command, whether the rover may move. Stops the rover when commands stop arriving for 300 ms or on an external fault (`fault()`), and keeps it stopped until a new press starts with the stick centered. | Built and tested across 13 tests. 3,084 of 3,084 checks pass. |
| Driver | The only part that talks to the motor board. Writes one frame (one JSON line) per call, reads the board's feedback, and faults when the feedback goes quiet for 165 ms. A faulted driver refuses to drive. | Built and tested (including 3 live PTY integration tests with `SerialPort`). 10,718 of 10,718 checks pass. |
| Wire | Parses the JSON lines that travel on the serial line. | Built and tested. Reads wheel speeds and feedback framing. |
| Port | The `Port` interface, `FakePort` for deterministic tests, and `SerialPort` (non-blocking POSIX serial with raw mode, steady-clock write deadlines, and reopen recovery). | Built and tested across 16 PTY tests. 6,217 of 6,217 checks pass. |
| Controller | The work of one tick. Reads the board, asks the guard, and writes the answer to the driver. Carries a fault from the driver to the guard, and turns stick values into wheel speeds. | Built and tested across 8 tests. 4,112 of 4,112 checks pass. |
| Core loop, command slot, request handler, operator's page | The page sends the commands. The handler asks the guard and fills the slot. The loop calls the controller every 25 ms. | Not in this repository yet. |

## How the parts fit

```mermaid
flowchart TD
    page["Operator's page<br/>posts a command every 50 ms"]
    handler["Request handler"]
    loop["Core loop<br/>one tick every 25 ms"]
    controller["Controller<br/>one step per tick"]
    guard["Guard"]
    driver["Driver"]
    port["Port"]
    board["ESP32 motor board"]

    page -->|command| handler
    handler -->|admit| guard
    guard -->|verdict| handler
    handler -->|accepted command, left in a slot| loop
    loop -->|step| controller
    controller -->|step result| loop
    controller -->|tick, fault| guard
    guard -->|tick output| controller
    controller -->|drive, stop, tick, rearm| driver
    driver -->|feedback and fault| controller
    driver -->|frames| port
    port -->|feedback bytes| driver
    port -->|serial line| board
    board -->|feedback| port

    classDef notHere stroke-dasharray: 5 5
    class page,handler,loop notHere
```

The dashed boxes are not in this repository yet.

The handler and the core loop are designed but not written. They will use the guard and the controller like this.

The request handler asks the guard about each command as it arrives (`admit`), so it can answer the page at once. `admit` only gives a verdict and changes nothing in the guard. When the verdict is accepted, the handler leaves the command in a slot, and the core loop picks it up on its next tick.

Every 25 ms the core loop takes whatever is in the slot and calls the controller's `step`. The controller is built, and one step does four things. It ticks the driver, which reads whatever feedback has arrived from the board. If the driver is faulted, it calls `guard.fault()` so the guard latches as well. It re-arms the driver if the operator asked. It ticks the guard with the waiting command, or with nothing. Then it turns the guard's answer into calls to the driver: one drive, one stop, or a burst of three stops. The burst is there because a frame can be lost on the wire, and the stop is the one that has to arrive.

These hold in every part of the code:

- The guard and the driver never read a clock. The core loop hands them the time, so every test picks its own.
- The guard never sees the motor board. The driver never sees the guard. The controller is the only place they meet.
- The rover starts stopped. The guard starts latched, which means stopped until a new press starts with the stick centered. The driver starts faulted, and stays that way until the board's feedback has been arriving on time and the core loop clears the fault.
- The driver always tries to write a stop, even while it is faulted.

## File layout

```
CMakeLists.txt
docs/
  guard.md              the guard's design, rule by rule
  driver.md             the driver's design
  controller.md         the controller's design
src/
  clock.hpp             the Time and Duration types
  guard.hpp, guard.cpp
  driver.hpp, driver.cpp
  controller.hpp, controller.cpp  one step per tick, and the stick mixer
  wire.hpp, wire.cpp    parsing for feedback lines and drive frames
  port.hpp              the Port interface
  serial_port.hpp, serial_port.cpp  POSIX serial port implementation
  tests/
    check.hpp           the test kit: CHECK_EQ and a tally
    fake_port.hpp       records every write and answers what the test set
    guard_helpers.hpp   builds commands and compares tick outputs
    driver_helpers.hpp  builds frames and compares driver results
    pty.cpp             pseudo-terminal pair helper for live serial tests
    test_guard.cpp
    test_driver.cpp
    test_serial_port.cpp
    test_controller.cpp
  third_party/
    nlohmann/           JSON for Modern C++ (MIT license)
```

## Build and run the tests

It needs CMake 3.20 or newer and a C++20 compiler.

```
cmake -S . -B build
cmake --build build
./build/test_guard
./build/test_driver
./build/test_serial_port
./build/test_controller
```

Each test program prints how many checks passed (24,131 total checks across the four suites). A check is one comparison of a result with what was expected.

Every warning is an error. The address and undefined-behavior sanitizers are on by default.

## More

- [docs/guard.md](docs/guard.md), [docs/driver.md](docs/driver.md) and [docs/controller.md](docs/controller.md) hold the design, with the known gaps listed.
- The lidar decoder from the same rewrite is in [stl19p-decoder](https://github.com/daniel-carrera/stl19p-decoder).
