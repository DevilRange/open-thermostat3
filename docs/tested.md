# What was tested, and where

One thermostat with an Immergas combi boiler, since 30 December 2026. It had the original 3.0.0 with the PID floor patch before. The version tried on it was 0.9.0.

## Seen on the real thermostat

- the backup, and two installations, from a computer with Ubuntu 26.04
- the return to the original by itself, after the power was cut during the trial
- a trial that passed, 72 seconds after the start, with the Wi-Fi of the original
- screen, touch and web page, and values from a Bluetooth thermometer
- one heating of 15 minutes with PID and a PID floor: on below the target, off above it, with a hot water run in between, without a fault or a restart

## Seen only in an emulator or on a computer

- the heating control, compared with recorded behaviour of the original and run in simulated houses
- the corrections in [differences.md](differences.md), among them the boiler link after 49.7 days
- burner protection, in simulated houses
- switching and going back with the settings of the original, and its own program started on them afterwards
- an update from a file, and the return of the old version when the new one fails
- Home Assistant 2026.12 with the firmware in the emulator
- the web page in Chrome, Firefox and WebKit on Linux

## Not tried yet

- a night, a long run, a winter
- a boiler that switches itself off because the water is too hot, and a pause of burner protection
- "Go back" on the page, restoring the backup by cable, and the button "Boot"
- an update from a file on the real thermostat
- Hybrid, heating curve and cooling with a real boiler, and any other boiler
- the installation tool on Windows and macOS
