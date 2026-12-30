# F01 Fall back to the built-in temperature sensor
Requested on 2026-12-29. New feature: the original does not have it.

## Purpose
If the selected room temperature source (Bluetooth or any other) stops working, use the thermostat's own sensor. Can be switched on and off.

## Behaviour
1. Setting `sensorFallback`, on/off, **default off**. Off means exactly the original's behaviour. No effect if the built-in sensor is already the source.
2. **Switch over** at the moment the selected source has failed by spec 01, 8.4 (same time limits and checks as without this feature), instead of
   entering the sensor-failure state. No second set of time limits.
3. **Switch back** when the selected source has delivered valid values for 5 minutes, so a weak radio link does not make it flip.
   If the built-in sensor fails before that, a good selected source is used at once.
4. **Both failed:** the sensor-failure behaviour of spec 01, 8.4 (`heatOnSensorFail`, `sensorFailureSp`, as in the original without a time limit).
   The first good value of either sensor ends it at once.
5. **Correction.** The built-in sensor sits in a warm case: users report 0.8 to 2 K too high, more with the display on (V01#2, V02#5; plausible, not
   measured by us), and the other sensor may be in another room. Uncorrected, the house would be kept too cold. So while both work, the thermostat
   learns the slow average difference and applies it during fallback:
   - learned only while both values are valid, over hours, stored at most once a day. Each single value counts for +/-3 K at most, so that a wrong one weighs no more than its time;
   - during a fallback a known difference stays as it is: a sensor that is not back yet may say anything. Only as long as nothing is known, its values count too (see "Repaired", 1);
   - before enough is learned, the existing manual offset `intSensorOffset` applies.
6. **No jump in the control.** The temperature filter continues from its last value, and the PID integral is kept. Open-window detection and learning in
   Hybrid pause around the switch, because a change of sensor is not a change of the room.
7. **Visible.** Screen, web page, API and MQTT show the source in use, that it is a fallback, and since when. Home Assistant gets a problem sensor.
8. The built-in sensor is therefore read all the time, also when it is not selected, and passes the same plausibility checks.

## Built in the core (2026-12-29)
`SensorFallback` (when to switch, how long already) and `SensorDifference` (no. 5), used by the settings pass; `difference_store.h` keeps the difference in the flash storage. `Orders::room_fallback` and `room_sensor_changes` tell the others.

| Rule | Value | Reason |
|---|---|---|
| Difference known | after 6 h in which both values were good | no. 5 says "over hours" |
| Average | one observation a minute, over 24 h; more than 3 K counts as 3 K | screen on or off and day and night weigh the same; a wrong value does not outweigh hours of good ones |
| Stored | when known, then every 24 h at the earliest, and only after a change of 0.1 K or a refused write | one write a day at most |
| Another source, or another Bluetooth address | starts from nothing; a running fallback ends | the difference belongs to one pair of sensors |
| Entry | `roomSensDiff` in `ot-thermostat`, 22 bytes: source, address, difference | not a setting. With another address it does not count, so nobody has to delete it |

- **Not as in no. 5:** with the *external* sensor as the source, `intSensorOffset` is the offset of that sensor (05b, 5). It says nothing about the built-in one, so 0 is used then.
- Another source chosen during a fallback ends it; the new source is used from its first good value on, not after 5 minutes.
- **In the firmware** (2026-12-30): the setting, the address of the sensor, `restore_difference()` before the first settings pass and `store_difference()` in every pass, both only if the storage is open.
- A reset of the settings means "as new", so it erases `roomSensDiff` too (`our_entries.cpp`).
- **In Hybrid:** no window detection for 5 minutes after a change of `room_sensor_changes`, and a running window pause ends (B71). The control pass hands the number on in every request.
- **In Hybrid, learning** (switch `learning_waits_after_new_sensor`): for the same 5 minutes nothing is learned from the night or from a burn, and the reach assist waits (afterwards its 20 minutes start anew). The 3 hours that the night waits after a new target would fit the house better, but a sensor that fails every few hours would then end the learning; and no. 5 keeps the jump small. The integral of the trim goes on, like that of the PID: control has to follow the sensor in use.
- **Early start of the schedule** (spec 03b, 4.6): if the built-in sensor takes over or gives back during an early start, the warm-up rate learns nothing from it; the early start itself goes on. It learns again from the
  next one, also from one that the built-in sensor measures from beginning to end. `Surroundings::on_fallback` tells it. Without a fallback nothing changes: another source chosen by hand counts as in the original.
- **The difference becomes known in the middle of a fallback** (a new thermometer with such a weak radio that it is never back for 5 minutes): the room value moves at once by up to 3 K, more with a manual offset. That counts as a
  change of the sensor, once (`FallbackState::is_corrected`, `room_sensor_changes`): Hybrid takes it for no open window, goes on heating and learns nothing for 5 minutes, and an early start under way teaches nothing. A known difference
  that goes on changing does not count.
- **Limit:** while the sensor changes more often than every 5 minutes, Hybrid learns nothing. It goes on 5 minutes after the last change, and what was learned stays. The notice of no. 7 shows it, because the built-in sensor stands in for at least 5 minutes each time.

