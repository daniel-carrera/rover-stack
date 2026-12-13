# The driver

Status: Built and tested (`src/driver.cpp`, `src/wire.cpp`, `src/serial_port.cpp`). `test_driver` passes 10,718 of 10,718 checks (including 3 live `Driver` + `SerialPort` PTY integration tests) and `test_serial_port` passes 6,217 of 6,217 checks. Numbers marked "unmeasured" come from reading or arithmetic and still need the bench. The wire format is read from the first version's code and is unconfirmed until bench check 8.

## What it is for

The driver is the only part of the stack that talks to the ESP32 motor board. The core loop hands it a narrow request, drive or stop, and the driver writes one frame to the serial line. It also reads the feedback the board sends and hands it back to the core loop.

The board keeps the vendor firmware, so the bytes on the wire are whatever that firmware reads. That format lives inside the driver and nowhere else.

The driver knows nothing about the guard. It never sees a press id, a counter or a kind of tick output.

## The interface

Two calls write to the board. A third, `tick`, reads from it and is described under Feedback on a tick.

| Call | Takes | Writes |
|---|---|---|
| `drive` | A left and a right wheel speed | One frame |
| `stop` | Nothing | One frame |

The core loop converts stick values to wheel speeds before it calls `drive`. The driver never sees a stick value.

A call gives back one of four answers: the frame was written, the write timed out, the port answered with an error, or the request was refused. After a timed out or an error answer, the rest of that tick's writes are skipped.

A `drive` is refused while the driver is faulted. A `drive` with either wheel speed at or above 2.0 in either direction is refused too, and it raises a fault. The first version's code says the firmware ignores such a speed, and a request for one means the core loop's conversion is wrong. Nothing is written for a refused drive.

Every write has a wait limit of 10 ms, so a blocked port cannot hold up the core loop. The number is provisional until bench check 7. When a write times out or answers with an error, the rest of that tick's writes are skipped.

A call does not say whether the board took the frame. A serial write can succeed with nobody listening. Whether the board answers a motion command at all is unmeasured (bench check 1), and the design does not depend on it. The driver learns that the board is alive from the feedback.

## The wire

This section is what the first version's code says. None of it is confirmed on the bench yet (bench check 8), and it changes if the bench says otherwise.

The line runs at 115200 baud. Each message is one JSON object on one line, ended by a newline.

A drive is `{"T": 1, "L": left, "R": right}`. A stop is the same command with both speeds at zero. There is no separate stop message.

A feedback line carries 14 fields: the two wheel speeds (`L`, `R`), two odometry counts (`odl`, `odr`), a voltage (`v`) and nine IMU values (`ax`, `ay`, `az`, `gx`, `gy`, `gz`, `mx`, `my`, `mz`). The driver hands these to the core loop as it reads them.

Only a whole line that parses and carries the feedback fields renews the feedback lease and counts toward Re-arm. Any other line is skipped and renews nothing.

By arithmetic, a byte takes about 87 microseconds at this speed. A stop frame of about 25 bytes takes about 2.2 ms, and a burst of three about 6.5 ms. Unmeasured (bench check 7).

## The port

The driver reaches the serial line through a port it is given. The port carries bytes, held as a `std::string`. It knows nothing about frames, lines or JSON. There are two ports: the real serial port, and a fake one for the tests.

| Call | Does |
|---|---|
| `write` | Takes the bytes of one frame. Answers written, timed out or error. |
| `read` | Returns at once with the bytes that have arrived, possibly none, or says that the port failed. It never waits. |

A failed read is not the same as a read with no bytes. "Nothing arrived" is an empty string. "The port failed" is an empty `std::optional`, and it raises the fault with the reason port error. The tick's writes are not skipped for it: drives are refused and the stop is still written.

Written means every byte of the frame went out. Anything less is timed out or error, and the driver never resumes a frame. Half a frame may be left on the wire. What the board does with it is unmeasured (bench check 9), and the burst of three stops is the protection.

The port does the waiting on a write. The limit is the 10 ms, handed to the real port when it is built. A healthy write hands the bytes to the operating system and should return almost at once, with the time on the wire passing afterwards (unmeasured, bench check 7). So the driver's work in a tick is bounded by one wait limit and a read that never waits.

The driver encodes frames and assembles lines. It keeps the unfinished line between reads, splits on the newline and parses.

Wall time is read in two places only: the core loop, once per tick, and the real port's wait. The guard, the driver and the fake port never read it. Every driver call that depends on time is handed the time by the core loop.

