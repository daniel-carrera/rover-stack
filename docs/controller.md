# The controller

Status: built and tested. The code is in `src/controller.hpp` and `src/controller.cpp`, and the tests are in `src/tests/test_controller.cpp`. The suite passes 4,112 of 4,112 checks across 8 tests. The parts around the controller (the core loop's timer and thread, the command slot, the request handler and the operator's page) are not in this repository yet.

## What it is for

The controller is the work of one tick. Each call to `step` reads the board, asks the guard what the rover may do, and writes the answer to the driver.

It is the only place where the guard and the driver meet. The guard never sees the motor board and the driver never sees the guard, so the controller carries a fault from one to the other.

The controller has no thread, no port and no clock of its own. The core loop will call `step` every 25 ms and hand it the time, so every test runs on made-up time.

It also turns stick values into wheel speeds (`mix_sticks`), because the guard speaks in sticks and the driver speaks in wheel speeds.

## What it is built with

| Given | Kept as | Notes |
|---|---|---|
| A guard | A reference | Not owned. It must outlive the controller. |
| A driver | A reference | Not owned. It must outlive the controller. |
| The mixing caps (`MixCaps`) | A copy | Checked when the controller is built. Bad caps throw `std::invalid_argument`. |

## One step

`step` takes three things:

| Input | Holds |
|---|---|
| `command` | The command waiting in the slot, or nothing |
| `rearm_requested` | True when the operator has asked to re-arm |
| `now` | The time, from the core loop's steady clock |

It does four things, always in this order:

1. **Read the board.** It calls `driver.tick(now)`, which checks the feedback lease and reads the port. If the driver is faulted afterwards, it calls `guard.fault()`.
2. **Re-arm if asked.** It calls `driver.rearm()`. The guard is not touched, so it stays latched.
3. **Tick the guard.** While the driver is healthy the command is passed in as it is. While the driver is faulted, only a stop is passed in. Any other command is withheld and the guard is ticked with nothing.
4. **Write.** The guard's output decides the calls to the driver:

| Tick output from the guard | Calls to the driver |
|---|---|
| Regular command | One `drive`, with the sticks mixed into wheel speeds |
| Repeat command | One `drive` with the same values again |
| Stop command | A burst of three `stop` |
| Lapse | A burst of three `stop` |
| Latched burst | A burst of three `stop` |
| Latched stop | One `stop` |

Every write is checked. Any answer other than frame written calls `guard.fault()`. A burst ends at the first write that times out or answers with an error, so the controller never keeps writing into a port that has just failed.

## What a step gives back

| Field | Holds |
|---|---|
| `guard_output` | What the guard decided this step |
| `feedback` | The newest good feedback line read this step, or nothing |
| `driver_fault` | The driver's fault reason at the end of the step, or nothing when it is healthy |
| `commanded_wheels` | The wheel speeds handed to `drive`. Set only on a regular or repeat command |
| `last_write_status` | The answer to the last write attempted |
| `writes_attempted` | 1 for a drive or a latched stop, 1 to 3 for a burst |
| `rearmed` | True when `driver.rearm()` answered true this step |

`commanded_wheels` is worked out before the write, so it is set even when the drive frame fails to go out.

## Why the order

The board is read first so that a fault found on this step is acted on in this step. A silent board and a valid drive command on the same step give a burst of stops, not a drive.

Re-arm comes before the guard's tick so that the step that clears the fault can already pass a command to the guard. The guard is still latched at that point, so the first drive after a re-arm has to be a new press with the stick centered.

The guard is ticked before any write. A drive whose write fails therefore still shows as a regular command in that step's result, with the failure in `last_write_status` and `driver_fault`. The guard latches for the next step.

## How a fault travels

The system has three states that last:

| Guard | Driver | The rover |
|---|---|---|
| Latched | Faulted | Stopped, not armed. This is power-on. |
| Latched | Healthy | Stopped, armed. Waiting for a new centered press. |
| Driving | Healthy | Driving. |

The fourth combination, a driving guard with a faulted driver, cannot last. The controller calls `guard.fault()` on the step that sees it.

- **The driver faults on its own** (the feedback goes silent, or a read fails). Step 1 finds it and latches the guard. The same step writes a burst of stops.
- **A drive write fails.** The driver faults inside `drive`. The controller latches the guard after the write, and the next step is a latched burst.
- **A stop always gets through.** A stop command is passed to the guard even while the driver is faulted, and the driver always writes a stop. A stop while faulted gives a stop command and a burst of three, not a latched stop.
- **A drive is withheld while the driver is faulted.** The guard never sees it, so it changes nothing in the guard.
- **Re-arm clears the driver only.** It is accepted after 20 on-time feedback reads, as `driver.md` describes. A request on a healthy driver answers true and changes nothing.

With a step every 25 ms, feedback that stops arriving is acted on at 175 ms: the lease is 165 ms, the step at 150 ms is still inside it, and the step at 175 ms is the first one past it.

## A burst that is cut short

The guard records a burst as sent when it decides to send it, before any frame is written. So a burst that ends early still counts.

When a stop command or a lapse starts a burst and the first write fails, the controller calls `guard.fault()`. The guard is already latched, so the call changes nothing and the burst time stays as it was. The following steps each write one stop, and the next full burst comes a lease later.

