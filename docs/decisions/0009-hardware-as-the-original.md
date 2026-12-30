# 0009 Hardware is driven exactly as the original does it
Date: 2026-12-29. The original works on this board, so its handling of the hardware is the proven reference.

- For everything that touches hardware we use the original's sequence, parameters and timing: start order, pins, display set-up and buffers, touch, I2C, UART to the STM32
  with its reset and boot pins, Bluetooth and Wi-Fi settings, brightness, light sleep, watchdogs, task priorities, cores and stack sizes, flash layout, build options.
- **Proof on the PC:** a trace of the original's hardware calls (which call, which values, which order, which waiting times) is recorded in the emulator for start, normal
  operation, faults and restart. Our firmware produces the same kind of trace with simulated drivers, and the two are compared.
- A difference needs a reason: a confirmed bug (then the side-effect checks of decision 0006 apply), or something the emulator cannot show.
- "Better" hardware handling (for example another display buffer) is not built on suspicion. It is an option for the device tests if the original's way shows a problem.
- `docs/bench-tests.md` keeps only what neither the original's code nor a trace can answer.
- **Named difference, flash mode (2026-12-30):** the original sets its flash driver to quad reading, ours stays with dual. Dual works with every boot loader and every flash chip, and the unit keeps the vendor's boot loader, which sets the
  program's own reading to quad for both. What is left is a longer reading of settings, by less than 0.5 ms per 16 KB. Evidence: `docs/research/build-recipe.md`, "All options".
- **Named difference, start of the radio (2026-12-30):** the task `OT Init` sets up the link to the boiler first and starts the Bluetooth radio after it; the original does it the other way round. Reason: the start of the
  radio is a library call without a time limit. If it never returned, the boiler would get no word, again after every restart by the watchdog; heating must not depend on the radio. For the same reason the
  task lowers its priority from 22 to 1 before it starts the radio: it shares core 1 with the task `OT` (priority 3), and ESP-IDF's start has loops that wait without a pause. No switch as in decision 0005: that is for `core/`.
  Order and values are checked by `tests/device/cases/start_order_test.cpp`; the time to the first word on the real unit is bench test B46.
- **Named difference, first word to the STM32 (2026-12-30):** it goes out 500 ms after `StmLink::start()` has released the reset of the STM32 (GPIO 13), so the STM32 has been out of reset at least that long, however long the parts
  before it take. The original writes nothing before its UART is set up either, but its first word then goes out with the next pass of its task `OT`: between almost 0 and 500 ms after the release, depending on
  how long Wi-Fi takes to start (3.0.0 run in the emulator with a late UART, 2026-12-30). Ours did not wait for the UART: in a log of the emulator, without Wi-Fi, 350 ms were left, and with a network start above 500 ms the word would have been
  lost. With the radio's start behind the link `OT` starts earlier, which made that likelier. Ours now waits never shorter than the original, at most 500 ms longer.
  If the network's start hangs, the task watchdog restarts the unit after 30 s, because it watches the main task; `OT` is not watched and sleeps while it waits. Test: `start_order_test.cpp`, network starts of 0 to 3,000 ms.
