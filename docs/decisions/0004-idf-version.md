# 0004 ESP-IDF 5.5.5 for comparison, latest 5.5.x for the house
Date: 2026-12-29. Status: accepted.

The original uses v5.5.5. We build with it to compare library code byte for byte. Releases that heat a house use the latest 5.5.x, because
5.5.6 and 5.5.7 fix faults in areas we use (flash lock, I2C, HTTP server, PSRAM, RGB display).
Both builds run the same tests. Task watchdogs reset the device instead of only printing a warning.

## Addition (2026-12-30): 5.5.7 at least, never 5.5.6
- The house build takes **5.5.7**. **5.5.6 is not used:** its new flash lock can block all writing to the flash for good; repaired in 5.5.7.
- A build with another version is another program. These proofs count for the house only if they were also run with the house build: the recorded hardware sequences, start and pages in the emulator, memory figures, saving during an update, and "moving in and back" (F11):
  the original, built with 5.5.5, must read everything that ours has written, and ours must start under the original's boot loader.
- Files for the first upload come from the house build only, and the chip review checks which version they were built with.
- **The comparison build (5.5.5) is never flashed onto a real unit.** It keeps two faults that 5.5.7 repairs by itself, so there is no code of ours for them (sources of both versions compared, not run):
  - Restart: 5.5.5 resets the flash/PSRAM unit while the pixel DMA still reads from it, and the next start can hang. 5.5.7 stops the DMA first, for `esp_restart()`, crashes and the task watchdog alike.
  - I2C search: in 5.5.5 the rest of a failed transfer can make the next probe succeed falsely, so a touch controller that is not there may be chosen. 5.5.7 clears it before every probe.
- **Changes to ESP-IDF itself** are the exception: only a repair that Espressif has already published, taken over unchanged, as a patch file in our repository with the reason, its origin and the version that makes it superfluous. The build fails if it does not apply. Today one: `40da083517`, so that a power cut
  while a decimal setting is saved cannot lose the setting (CH max could then fall back to "no limit"). The proof "moving in and back" is run with it.