## The real port

The real port keeps the contract above and adds what a real device needs. It is built and tested (`src/serial_port.hpp`, `src/serial_port.cpp`, `src/tests/test_serial_port.cpp`: 16 PTY tests, 6,217 of 6,217 checks pass).

**What a read hands back.** The device is opened non-blocking, so the operating system's `read` answers in one of four ways:

| `read` answers | The port returns |
|---|---|
| A positive count | Those bytes. |
| Minus one, "try again" (`EAGAIN`) | An empty string: nothing arrived. |
| Minus one, any other error | An empty optional: the port failed. |
| Zero | An empty string: nothing arrived. |

Zero is the uncertain one. It can mean the device went away, and with some terminal settings it can mean the line is idle. The port treats it as nothing arrived because that is the mistake the rover can afford. If the device is really gone, the feedback lease faults within 190 ms. If zero were called a failure and the line were only idle, about every other tick would fault, the re-arm count would never reach 20, and the rover would never drive. What a read returns with the cable pulled is unmeasured (bench check 10). A `read` interrupted by a signal (`EINTR`) is retried immediately, and each call reads up to 512 bytes (more than the ~288 bytes that can arrive in one 25 ms tick at 115200 baud).

**How the port learns the device is gone.** Two signals: a read that fails with anything other than "try again", and a write that answers error. The core loop writes on every tick, so a missing device is found within one tick even while reads say nothing arrived. A write that answers written proves nothing about the board. Only feedback does, which is what the lease is for.

**Closed, and opening again.** After either signal the port closes the device and remembers that it is closed. The next read or write finds it closed and tries to open it. If the open fails, that call answers as a port failure and the port stays closed. If it succeeds, the port carries on. The driver's fault stays latched either way and clears only through the re-arm count.

The port starts closed. So a device that is missing at start-up is the same path as a device that went away. The constructor opens nothing and reports nothing.

**One way to open.** Every open runs the same steps: open the device, apply 115200 baud and raw mode, then use it. A freshly opened device may be back on its defaults, so the settings are applied every time. If applying them fails, the device is closed again and the call answers as a port failure. The speed is unconfirmed until bench check 8.

The device is opened so that a call never waits on it and so that it can never become the program's controlling terminal. Raw mode means eight data bits, no parity, no echo and no translation of line endings. The modem-control lines are ignored and hardware flow control is off.

**A write inside its limit.** If the operating system takes only part of a frame, the port keeps writing the rest until every byte is out or the 10 ms is up. An error on the way ends the write at once. A call that a signal interrupts is tried again inside the same limit. After the call returns nothing is resumed, by the port or by the driver. The port times the 10 ms on the steady clock, which only moves forward. Setting the Pi's date and time during a write does not change the wait. Remaining time is rounded up to whole milliseconds (`ceil`), so `poll` does not return early before the deadline expires. A write of zero bytes opens the port if closed and returns `written`.

**One owner.** The port owns the open device, so it cannot be copied or moved. A copy would hold the same device number. After one of them closed, the other could write into whatever the operating system opened next under that number. The driver holds a reference to the one port.

**Old bytes.** Whatever the board sent before an open, or half of a line, is the driver's to deal with. The port hands bytes over as they are, and an open discards nothing. The driver drops a line that does not parse, with no fault and no change to the re-arm count.

**Tests without a board.** The real port's tests use a pseudo-terminal pair in place of the board. That checks the port's own promises: bytes out are bytes in, a read never waits, nothing arrived is told apart from failed. It says nothing about the real board and its firmware. The bench checks do that. The list is under Tests.

## What the core loop sends

The guard gives the core loop one tick output every 25 ms. The core loop turns it into calls. The driver never decides how many.

| Tick output from the guard | Calls to the driver |
|---|---|
| Regular command | One `drive` |
| Repeat command | One `drive` with the same values again |
| Stop command | A burst of `stop` |
| Lapse | A burst of `stop` |
| Latched burst | A burst of `stop` |
| Latched stop | One `stop` |

A burst is three stops written back to back. A frame can be lost on the wire, and the stop is the one that has to arrive. The core loop holds the count.

## Timing

The core loop writes on every tick, 40 times a second, repeats included. The board has its own timeout and stops the wheels when no command arrives in time. The Pi does not need to know how long that timeout is. A write on every tick renews it, and silence from the Pi is the only thing the board has to detect.

The board sends feedback about 20 times a second, one message every 50 ms. The driver forgives two missed messages:

