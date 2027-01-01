# What was tested, and where

One thermostat with an Immergas combi boiler, since 30 December 2026. It had the original 3.0.0 with the PID floor patch before. Version 0.9.0 ran on it for two days, 1.1.0 for an evening, 1.1.1 since 1 January 2027, 22:31. 1.0.0 has not run on a real thermostat.

## Seen on the real thermostat, with 0.9.0

- the backup, and two installations, from a computer with Ubuntu 26.04
- the return to the original by itself, after the power was cut during the trial
- a trial that passed, 72 seconds after the start, with the Wi-Fi of the original
- screen, touch and web page, and values from a Bluetooth thermometer
- 24 hours in a row, a night among them, without a restart or a fault
- one heating of 15 minutes with PID and a PID floor: on below the target, off above it, with a hot water run in between, without a fault or a restart

## Seen on the real thermostat, with 1.1.0 and 1.1.1

- updates by a file on the page, from 0.9.0 to 1.1.0 with a test version between them, and to 1.1.1: each confirmed after about a minute, all settings the same afterwards
- two restarts from the page
- Home Assistant: the built-in sensor has a value beside a Bluetooth one, values that the boiler never sent are unknown, the entities that are gone have disappeared
- what the second chip reports on the System page

It has not heated with them yet, and the second chip has always answered, so the restart of 1.1.1 has not been needed.

## Seen only in an emulator or on a computer

- the heating control, compared with recorded behaviour of the original and run in simulated houses
- the corrections in [differences.md](differences.md), among them the boiler link after 49.7 days
- burner protection, in simulated houses
- the built-in sensor taking over from a lost room sensor, and the heating curve without the outside sensor of the boiler, for weeks in simulated houses
- the PID with Kp 20, Ki 0.005 and a floor of 25 °C, in 270 simulated homes; that only a thermostat that has never heated, or is reset, gets them
- the connection state in Home Assistant when the boiler is lost
- the buttons on the wall screen that ask before they erase
- switching and going back with the settings of the original, and its own program started on them afterwards
- the return of the old version when an update from a file fails
- Home Assistant 2026.12 with the firmware in the emulator
- the web page in Chrome, Firefox and WebKit on Linux

## Not tried yet

- a longer run, a winter
- a room sensor that fails while the thermostat heats, with and without the built-in one taking over
- a boiler that switches itself off because the water is too hot, and a pause of burner protection
- "Go back" on the page, restoring the backup by cable, and the button "Boot"
- Hybrid, heating curve and cooling with a real boiler, and any other boiler
- the restart of the second chip when it stops answering: tried with a simulated chip and in the emulator. The same steps end every update of that chip
- a reset, or a new thermostat, with the new start values of the PID, and a heating with them
- the erase buttons on the wall screen with a real finger
- the installation tool on Windows and macOS
