# Coding standard
Requested on 2026-12-29: clear, clean code and no acceptable risk of memory leaks. Binding for all our code. What can be checked by a
machine is checked by `tools/check/check.sh`; the rest is checked in review.

## Memory
1. **`core/` never allocates.** Fixed-size `std::array`, views as `std::span`. So it cannot leak or fragment. The gate proves it on the built library.
2. **`firmware/` reserves its own memory at build time:** tasks, queues, locks and buffers use the static FreeRTOS variants. The only exception:
   tasks that end take their stacks from the heap and give them back, as in the original: three of the start, 17 KB, and the update, 12 KB, which lives
   only while it has something to do. What the last one is for is refused if there is no memory. `rules.py` knows their names.
3. **No `new`, `delete`, `malloc` or `free` in our code.** Libraries do allocate (Wi-Fi, web server, MQTT, TLS, LVGL). Anything they hand us is
   owned from the first line by a type that releases it (`std::unique_ptr` with the right deleter, or a small class). No early return can skip it.
4. **Every buffer travels with its length.** No unchecked C string functions. Input longer than expected is refused, never cut silently.
5. **No recursion, no variable-length arrays,** stack frame at most 512 bytes in `core/`.
6. Everything with a size limit states the limit and what happens at it: queues, lists of sensors, message lengths, connections.

## Clarity
1. One module per spec area, one job per function: at most 60 lines, cognitive complexity 15, 6 parameters. Files at most 400 lines.
2. Names say what a thing is, with the unit: `flow_setpoint_c`, `timeout_ms`. No abbreviations that are not in the spec.
3. No unnamed numbers. A constant from the original names its spec section.
4. Comments say why, not what. No commented-out code, no "TODO": open work belongs in an issue.
   A place of `firmware/` that does nothing yet, or hands over only a part, has a mark above it: `// EMPTY(B89): what is missing`, with the
   numbers of the bugs that stay open by it; `EMPTY(on purpose): reason` if nothing is right. `empty_places.py` lists the marks.
5. No mutable globals. State lives in an object that is passed in. `const` by default, `enum class`, no macros.
6. No copy and paste: a second use becomes a function. No code "for later".
7. Errors are return values and must be looked at (`[[nodiscard]]`).

## Correctness on this device
1. `float` in control code, evaluation order as in the spec, `std::fma` only where the spec says so. The build forbids the compiler to fuse by itself.
2. All timing goes through `ot3/elapsed.h`, which is correct when the counter wraps. `rules` refuses a bare `now_ms - stamp_ms`. A stamp from another task or a later reading of the clock can be ahead of
   `now_ms`: `stamp_age_ms()`.
3. "No value" is `std::optional` or NaN as the spec says, never 0. A field that `core/` is given has no default if that would look like a real value. If other fields of the struct have one, it is a `Required<T>`
   (`core/include/ot3/required.h`): no compiler takes the struct without it. A struct in which no field has a default is filled in one expression with named fields.
4. Data shared between tasks has one owner task; others send messages. Locks only where that is impossible, with a time limit.
5. Everything from outside (UART, BLE, network, stored settings) is untrusted: a parser for it lives in `core/` and has a fuzz target in `tests/fuzz/`.

## The gate
| Step | Checks |
|---|---|
| format, rules | layout; the project rules above that compilers do not know |
| web | the web page: syntax, its own rules, packed size below 130 KB, unit tests (needs node) |
| gcc, clang | two compilers, warnings are errors; unit tests with address, leak, undefined-behaviour and NaN-conversion checks |
| esp32 | `core/` compiles with the compiler and the types of the device; left out if `.toolchain/esp` is missing |
| noheap | the library of `core/` refers to no allocation function, nor to the standard conversions of float and double, which take 155 KB of flash |
| tidy, cppcheck | static analysis: use after move, recursion, globals, unnamed numbers, complexity, dead conditions |
| fuzz | random input into every parser, 15 s each; 1 hour each before a release. A target that never gets to what it counts fails |
| coverage | 100 % of lines and 95 % of branches of `core/` run in unit tests |

`tools/check/selftest.py` plants 35 faults and expects each to be caught. Run it after any change to the gate.
An exception (`NOLINT(check): reason`) is agreed in review and listed below.

## Exceptions
| Date | What | Where | Reason |
|---|---|---|---|
| 2026-12-29 | clang's check `-fsanitize=function` is off | only LVGL's own files (`tests/screen/CMakeLists.txt`); all other checks stay on for them, and our code keeps this one | LVGL calls its drawing masks through a general function type, which the check reports |
| 2026-12-29 | a file of ours that consists of macros | `third_party/lvgl_config/lv_conf.h` | LVGL takes its settings only as macros; under `firmware/` the rule against macros stays without exception |
| 2026-12-30 | clang-tidy's `cppcoreguidelines-pro-type-vararg` is off for one call | `fcntl()` in `firmware/components/board/src/console_port.cpp` | it switches the console's input to "do not wait"; it exists only with a variable list of arguments, and ESP-IDF has no other public function for it |
| 2026-12-30 | cppcheck's `noExplicitConstructor` and clang-tidy's `cppcoreguidelines-explicit-constructor` (`misc-explicit-constructor`) are off for two functions | constructor and conversion of `Required<T>` in `core/include/ot3/required.h` | the field is given and read like the plain value; so its readers stay as they are |

## On the device
A PC cannot check the ESP32 build with its libraries, so this is measured, not proven:
- the largest free block and the lowest free heap are recorded all the time and shown on the diagnostics page;
- 1,000 cycles each of: web page load, WebSocket connect, MQTT and Wi-Fi reconnect, settings saved. Free heap must return to its starting value;
- 7 days of operation: no downward trend after the first hour; stack reserve of every task at least 25 %, measured by the emulator (`emulated_watch.cpp`), never by the task itself: `uxTaskGetStackHighWaterMark` takes internal RAM, which is full, and so does `exchange()` of an `atomic<bool>` (use `board::take()`);
- low memory must end in a controlled restart with heating defined by the safety requirements, never in undefined behaviour.

## Review
Nobody accepts their own code. Someone else reviews it against the spec and this file before it is merged.