```
feedback lease = 3 × 50 ms + 15 ms of jitter = 165 ms
```

The lease is checked on a tick, so silence is noticed within 190 ms. The 15 ms is a guess until bench check 5.

## Feedback on a tick

The core loop calls `tick` first on every tick, before any write, and hands it the time. The driver checks the lease, then reads the port. The order matters. If a new line were recorded first, the gap would read as zero and a silence would never be seen.

1. The driver compares the tick's time with the time of the last good line. If the gap is 165 ms or more, the feedback is stale, and the driver raises the fault with the reason feedback silent.
2. It reads the port and splits what arrived into lines. A good line is a whole line that parses and carries the feedback fields.
3. If the read held at least one good line, the newest good one is handed back to the core loop, and the tick's time is kept as the time of the last good line.

Several lines can arrive in one read. It happens after a late tick, on the first read after the port opens, and when the operating system hands bytes over in clumps. The driver has one time per tick, so it cannot tell those lines apart in time. A read counts once toward Re-arm, however many good lines it holds. A pile of waiting lines says the board was talking earlier. It does not say the board is healthy now.

A read that ends in a line that does not parse still counts if an earlier line in it was good.

| When the tick starts, the feedback is | The read holds a good line | The read holds none |
|---|---|---|
| Fresh | The count goes up by one | Nothing changes |
| Stale | Fault. The count is 1 | Fault. The count is 0 |

A good line that arrives after the lease has lapsed is the first of a new run. With no good line, the time of the last good line stays as it was.

At power-on no line has arrived yet, so there is no gap to measure and the lease is not checked. The reason stays not armed yet, however long the board stays quiet. The first good line sets the count to 1 and starts the lease. If the board then goes quiet before the driver is armed, the reason becomes feedback silent, like any other real fault.

## Faults

The driver starts faulted. It becomes faulted again in four cases:

1. A write timed out.
2. The port answered with an error, for example because the cable came out.
3. No feedback has arrived for 165 ms.
4. A `drive` asked for a wheel speed at or above 2.0.

There is one faulted state. The driver keeps the reason with it: not armed yet, write timed out, port error, feedback silent, or bad speed. The reason is for the operator and the log. It changes nothing about how the fault is cleared.

The reason kept is the first one. A fault raised while the driver is already faulted does not replace it. The one exception is not armed yet: any other reason replaces it, so a cable that is out at power-on shows as port error. The call's answer still says what happened to that write.

While faulted the driver refuses a `drive` and writes nothing. A `stop` is always written. The core loop also stops passing drive requests and tells the operator the reason.

A fault latches. It clears only when the operator presses Re-arm, and Re-arm is accepted only when the count has reached 20. The count is the number of reads in a row that brought a good line on time, as the table under Feedback on a tick shows. On time means less than the 165 ms lease since the last good line. At one message every other tick, 20 takes about one second. A late line starts a new count at 1. Every fault restarts the count, whatever its reason, so Re-arm always waits for a full count after the last fault.

The same rule holds at power-on, so the first Re-arm is the arming step.

There is no give-up state. The driver keeps listening for as long as it takes. If the port itself disappears, the driver tries to reopen it while it is faulted.

Checking whether the wheels obey the commands is left out for now. Wheels ramp, slip and stall, so that rule needs a tolerance and a time window of its own.

## What the guard learns

The guard gets one input that says a fault happened outside it. It latches the same way it does after a lapse, so the next drive needs a new press with the stick centered. It does not learn what failed. This keeps the guard free of anything about motors or boards.

This input is `Guard::fault()`, described in `guard.md`.

## Predicted stop distances at 0.30 m/s

Distance is speed times the total blind time. Coast is taken as 100 ms.

| Failure | Blind time | Distance |
|---|---|---|
| The Wi-Fi drops | 300 ms lease + 25 ms tick + 5 ms write + 100 ms coast = 430 ms | 12.9 cm |
| Feedback goes silent while writes still work | 190 ms + 5 ms write + 100 ms coast = 295 ms | 8.9 cm |
| The Pi dies, or the line dies both ways | 3,000 ms board timeout + 100 ms coast = 3,100 ms | 93 cm |

The Wi-Fi drop is the number to measure in January. It is the failure met in the field.

The 5 ms for a write covers the first stop frame, which is the one that ends the blind time: about 2.2 ms by arithmetic. The whole burst of three takes about 6.5 ms.