This is decided, not a gap. A stop still goes out on every step, 40 times a second, and nothing extra is kept to remember that a burst failed. The other choice, clearing the burst time on every fault, would turn every step into a burst while the driver stays faulted.

A failed drive write is different. The guard is driving when the write fails, so `guard.fault()` latches it and clears the burst time, and the next step is a latched burst.

## Sticks to wheel speeds

`mix_sticks(x, y, caps)` is a plain function. `y` is throttle, with +1 forward. `x` is turn, with +1 to the left (counter-clockwise).

| Step | Formula | Meaning |
|---|---|---|
| Linear | `y × max_speed` | The speed of the rover's centre, in m/s |
| Angular | `x × max_turn` | The turn rate, in rad/s |
| Faster wheel | `abs(linear) + abs(angular) × track / 2` | The speed the quicker wheel would need |
| Scale | `max_wheel ÷ faster` | Applied to linear and angular, only when the faster wheel is over `max_wheel` |
| Left, right | `linear ∓ angular × track / 2` | The two wheel speeds |

Each wheel sits half the track width from the centre, so a turn adds `angular × track / 2` to one wheel and takes it from the other.

The scale-down keeps the path. If one wheel were simply clipped at its limit, the ratio between the wheels would change and the rover would turn tighter than asked. Scaling both gives the same curve, slower.

With caps of 1.5 m/s, 1.0 rad/s, 1.8 m/s per wheel and a 2.0 m track:

| Sticks (x, y) | Left | Right | |
|---|---|---|---|
| (0, 1) | 1.5 | 1.5 | Full forward |
| (1, 0) | -1.0 | 1.0 | Spin left in place |
| (0.5, 0.2) | -0.2 | 0.8 | Under the cap |
| (0.6, 0.8) | 0.6 | 1.8 | The faster wheel lands on the cap |
| (1, 1) | 0.36 | 1.8 | Would be 2.5, so both are scaled by 0.72 |

### The caps

The caps are checked once, when the controller is built:

| Rule | Why |
|---|---|
| All four values are finite | A NaN or an infinity would reach the wire |
| `max_wheel` is above 0 and below the driver's limit of 2.0 | The driver refuses a wheel speed at or above 2.0 and faults |
| `max_speed` is at most `max_wheel` | Full forward alone must fit under the wheel cap |
| `track` is above 0 | |
| `max_speed` and `max_turn` are 0 or more | Zero is allowed: a rover that cannot turn, or cannot move |

Because the faster wheel is never above `max_wheel`, and `max_wheel` is below the driver's limit, the mixer cannot ask the driver for a bad speed.

## Tests

Every test runs on made-up time with a fake port, a guard lease of 300 ms and caps of 1.5, 1.0, 1.8 and 2.0. A step's result is compared field by field, and the frames written during the step are compared byte for byte. A test that needs a healthy driver arms it first: 20 on-time feedback reads, then a re-arm.

1. `test_startup_latched_unarmed`: the first step gives a latched burst of three stops with the reason not armed yet. A centered drive on the next step is withheld and gives a latched stop.
2. `test_arming_and_recovery`: after arming, a deflected new press is refused and a centered one drives. A drive write answers with an error: the reason is port error and the next step is a latched burst. Latched stops follow for a lease. After 20 on-time reads a re-arm is accepted, the old press is refused as spent, and a new centered press drives again.
3. `test_repeat_and_lapse`: after the last accepted command, steps with no command repeat the same wheel speeds and the same frame up to 275 ms. The step at 300 ms is a lapse with three stops. A drive on the lapsed press is then refused.
4. `test_explicit_stop`: a stop while driving gives a stop command and three stops. A second stop while latched gives three more. The stopped press is refused as spent and a new centered press drives with no re-arm. On a controller that was never armed, a stop still gives a stop command and three stops, and a drive is withheld.
5. `test_burst_stops_early_on_failed_write`: a stop whose first write times out attempts one write, not three, and the reason is write timed out. The next step is a latched stop, and the full burst comes a lease after the stop. A drive write that times out is followed by a latched burst, which is also cut to one write while the port is still failing.
6. `test_feedback_goes_silent_mid_drive`: drive commands keep arriving while the feedback is silent. The rover drives up to 150 ms and the step at 175 ms writes three stops with the reason feedback silent. With feedback back, a re-arm is refused at 19 reads and accepted at 20.
7. `test_mix_sticks`: twelve stick positions against wheel speeds worked out by hand, including the scale-down in both directions, a zero turn cap and a narrow track.
8. `test_mix_cap`: each rule on the caps, at its edge and past it, with NaN and infinity for every value.

## Not covered yet

- A burst cut short by a port error. Test 5 uses a timeout. The code treats the two the same way.
- A failed read at the controller level. The driver's own tests cover the read failing.
- A command and a re-arm request on the same step.

## Decided and not built

- The core loop: a 25 ms timer on the steady clock that takes the command from the slot and calls `step`.
- The command slot and its lock, the request handler, and the operator's page.

## Open

- **Who sets `rearm_requested`.** The operator's Re-arm has to reach `step`. No flag or slot for it is designed.
- **The guard is touched by two threads.** The handler calls `admit` while the core loop calls `step`, which calls `tick`. `admit` reads what `tick` writes. The slot has a lock in the design; the guard itself does not.
- **What the core loop does with the step result.** The fault reason is meant for the operator and the log. Nothing reads it yet.
