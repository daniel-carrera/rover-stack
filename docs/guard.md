# The guard

Status: built and tested. The code is in `src/guard.hpp` and `src/guard.cpp`, and the tests are in `src/tests/test_guard.cpp`. The suite passes 3,084 of 3,084 checks across 13 tests. The parts around the guard (the request handler, the core loop and the operator's page) are not in this repository yet.

## What it is for

The operator drives by holding a control on a web page. While it is held, the page posts a command every 50 ms.

The guard decides, for every command, whether the rover may move. It also stops the rover when commands stop arriving or when an external fault happens.

The guard has no thread, no port and no clock of its own. Every call is handed the time (except `fault`, which takes no time), so every test runs on made-up time.

The guard knows nothing about the motor board or the serial line. It gives the core loop one output per tick, and the core loop turns that output into calls to the driver. The mapping is in `driver.md`.

## Words

| Word | Meaning |
|---|---|
| Press | One hold of the drive control, from press to release. The page gives each press an id. The guard compares ids for equality and checks the length of a drive's id. |
| Lease | How long the last accepted command stays valid. It is 300 ms. |
| Latched | Stopped, and staying stopped until a new press starts with the stick centered. |
| Spent | The last press that ended via stop, lapse, or external fault. A drive command with its id is refused as spent. |

## The command

| Field | Holds |
|---|---|
| `x`, `y` | The two stick values, each from -1 to 1 |
| `press_id` | The id of the press, or nothing. On a drive it must be 1 to 64 bytes long |
| `is_stop` | True for an explicit stop |
| `sender_start` | A number the page sets once when it loads, higher on each load |
| `sender_counter` | A number the page raises by one on every post |

## The three calls

| Call | Takes | Gives | Changes the guard |
|---|---|---|---|
| `admit` | A command and the time | A verdict | No |
| `tick` | A command or nothing, and the time | One tick output | Yes |
| `fault` | Nothing | Nothing | Yes (when driving) |

The request handler calls `admit` so it can answer the page at once. If the verdict is accepted, it leaves the command in a slot for the core loop.

Every 25 ms the core loop takes whatever is in the slot, which may be nothing, and calls `tick`. `tick` runs `admit` again with its own time, because the lease can run out between the two calls.

When a fault happens outside the guard (for example, in the driver), the core loop calls `fault`. If the guard is driving, `fault` records the live press in the spent slot, latches the guard, zeroes the current command, clears `press_id`, and clears the burst timestamp so the next `tick` immediately emits a `latched_burst`. If the guard is already latched, `fault` is a no-op: it leaves the spent slot and burst cadence unchanged.

## What `admit` checks

The checks run in this order. The first one that fails is the verdict.

| # | Check | Verdict when it fails |
|---|---|---|
| 1 | Is it a stop? Then it is accepted here, in every state, whatever its press id, sticks and numbers. | |
| 2 | Is there a press id from 1 to 64 bytes long, and is each stick a finite number from -1 to 1? | Refused, range |
| 3 | Is the start number higher than the last accepted drive's, or equal with a higher counter? | Refused, out of order |
| 4 | If the command is from the live press, is the last accepted command less than a lease old? | Refused, stale |
| 5 | Does the press id match the single spent-press slot? | Refused, spent press |
| 6 | If the command is from a new press (different from the live press, including while latched), are both sticks within 0.1 of zero? | Refused, not centered |
| 7 | Otherwise | Accepted |

A stop is obeyed with any press id or with none. Its id is not checked for length, and it may be empty.

The stick values on a stop never reach the output. Ending the press sets them to zero and clears `press_id` to empty.

Check 4 compares the command's press id with the live one. The guard starts with no live press, and ending a press leaves none. A drive is then from a new press, so it cannot be stale.

Check 6 applies to every new press, whether waking from latch or taking over from a live press.

A lease that is exactly 300 ms old has run out. The comparison is "at or over".

## What `tick` does

When the command is accepted:

- The time of the last accepted command is set to now.
- A drive becomes the current command. The guard is no longer latched, and it keeps the command's start number and counter for the order check. A new press taking over from a live press does not overwrite the spent-press slot; the counter already refuses older posts from the previous press.
- A stop ends the press (`end_press`). If the guard was driving, the live press id goes into the spent-press slot. The sticks go to zero, `press_id` is cleared (the guard keeps nothing from a stop's own id), the guard latches, and the burst time is set to now. A stop that arrives while already latched does not change the spent-press slot.

When nothing is waiting, or the waiting command is refused, the guard's state decides:

| State | Condition | Tick output | What changes |
|---|---|---|---|
| Driving | The last accepted command is less than a lease old | Repeat command | Nothing |
| Driving | It is a lease old or more | Lapse | The press ends, as for a stop |
| Latched | No burst has been sent yet, or a lease has passed since the last one | Latched burst | The burst time is set to now |
| Latched | Otherwise | Latched stop | Nothing |

A refused command changes nothing in the guard.

A tick output is the current command and one of six kinds: regular command, repeat command, stop command, lapse, latched burst or latched stop. For the last four the command has zero sticks, no `press_id`, and is marked as a stop.

The guard starts latched with no live press. The first tick gives a latched burst, and the first drive has to arrive with the stick centered.

## Timing

The lease is given to the guard when it is built. The tests use 300 ms, posts every 50 ms and a tick every 25 ms.

- Four missing posts in a row survive. Five trip the lease.
- After the last command at time t, the lapse comes on the first tick at or past t + 300 ms. The latched burst repeats at t + 600 ms.

The time handed to the guard must never run backwards. The core loop reads the steady clock, and the tests only move time forwards. A negative difference would read as a fresh lease.

## Why the press id and the counter

After a lapse, stop, or external fault, late posts from the ended press can still arrive. They can start centered and then deflect, which would pass the centered check and drive the rover. The ended press is stored in the single spent-press slot, so every one of them is refused without keeping an unbounded set of old ids.

Two posts from one press can also arrive in the wrong order. The counter refuses the older one. The start number does the same for a late post from before the page was reloaded, and for an older press after a newer press takes over.

## Tests

Every test runs on made-up time with a lease of 300 ms.

1. `test_healthy_command`: a command every 50 ms for 10 s. There is never a stop.
2. `test_silence`: the last command at t. The lapse comes on the first tick at or past t + 300 ms, every tick after it gives a latched stop, and the latched burst comes at t + 600 ms.
3. `test_loss_tolerance`: four missing posts in a row survive and five trip the lease.
4. `test_late_command`: a command that arrives 300 ms or more after the last accepted one is refused as stale, and the guard stays stopped.
5. `test_handler_tick_race`: a command is admitted just inside the lease and reaches the tick after the lease has run out. The tick finds the lapse and does not send it.
6. `test_reset_after_lapse`: after a lapse, a centered command on a new press is accepted and a deflected one is refused.
7. `test_the_hole`: after a lapse, late posts from the old press that start centered and then deflect do not drive. A deflected new press over a live press is refused as not centered; a centered new press takes over cleanly, and late posts from the previous press are refused as out of order.
8. `test_range`: a stick that is not a number, is infinite or is outside -1 to 1 is refused, and so is a drive with an empty press id. A stop with an empty press id is accepted, while driving and at startup.
9. `test_empty_id`: a stop with no press id is accepted at startup and while driving, and a stop with an empty press id is accepted while latched. After a stop with no id, a centered drive on a new press is accepted. Once a stop with no id has ended that press, a drive from it is refused as spent.
10. `test_explicit_stop`: a stop is accepted at startup, while driving and while latched, and from a press that is already spent. A stop while latched does not overwrite the spent-press slot.
11. `test_swapped_posts`: two posts from one press arrive swapped, and the older one is refused as out of order.
12. `test_press_id_length`: a drive with a press id of 0 or 65 bytes is refused as out of range, and one of 1 or 64 bytes is accepted. A stop is accepted with an id of 0 or 65 bytes.
13. `test_external_fault`: `fault()` at startup is a no-op; `fault()` while driving latches immediately, marks the live press spent, rejects deflected new presses, emits a `latched_burst` on the next tick followed by `latched_stop` ticks until the lease repeats, is idempotent while already latched, and recovers cleanly on a new centered press.

## Known gaps

None at the moment.

## Decided and not built

- The request handler, the slot and its lock, the core loop, and a page that sends the start number and the counter.

## Open

- Whether a press id is measured in bytes or in characters. Today it is bytes. The two are the same number unless an id holds characters outside ASCII, so this waits for the format of the page's ids.