The last row is the known weakness. While the Pi cannot write, the board's own timeout is the only thing that stops the wheels. The 3 s is from the published firmware source. A comment in the first version's code says it was shown on this rover. This rebuild has not measured it, so it counts as unmeasured until bench checks 2 and 3.

The model has been checked once: it predicted 8 cm at 0.18 m/s and 7 cm was measured on the stand.

## Tests

The driver takes its clock and its port from outside. Every test runs on made-up time with a fake port that records what was written and can be told to block, fail, go silent or take only part of a frame. A fake port that blocks answers timed out at once. It never waits. Unless a test says otherwise, the fake port delivers one feedback line per tick. A test that needs a healthy driver arms it first: 20 on-time messages, then Re-arm.

1. `test_healthy_command`: a drive on every tick for 10 s. The port holds 400 frames and there is no fault.
2. `test_healthy_stop_command`: drives and stops interleaved on every tick for 10 s. One frame per call and no fault.
3. `test_timeout`: healthy ticks, then a burst of three stops whose first write times out. One write is attempted and the fault is raised. The next tick still sends a stop. The same holds when the first write answers with an error.
4. `test_feedback_lease`: with the last message 164 ms old there is no fault. At 165 ms there is, whether or not a line arrives on that tick.
5. `test_latching`: a fault, then feedback returns on time. The driver stays faulted.
6. `test_re_arm`: after a fault a drive is refused and nothing is written. Re-arm is refused at 19 on-time messages and accepted at 20.
7. `test_re_arm_restart`: a late message during the count starts it again at 1. Re-arm is refused until 19 more have arrived on time.
8. `test_port_disappear`: the port answers every call with an error and the fault is raised at once. The port opens again, and Re-arm is accepted after 20 on-time messages.
9. `test_feedback_pieces`: a line split across two reads counts once, when its newline arrives. A line that does not parse, or that parses without the feedback fields, is skipped and does not renew the lease. Three good lines in one read count once toward Re-arm, and the newest is the one handed back. A read whose last line does not parse still renews the lease when an earlier line in it was good.
10. `test_startup`: before any feedback a drive is refused. Re-arm is refused before 20 on-time messages. With no feedback at all the reason stays not armed yet.
11. `test_stop_while_faulted`: a stop is written while the driver is faulted.
12. `test_speed_limit`: a speed just under 2.0 is written. A drive with a wheel speed of 2.0 or -2.0 on either side is refused, nothing is written and the fault is raised with the reason bad speed. The next stop is written. Re-arm is refused at 19 on-time messages after the fault and accepted at 20.
13. `test_partial_write`: the port takes half a frame and answers timed out. The fault is raised with the reason write timed out. The next write is a whole stop frame, not the rest of the old one.
14. `test_stop_error`: a stop answers with an error and the reason becomes port error. A second stop times out, and the reason stays port error.

Every test that raises a fault also checks its reason.

A test checks a frame by parsing it, not by its exact bytes, until bench check 8 confirms the format.

### The real port

These tests run on real time against a pseudo-terminal pair, with no board. The test holds one end and plays the board. The port opens the other end by its path. The test closes its own handle on the port's end, so the port is the only holder, as it is with the real device. If the test kept its handle, the terminal settings would survive a close and the tests of opening again would pass for the wrong reason.

The path handed to the port is a link the test makes in a temporary folder. Removing the link is the device going away. Pointing it at a new pair is the device coming back.

Opening is private to the port, so a good or a failed open shows through the first read or write.

The healthy line first:

1. `test_port_write`: a write answers written and the other end holds the same bytes.
2. `test_port_read`: bytes from the other end come back from one read, unchanged. Bytes are delivered once: the next read is empty.
3. `test_port_nothing_arrived`: a read on an idle line answers with an empty string and returns within 5 ms.
4. `test_port_raw`: the bytes hold a newline and a carriage return in both directions, and nothing is echoed back to the other end. This is the test that fails when raw mode is missing: without it the newline goes out as two bytes, a carriage return comes in as a newline, and the board would get its own feedback back.
5. `test_port_old_bytes`: the other end sends a whole line and half a line before the port's first call. The first read hands back all of it, unchanged. For this test only, the test keeps its own handle on the port's end until after that read.
6. `test_port_many_bytes`: the other end sends 1,000 bytes. Reads are repeated until one comes back empty. Together they hold the 1,000 bytes, in order, none lost and none twice.

Then the failures:

