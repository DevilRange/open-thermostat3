# F13 The boiler chip (STM32) that hangs until the power is cut
Source: a hint (2026-12-30): a creative way around the hang, "only if we cannot fix the underlying issue". Known complaint: K61 (`docs/research/known-bugs.md`). Facts: `specs/02-stm32-and-opentherm.md`.
The second chip can stop answering until its power is cut; its program is not published. One possible cause lies on our side of the wire and is repaired (part 1). For everything else there is a safety net (part 2).

## Part 1: keep the two control lines during light sleep. Build
- The original lets GPIO 44 (start mode of the STM32) and GPIO 13 (its reset) go in light sleep [read in the image and in ESP-IDF]. If the STM32 restarts in that moment, for example after a dip of the supply, it can land in its boot loader instead of its program, and only a power cut ends that.
  Whether this is what users see is unknown; it cannot be if the board has a pull-down on GPIO 44 (bench test B20).
- Ours keeps both levels in light sleep: start mode low, reset released, as it already does for the two data lines and the reset of the panel.
- At our start each of the two lines gets its level before it becomes an output, and the start mode comes first. So there is no short low level on the reset, and the start mode is low whenever a reset ends. The original makes them outputs first.
- The sequence of hardware calls then differs from the recording of the original in these calls. The comparison names them as wanted.

- **Status:** built (2026-12-30), switch `StmLink::Corrections::control_lines_in_sleep`. The two calls are made wherever the data lines get theirs: twice at the start, for the boot loader and after an update, also a failed one (test in `stm_updater_test.cpp`). Run on the PC only.

## Part 2: restart pulse for the STM32. ON for a silent chip
Numbers and reasons: `docs/design-decisions.md`, no. 60.
1. Two triggers, each with its own switch (`Variant::chip_restart`):
   - **Chip silent, ON:** no frame 5 for 90 s, and at least 20 words sent in that time. Frames 2 and 3 do not count: the chip sends 3 unasked, also if only its OpenTherm part hangs. Each pass of the main loop adds at most 1 s, and the check comes after the reading.
   - **Boiler not heard, OFF:** no accepted answer from the boiler for 10 min, although the chip reports time-outs. The time runs only while its last report is at most 5 s old, and the pulse comes only in a pass with a report. This is also the case with a boiler that is off or unplugged, and nobody has shown that a pulse helps then. So it stays off.
2. Then one pulse with the calls at the end of an update: start mode low, 50 ms, reset low for 100 ms, released, 500 ms, UART set up again. **Nothing is ever written to the STM32, and its boot loader is never started.**
3. Again, counted from the pulse before, whichever trigger it had:
   - chip silent: always after 10 min, so that a chip that stops again and again is not silent for an hour each time;
   - boiler not heard: after 10 min twice, then every hour. One count for both triggers; it goes back when the boiler has answered and the last pulse is an hour ago.
4. Counted from our start on, so a restart from the page helps as well.
5. Never while the STM32 is being updated, while our own firmware is being updated, or while our own sending stands still: then the silence is ours. The pulse takes both locks of decision 23 and is left out if it does not get them.
6. Shown on the page System, card OpenTherm, in the row "Co-processor": that it does not answer, and how often it was restarted since our start (texts: no. 60, part 4). JSON: `chipSilent`, `chipRestarts`, `chipRestartedAgo` in `/system-status` and `/system-data`. One log line per pulse. The screen, the connection states and the MQTT fields stay as they are.

**Why it is on by default, before any bench test:**
- A chip that is silent has nothing to lose: without a pulse the boiler gets no word until somebody cuts the power, and it may take the silent line for a request for heat.
- The same calls end every update of that chip, so they are no new way to treat it.
- While the chip is in reset nobody drives the line, so it is not at the idle level. The chip sends its first word about 3 s after the pulse began, and no boiler may take the idle level for a request before 5 s.
- A healthy chip answers every word or reports its time-out within about 1 s. Against that stand 90 s and 20 words, so there is no pulse without need.

Bench tests B21 and B22 are still worth doing, but they no longer hold it up. Not yet run on a real thermostat: the pulse for a chip that is silent.

- **Off = as the original.** Budget: 36 bytes of state, two comparisons per pass. A pulse gives the driver of the UART back and takes a new one; after 200 pulses no memory is missing (`tests/device/emulator_pulses.py`).
- **Tests:** chip silent for 89 and 91 s; silent from the start; only frames 3; a chip that stops again 2, 30 and 60 min after each start; one that answers again only after its reset; healthy for 60 days; boiler off for a month; link back for one minute each time; more unasked frames than the buffer holds; during both updates; our task or our loop stands still; together with F05 and hot water.
- **Checked before building:** no. 60, with the case "no program".
- **Left out:** the way through the update mode (same pin, same pulse, no better cure, and a crash halfway leaves the chip in its boot loader); a restart at every start or every 30 days (part 2 covers it, and each pulse in a healthy system is a needless risk).
