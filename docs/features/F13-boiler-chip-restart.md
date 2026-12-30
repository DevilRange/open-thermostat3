# F13 The boiler chip (STM32) that hangs until the power is cut
Source: a hint (2026-12-30): a creative way around the hang, "only if we cannot fix the underlying issue". Known complaint: K61 (`docs/research/known-bugs.md`). Facts: `specs/02-stm32-and-opentherm.md`.
**State of the cause: not proven.** One possible cause lies on our side of the wire and is repaired (part 1). The STM32's own program is not published, so a hang inside it can be neither found nor repaired by us; for that case there is a safety net (part 2).

## Part 1: keep the two control lines during light sleep. Build
- The original lets GPIO 44 (start mode of the STM32) and GPIO 13 (its reset) go in light sleep [read in the image and in ESP-IDF]. If the STM32 restarts in that moment, for example after a dip of the supply, it can land in its boot loader instead of its program, and only a power cut ends that.
  Whether this is what users see is unknown; it cannot be if the board has a pull-down on GPIO 44 (bench test B20).
- Ours keeps both levels in light sleep: start mode low, reset released, as it already does for the two data lines and the reset of the panel.
- The sequence of hardware calls then differs from the recording of the original in these two calls. The comparison names them as wanted.

- **Status:** built (2026-12-30), switch `StmLink::Corrections::control_lines_in_sleep`. The two calls are made wherever the data lines get theirs: twice at the start, for the boot loader and after an update, also a failed one (test in `stm_updater_test.cpp`). Run on the PC only.

## Part 2: restart pulse for the STM32. Build, both switches OFF until the bench test is passed
Numbers and reasons: `docs/design-decisions.md`, no. 60.
1. Two triggers, each with its own switch:
   - **Chip silent:** no frame 5 for 90 s, and at least 20 words sent in that time. Frames 2 and 3 do not count: the chip sends 3 unasked, also if only its OpenTherm part hangs. Each pass of the main loop adds at most 1 s, and the check comes after the reading.
   - **Boiler not heard:** no accepted answer from the boiler for 10 min, although the chip reports time-outs. The time runs only while its last report is at most 5 s old, and the pulse comes only in a pass with a report. This is also the case with a boiler that is off or unplugged; a pulse does no harm there.
2. Then one pulse with the calls at the end of an update: start mode low, 50 ms, reset low for 100 ms, released, 500 ms, UART set up again. **Nothing is ever written to the STM32, and its boot loader is never started.**
3. Again 10 min after the first and after the second pulse, then every hour, always counted from the pulse before; one count for both triggers. It goes back when the boiler has answered and the last pulse is an hour ago.
4. Counted from our start on, so a restart from the page helps as well.
5. Never while the STM32 is being updated, while our own firmware is being updated, or while our own sending stands still: then the silence is ours. The pulse takes both locks of decision 23 and is left out if it does not get them.
6. Shown: table in no. 60, part 4. "The boiler chip does not answer" only for the first trigger; the screen and the MQTT fields for the connection stay as they are.

**Switched on only if** bench tests 11.2 d, B21 and B22 show, without a boiler connected, that the pulse brings a running STM32 back 200 of 200 times, with the first word on the line within 4 s, and that the line never looks like a request for heat for longer than the boiler tolerates. If that fails, part 2 stays off.

- **Off = as the original.** Budget: 36 bytes of state, two comparisons per pass, no allocation.
- **Tests:** chip silent for 89 and 91 s; silent from the start; only frames 3; boiler off for a month; link back for one minute each time; frames that waited in the buffer during a block; back after the first, second and third pulse; never back for a month; during both updates; our loop blocked for 2 minutes; 49.7 days; together with B01, F05 and hot water.
- **Checked before building:** no. 60, with the case "no program".
- **Left out:** the way through the update mode (same pin, same pulse, no better cure, and a crash halfway leaves the chip in its boot loader); a restart at every start or every 30 days (part 2 covers it, and each pulse in a healthy system is a needless risk).