7. `test_port_starts_closed`: a port built with a path that does not exist is built without complaint. Its first read answers failed and its first write answers error, not timed out. Both again on the next call.
8. `test_port_not_a_terminal`: the path is an ordinary file. It opens, the settings cannot be applied, and the call answers as a failure. After 1,000 such calls the process holds no more open files than before. The port tries an open on every call while it is closed, 80 times a second, so a leak here would use up the process's open files while the rover sits faulted.
9. `test_port_write_timeout`: nobody reads the other end. The test writes frames until one answers timed out. That call takes at least 10 ms and returns well inside 100 ms. The test checks `is_open()` stays true, drains the other end, and confirms the next write answers written and arrives whole.
10. `test_port_write_error`: the other end is closed. The next write answers error.
11. `test_port_read_after_gone`: the other end is closed. A read never hands back bytes. It answers nothing arrived or failed, whichever the operating system gives, and the write on the same tick answers error. So the device being gone is always found within one tick.

Then opening again:

12. `test_port_opens_again_on_write`: after a write error the link points at a new pair. The next write answers written and arrives at the new other end, with the newline still one byte. The settings were applied again.
13. `test_port_opens_again_on_read`: the port is closed after a write error, the link points at a new pair, and the next call is a read. It answers nothing arrived. Bytes sent after that come back from the following read.
14. `test_port_stays_closed`: after a write error the link is removed. Every read answers failed and every write answers error, for 1,000 calls, with no more open files than before. Then the link is made again and the next call works.
15. `test_port_closes_on_destroy`: after the port is destroyed the process holds no more open files than before it was built.
16. `test_port_slow_reader`: the other end is nearly full. A frame is written while a helper drains the other end a few milliseconds later. The write answers written, and the other end holds every byte of the frame, in order, once.

### Driver with the real port (`test_driver.cpp`)

Three integration tests wire `Driver` directly to `SerialPort` over a pseudo-terminal pair (`src/tests/pty.cpp`):

1. `test_serial_port_happy`: sends 20 real JSON feedback lines, arms the driver, writes drive commands, and verifies exact frames arrive at the other end.
2. `test_serial_port_disconnect`: closes the other end to simulate a pulled cable, verifying the driver faults with `port error` and refuses further drives.
3. `test_serial_port_recovery`: repoints the symlink to a new pair after disconnect, sends 20 fresh feedback lines, re-arms, and resumes driving.

What a pseudo-terminal cannot show. On the Mac, a read after the other end closes answers zero, which the port reports as nothing arrived by design, so no read error could be produced there. What the Pi's read answers is unmeasured, here and with the real cable (bench check 10). On the Mac the pair takes about a kilobyte before a write stops; the Pi's number is unmeasured, which is why test 9 writes until the answer changes. On the Mac the other end cannot send while nobody holds the port's end, so bytes that arrive while the port is closed after a failure cannot be shown, and test 5 keeps a second handle open.

## Open

- Body velocity (forward speed in m/s, turn rate in rad/s) as the standard interface. It is added above the driver with the ROS 2 step and does not change the driver.
- The unit of a wheel speed on the wire.
- A cap on the length of an unfinished line.
- Whether `tick` should hand back every good line of a read. It hands back the newest for now. Settle it when the core loop or the recorder needs the older ones.
- The device's name after the cable is pulled and put back. Plan is to handle this on the Pi via `/dev/serial/by-id/...` or a udev symlink rather than inside `SerialPort`.

## Bench checks

1. Does the installed firmware reply to a motion command, or only stream feedback?
2. What is the board's timeout on the installed firmware, measured on the stand?
3. Is there a command that sets that timeout, and does it survive a power cycle?
4. Can the board take 40 commands a second without falling behind or dropping feedback?
5. How much do the gaps between feedback messages vary, on the stand and while driving?
6. What frame rate does the board take comfortably, and what is the most it takes before it falls behind?
7. What is the line's speed, and how long does a burst of three stops take on the wire? Arithmetic says about 6.5 ms.
8. Is the wire what the first version's code says? The line's speed, one JSON object per line, the drive command's fields, and the 14 feedback fields, each read off the installed firmware on the stand. Does any other kind of line arrive?
9. What does the board do with a broken line followed by a good one? Is the good one taken?
10. With the cable pulled while the port reads, what does `read` return? Zero, or an error, and which one?
11. How long does a failed open take with the cable out? The port tries one on every call while it is closed.
12. With the program running as a service, with no terminal of its own, and the cable pulled: does the program keep running?