## Shown (no. 7), 2026-12-30
- **Setting** `sensorFallback`, bool, default false, missing key = false: in `/config-state`, `/save-config`, MQTT `config` and the backup, like `openWindowEn`.
- **State** `roomFallbackMin`, whole minutes so far, only present during a fallback, so that all other answers stay as the original's: in `/system-status`, which Home and Room sensor read again and again. Not in the WebSocket: the page keeps what a message leaves out, so the notice would never go away. `sensorState` goes on describing the chosen sensor.
- **Page Room sensor:** switch below the source, hidden for the built-in sensor. Label "Use the built-in sensor if this one fails". Help: "The thermostat's own sensor takes over until the chosen one has worked again for 5 minutes. Default: off. Off: a failed sensor is handled as set below under “Sensor failure”."
- **Notice** on Home and Room sensor, warning, during a fallback: "The room sensor has failed. The built-in sensor has stood in for 14 min." (in the first minute "The built-in sensor has just taken over.", later "1 h 35 min"). Without `roomFallbackMin` nothing. The dial then shows no "BT", "Remote" or "Ext" beside the room temperature.
- **Screen:** status line "Built-in sensor in use", at the place and with the rank of "Sensor error"; the room temperature stays visible.
- **Home Assistant:** problem sensor by MQTT, with F01's part of the MQTT messages.

## Tests
In `tests/unit/`: `control_fallback_test.cpp`, `control_difference_test.cpp`, `control_difference_store_test.cpp`, `control_spoiled_difference_test.cpp`, "F01" in `optimum_start_test.cpp` and `early_start_fixes_test.cpp`.
Through the device program: `tests/device/cases/fallback_repairs_test.cpp`, `bluetooth_night_test.cpp`. Situations:
source lost, returns, flaps every minute; both lost; lost right after boot with nothing learned; learned difference at its limit; built-in reading 0 or
frozen; setting switched off during fallback; reboot during fallback; time counter wrap; with PID, on/off and Hybrid.

## Open
- Settled: the time limits. Spec 05b, section 3: the original never declares the built-in sensor failed, the external sensor has no time limit,
  and the built-in sensor is read only while it is selected. Limits as in spec 01, sections 8.4 and 8.5: 120 s for the built-in and the external sensor, 960 s for pushed values, Bluetooth as in the original.
- Real self-heating of the test unit: compare both sensors for a few days, display on and off (bench).

## Read by someone who did not build it (2026-12-30)
On the PC with a simple house, nothing on hardware. **No must.** Switch off: 60 random runs, 6 million passes, the same as a core
without the fallback. Switch on: 6 million passes, 148 restarts, no breach of the rules (age of the value, correction, waiting time, no heating above the target). Looked at: value missing while heating, jump at the
return, built-in sensor some degrees off, both missing, switched off during a fallback, boost and hold, restart.

## Repaired (2026-12-30)
1 to 4 are what this reader found, 5 and 6 what the reader of 1 to 4 found. Tested on the PC and on simulated hardware, not on a thermostat; 5 and 6 were read as well, nothing found. For each fault there are tests that failed without its repair; others guard
what was right already. The images of 822b053e, 74ff322b and 94c88f84 have the same 104,960 bytes of code in internal memory; 8 bytes of fixed data were added with 74ff322b.
1. **A few wrong but possible values spoiled the learned difference:** only the average was limited to 3 K, and a returning sensor on trial taught too. True difference -2 K, 60 °C pushed for 60 minutes, then silence: +3.00 was
   learned, and the room stayed at 16.0 with target 21 while the fallback lasted. Now each value is limited: -1.32 is learned, and the room stays at 20.3. 0 °C for 10 minutes: 1.0 K too warm before, 0.05 K now.
   On trial a sensor teaches only as long as nothing is known. Teaching nothing at all on trial was calculated too: it leaves a room with a weak radio cold. Room too cold by, on average over 7 days or, in the last two lines, at the end
   (the built-in sensor 2 K too warm, packets every 10 s, only arithmetic without a model of the house):

   | Situation | teaches on trial | never on trial | only until known (built) |
   |---|---|---|---|
   | New thermometer, 90 % of the packets lost | 0.1 K; known after 8 h | 1.6 K; after 142 h | 0.1 K; after 8 h |
   | The same, 95 % lost | 0.2 K; after 12 h | 2.0 K; never | 0.2 K; after 12 h |
   | -2 K known, then 10 h of 60 °C that come and go, then silence | 2.5 K | 0.0 K | 0.0 K |
   | Nothing known, 10 h of 60 °C that come and go, then silence | 5 K | 2 K | 5 K |

   The last line is what remains: a sensor that is wrong from its first hour on and never works for 5 minutes. The notice of no. 7 stands on the page all that time.
2. **The early start learned from a change of the sensor:** `learnM0` 30.0 became 26.7 min/K with a case 2 K too warm. Now it stays at 30.0. Without a fallback everything is as in the original.
3. **After one refused write the difference might never be stored:** it was marked as stored before the write. Now the next try is a day later in any case.
4. New test: target, boost and hold are the same with and without a sensor failure, on the page and in the words to the boiler. It passed without any repair.
5. **A difference that became known during a fallback looked like an open window:** only the beginning and the end of a fallback counted as a change of the sensor. Hybrid, target 23, built-in sensor 21.5, thermometer 19.5 that is good
   4 of 5 minutes: after 7.5 h the room value went from 21.5 to 19.5, and Hybrid did not heat for 2,150 s (the reader's figures). In our test through the device program "window open" stood there from the jump until the room got
   warm 18 minutes later; now never, and the heating goes on.
6. **It also taught the early start** (same cause): in that test `learnM0` 30.0 became 27.5 min/K, now it stays at 30.0. A difference that was known before the early start began does no harm: it teaches as always.
