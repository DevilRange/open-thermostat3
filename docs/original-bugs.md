# Confirmed bugs in DIYLESS Thermostat 3 firmware 3.0.0

Build `t3-2.2.3-400-g461171cd`, 23 Aug 2026 18:43:31, app ELF SHA-256 `38684e34...f09565a67f`, image SHA-256 `2998ca13...4adbbf59`.

**Addresses** are code addresses in that build: `xtensa-esp32s3-elf-addr2line -pfiaC -e <3.0.0 elf> 0x4202a65c` gives function and line.

**Evidence:** **R** = reproduced by running the original machine code in an emulator. **P** = reproduced by running the original page files in a browser against a simulated
thermostat. **C** = cause read in the code, not run. Nothing here was tested on
hardware. **3.0.1.a:** *same* = the faulty code is unchanged in 3.0.1.alpha; *fixed* = corrected there.
~~Struck out~~ = withdrawn after a second check. Numbers are never used twice, and some are missing.
**Reports** that fit: T1 = `opentherm-thermostat`, T2 = `opentherm-thermostat2`, T3 = `opentherm-thermostat3`.

## Start here
The nine with the most weight, by harm and by how easily they happen:
- **B01** OpenTherm stops 49.7 days after a start; the last word may say "heating on". 0x4202a65c, 0x42020264
- **B04** A room sensor that has died is not noticed: heating goes on with its last value. 0x4203a07c, 0x4202a5b4
- **B02** Mode Off heats when the room sensor fails. 0x4202c34c
- **B154** Turning the ring for more than 5 s can end all saving of settings until a restart. 0x420137cc
- **B10** A steady outside temperature from the boiler is blocked for good, and the curve stops heating. 0x4201ffd8
- **B70** Hybrid: no heating for hours after a short hot-water draw. 0x42036428, 0x420366a4
- **B06** Outside temperature is 0 °C after every start and never expires when its source is gone. 0x4202bfd4
- **B149** One wrong password during the Wi-Fi set-up, and no further try is accepted. 0x42034fb4, 0x420342f0
- **B112** Touching the dark screen during an update of the STM32 leaves it without a program. 0x42029e04, 0x42014f3c

## 1. Safety: heats when it should not, or loses control

### B01 OpenTherm stops 49.7 days after a start
- **Trigger:** `millis()` wraps at 2^32. Depending on timing, one of two faults follows.
- **Result:** (a) no OpenTherm message is sent any more; the last one may have CH on. (b) About 4 x 10^9 loop passes with interrupts masked.
- **Cause:** (a) 0x4202a65c compares `deadline < millis()`. A deadline just below 2^32 never passes, nor does one of exactly 0, which means "none" (0x4202a63c, 0x4202a694).
  (b) 0x42020264 makes log times unique by counting up to the previous one, inside a critical section.
- **Fix:** (a) `(int32_t)(millis() - deadline) > 0`, and store 1 instead of 0. (b) `if ((int32_t)(now - last) <= 0) now = last + 1;`
- R; that the interrupt watchdog ends (b) is C. 3.0.1.a: same. Also in 2.2.3.
- **Report:** T3 no. 50 (3.0.0): last restart on 5 September, link lost on 25 October 2026 about 02:15 UTC, so after 49.1 to 50.2 days; this bug needs 49.71. It does not explain why a restart from the page did not help there and a power cut did.

### B131 An answer that arrives at the wrong moment can stop OpenTherm on any day
- **Trigger:** an answer comes more than 2 s after its word, or a second one after the 100 ms pause, exactly while the OpenTherm task clears the deadline that has passed.
- **Result:** the new deadline is lost, the pause never ends, and no OpenTherm message is sent until a restart; the last one may have CH on.
- **Cause:** two tasks write state and deadline without a lock. The tick 0x4202a65c sets the state (0x4202a688), then clears the deadline (0x4202a68d); the receive path 0x4202a694 can set a new one in between.
- **Fix:** one task owns both; the receive path only hands the answer over.
- R for every place of the race. Estimated far below once in 1,000 years per unit. 3.0.1.a: same.

### B02 Mode Off still heats when the room sensor fails
- **Trigger:** heating mode Off, "heat on sensor failure" on, room sensor failed.
- **Result:** CH on with the sensor failure setpoint, with every algorithm.
- **Cause:** settings pass 0x4202c34c: the sensor failure branch enables CH without looking at the heating mode.
- **Fix:** apply the failure setpoint only in mode Heat.
- R. 3.0.1.a: same. Reports: T1#61, T2#8.

### B03 Built-in sensor: 0.0 °C counts as a valid reading after every start
- **Trigger:** restart with the built-in sensor as room source.
- **Result:** 0.0 °C is used for about 5 s and is the first value of the room filter. PID, room 20, target 18: 6.5 min of heating, up to 80 °C.
- **Cause:** 0x42039f88 returns true as soon as the AHT20 answers, also when no measurement is ready. The loop 0x4203a07c then marks the value (still 0.0) valid.
- **Fix:** keep a flag that is set with the first stored value and stays set (every second call only starts a measurement). The filter 0x42120cd0 then starts with a real value.
- R. 3.0.1.a: same.

### B04 A dead room sensor is not noticed
- **Trigger:** the built-in sensor stops delivering measurements after the first contact, or the STM32 stops reporting the external one, or the source is
  changed to a sensor that never answers (built-in or external; the last value of the old source then stays).
- **Result:** the last temperature is used for ever, no sensor error, heating goes on.
- **Cause:** no time stamp is kept: 0x4203a07c, 0x42039f88 (true without a new value), 0x4202a5b4 (external). A sensor that is not ready changes nothing (0x4202c100).
- **Fix:** store the time of the last good value; failed after for example 60 s, also if there never was one.
- R. 3.0.1.a: same.

### B05 Built-in sensor can freeze for 49.7 days at the `millis()` wrap
- **Result:** the sensor is not read any more, its last value stays valid. About 1 in 100 wraps.
- **Cause:** 0x4203a07c compares `nextPoll < millis()`. **Fix:** keep the time of the last poll and test
  `millis() - lastPoll > 5000` (unsigned). A signed difference to `nextPoll` is not enough: `nextPoll` stands still while another source is selected.
- R. 3.0.1.a: same.

### B06 Outside temperature is 0.0 °C before the first value, and never expires
- **Trigger:** source MQTT, a weather service or the external wired sensor; restart, or the source goes away.
- **Result:** the curve calculates with 0 °C until the first value arrives, and with the last value for ever after the source is gone.
- **Cause:** 0x4202bfd4 takes the temperature of the source without asking whether it is valid.
- **Fix:** no value (NaN) before the first and after a time limit. The curve needs a substitute then: with NaN it switches the heating off (0x42120f0c).
- R. 3.0.1.a: same. Reports: T3#46, T3#64.

### B07 Hot-water boost starts again 24.9 days after it ended
- **Result:** 60 °C hot water for another 24.9 days, unless a new boost was started in between.
- **Cause:** 0x42020cbc tests `(int32_t)(end - millis()) > 0`, and `end` is never cleared. **Fix:** set `end` to 0 once it has passed, also when nobody asks for the boost.
- R. 3.0.1.a: same.

### B08 Legionella boost restarts every minute from 9 May to 31 December
- **Result:** on the chosen weekday the boost is started again every minute from 02:00 to 02:59 and lasts 119 instead of 60 min.
- **Cause:** 0x4202c84b-0x4202c877: `tm_yday` of the last run is stored in a signed 8-bit variable, so "already done today" is never true from day 128 on.
- **Fix:** `int16_t`.
- R. 3.0.1.a: same. In leap years from 8 May.

### B85 A room filter factor outside 0..1 makes a room that is too warm heat on
- **Trigger:** `roomTempFilter` is 0, negative, above 2 or not a number, from a restored backup, `prefs set` or the storage.
- **Result:** the filtered room temperature stands still (0) or runs away: with 0, curve, PID and constant temperature go on heating at 26 °C with a target of 21 °C. With NaN the curve heats for ever and PID stays off.
- **Cause:** only 0x42013958 (console) checks it; 0x42120e58, which hands the factor to the control, takes every value.
- **Fix:** check in 0x42120e58, so that NaN fails too: if not (factor > 0 and factor <= 1), use the default 0.00833. Skip such a value when restoring.
- R. 3.0.1.a: same.

## 2. No heating, or wrong setpoint

### B10 Outside temperature from the boiler (ID 27) is blocked for good when it is steady
- **Trigger:** the value moves less than 0.1 K within an hour (at least 20 samples).
- **Result:** ID 27 counts as unusable, also after restarts. Curve: heating goes off and stays off. Hybrid: fallback `fb-pi` after 4 h.
- **Cause:** health check 0x4201ffd8 puts ID 27 into quarantine when max - min < 0.1. Unlike ID 28, nothing takes it out again. The same holds for ID 116.
- **Fix:** no quarantine for a steady value, or release it when the value moves. Clear the stored bits of both IDs too (`capQuar`), or old units stay blocked.
- R. 3.0.1.a: same. Reports: T1#91, T3#44, T1#79.

### B11 Outside temperature from the boiler: "0.0" and "no value" are mixed up
- **Result:** offset 0: a real 0.0 °C counts as "no value". Offset not 0: "no value" (ID 27 never sent, or DATA-INVALID) becomes outside = offset, valid.
- **Cause:** 0x4202bf8c. **Fix:** keep a separate valid flag, set by READ-ACK, cleared by DATA-INVALID. Boilers without
  an outdoor sensor may answer 0.0 all the time, so trust 0.0 only after another value was seen.
- R. 3.0.1.a: same.

### B12 Saving CH min with CH max 0 sets the manual setpoint to 0
- **Trigger:** CH max 0 ("no limit", the default). The page always sends `chMax` with `chMin`.
- **Result:** `manualSetpoint` = 0; manual mode no longer heats. Also: `manualSetpoint` is raised to the CH min that was *sent*, not to the limited one that was stored.
- **Cause:** `/save-config`, 0x420312b8: `if (manualSetpoint > chMax) manualSetpoint = chMax` without `chMax > 0`.
- **Fix:** only if `chMax > 10` (up to 10 it means "no limit", see B17); use the stored CH min.
- R. 3.0.1.a: same. Reports that may fit: T1#52, T1#76.

### B13 Manual mode and "heat on sensor failure" need one good room value first
- **Trigger:** no valid room temperature since the restart. **Result:** neither heats; a sensor that never answers is not shown as failed.
- **Cause:** 0x420215d0 runs the control pass only once a room value is known. **Fix:** let both run without one, but do not feed the
  room filter; "no value for n seconds" is a failure. ID 24 is 0.0 °C until the first value: do not send it then.
- R. 3.0.1.a: same.

### B14 PID integral between 10 and 15 is restored into Hybrid
- **Trigger:** restart in PID mode with an integral of 10 to 15. **Result:** the PID starts at 30, Hybrid's trim gets the value.
- **Cause:** 0x42020de0 decides by the value (-15..15 = Hybrid trim). **Fix:** decide by the selected algorithm.
- R. 3.0.1.a: same.

### B15 PID integral is not saved between day 24.9 and day 49.7 of uptime
- **Result:** after a restart in that time the PID gets the old stored value.
- **Cause:** 0x42022018 asks "has this start time passed" (0x420131f4, signed) for a fixed time that is never cleared. **Fix:** latch it once passed.
- R. 3.0.1.a: same.

### B16 A new CH max reaches the PID only after the next ID 49 or 57 answer
- **Result:** until then the PID limits and the integral stay at the old value. **Cause:** 0x42120d2c stores the byte only. **Fix:** set the PID bounds there too.
- R. 3.0.1.a: same.

### B17 CH max = 10 means "no limit" inside, but 10 °C is written to the boiler (ID 57)
- **Cause:** the limit logic ignores values <= 10 (0x42120cf8), the ID 57 word does not (0x420212d8). **Fix:** one rule, or refuse 1..10.
- R. 3.0.1.a: same. See also B79.

### B18 Hot-water setpoint (ID 56) is written while hot water is off
- **Cause:** neither the schedule 0x420203d0 nor the word 0x420212d8 looks at DHW enable. **Fix:** leave ID 56 out while DHW is off and no boost runs.
  After a boost write the own setpoint once more, or the boiler keeps the 60 °C.
- R for what is sent; the effect on a boiler is only reported. 3.0.1.a: same (the value is now limited to the range of ID 48). Reports: T1#9, T1#47.

### B19 Hybrid's CH request outlives Hybrid
- **Trigger:** mode Off, CH min >= 10, Hybrid's frost protection asks for heat; then the algorithm is changed or the room sensor fails. **Result:** CH stays on in mode Off; cooling is blocked.
- **Cause:** the flag set in the control pass 0x420215d0 and used in 0x42021274 is only updated while Hybrid decides. **Fix:** clear it at the start of every pass.
- R. 3.0.1.a: same.

### B78 PID integral is lost at a restart although it was stored
- **Trigger:** the integral moves by less than 0.1 for 12 h (for example at its lower limit in a warm room), MQTT connected, then a restart.
- **Result:** "Ignoring retained value ... (stale)"; the good copy in RTC memory is not used either. The PID starts at 30, so CH goes on in a room up to 0.6 K too warm.
- **Cause:** 0x42022018 publishes only changes of more than 0.1, so the time stamp gets old; it also publishes 30.0000 over a message that waits for the clock. 0x42021cc4 counts a stale message as restored, which cancels the RTC copy.
- **Fix:** publish at least once an hour, but not while a message waits; a stale message must not cancel the RTC copy.
- R. 3.0.1.a: same.

### B155 The stored integral comes back when the network does, hours after the restart
- **Trigger:** restart by software or watchdog while the Wi-Fi is away. Also: a restart after some time without Wi-Fi.
- **Result:** the RTC copy is restored in the first pass with a network, over the integral that has been running since. RTC 52, running value 24, network after 82 min: 52, so a warm room is heated. In the second case the copy is as old as the loss of the network (52 instead of 21 after 5 h). Without any network the integral is never kept.
  Hybrid after a power cut: its trim goes back to 0.
- **Cause:** `mqttTask` 0x42012314 calls 0x42022018 only while Wi-Fi is connected, but that function also restores and saves the RTC copy. The retained message is not involved: 0x42021cc4 refuses it from 10 s after the start on.
- **Fix:** call it always, and make only the publishing depend on the network.
- R for the function, C for the call. 3.0.1.a: same (0x42022204).

### B79 Removing CH max leaves the last limit in the boiler
- **Trigger:** boiler that allows writing ID 57. CH max 50, later 0 ("no limit") or more than the boiler's own maximum (ID 49).
- **Result:** the boiler keeps 50, the thermostat reads 50 back and limits itself to it. After CH max 10 (B17) the boiler stays at 10 °C.
- **Cause:** 0x420212d8 writes ID 57 only while CH max is between 1 and the ID 49 maximum; otherwise it only reads.
- **Fix:** when a limit that was written is removed, write the ID 49 maximum until it is acknowledged.
- R with a simulated boiler that stores ID 57. 3.0.1.a: same.

### B145 "Send the modulation limit 3 times": the three are used up while nobody hears them
- **Trigger:** "Re-send modulation cap every loop" off (default on), limit below 100 %, boiler or STM32 silent at the start or after a change of the limit.
- **Result:** the three words are used up after 4 h 55 min (boiler silent) or 10 min (STM32 silent). The boiler then runs without the limit that the page shows, until a restart or a new setting.
- **Cause:** 0x420212d8 (ID 14) counts a word when it is built, not when it is answered. Only 0x42120de0 and 0x42120dfc clear the counter.
- **Fix:** count on any answer, also "unknown" or "invalid". A boiler that answers everything except ID 14 must still count, or each turn blocks the link for 60 s.
- R. 3.0.1.a: same.

### B146 The hot-water setpoint is not limited to the boiler's range (listed as fixed in 3.0.0)
- **Trigger:** the boiler reports a range in ID 48 and the setpoint lies outside it, or it reports 0/0.
- **Result:** the setpoint is sent as it is, and the dial always offers 30 to 80. With 0/0 the weekly hot-water run never starts.
- **Cause:** 0x420212d8 (ID 56) does not look at the range; 0x420206a4 (ID 48) stores it without a check.
- **Fix:** as in 3.0.1.alpha (0x42021490, 0x42020804): believe a range only if 0 <= lower < upper <= 100, and limit the value that is sent. Consider refusing an upper bound of 30 or less and a lower bound above 60 as well.
- R. 3.0.1.a: fixed.

### B147 The weekly hot-water run is lost for a week if the boiler is away at 02:00
- **Trigger:** boiler switched off or link lost in the first minute after 02:00 on the chosen day, after at least one answer since the start.
- **Result:** the 60 minutes pass without a word reaching the boiler and count as done: 14 days between two runs.
- **Cause:** 0x4202c34c checks the tank, ID 6 and ID 48, which keep their last values, but not whether the boiler is there.
- **Fix:** start only while the link is up; if the boiler stays away for the whole hour, try again in the next night.
- C. 3.0.1.a: same (0x4202c7d8).

### B144 Settings that cannot be opened stop the thermostat for good
- **Trigger:** `nvs_flash_init` or `nvs_open` fails at the start: flashed without erasing over a firmware with a larger settings storage, a newer storage format, or unreadable flash. Not by a power cut while saving.
- **Result:** no control, no screen, no web page; the watchdog restarts the unit every 30 s without end. Only a repair of the flash over USB helps.
- **Cause:** 0x42013a9c logs the error, loads the defaults and leaves its "open" flag at 0. The display task (0x4200e540) waits for that flag without a limit, and `setup()` (0x42010ad8) for the display task.
- **Fix:** let the display task wait for "loaded" instead of "open". The rest is ready for it.
- R; the restart by the watchdog is C. 3.0.1.a: same (0x4200e688, 0x42013bf4).

### B177 After one crash follows the next, without a limit
- **Trigger:** anything that crashes or hangs soon after every start. One known case: B144.
- **Result:** the unit restarts at once, again and again; page and screen cannot be used, and only a repair over USB helps. If it crashes in the first seconds, no heating either: the first message with a heating request goes out about 5 s after the link starts. Crashes minutes apart hardly disturb the heating.
- **Cause:** no counter and no pause found. The reason of the restart is read in one place only (0x42022321), to decide whether the PID integral is kept. The return to the version before works only until 60 s after the first start of an update (0x4200f098).
- **Fix:** count crashes soon after the start in RTC memory; after several in a row leave out Bluetooth, MQTT and weather for a while, and tell the user.
- C, not run as a loop. 3.0.1.a: same (only 0x420223b0 reads the reason).

### B86 The screen changes setpoints that come from elsewhere, and this ends holds
- **Trigger:** heating page on the screen (also dark), mode not off, and a setpoint arrives by MQTT, WebSocket, `/hold` or schedule that is no multiple of `RoomSpStep` or lies outside `RoomSpMin`..`RoomSpMax`.
- **Result:** it is rounded, limited, stored and reported back: 21.3 becomes 21.5. A hold with 16.3 becomes 16.5, ends by this, and the setpoint from before never comes back. Manual mode and the hot-water page do the same (47.5 becomes 47).
- **Also:** from 327.68 °C on, which only a script or a restored file can bring (B60), the target overflows, because the page keeps hundredths of a degree in 16 bits: 1000 becomes the lower limit, 700 the upper one, and that is stored.
- **Cause:** 0x42015370 moves the ring and sends `LV_EVENT_VALUE_CHANGED` itself; the handlers 0x420162c8 (heating) and 0x42016778 (hot water) take it for a finger.
- **Fix:** no event there; write the number in every refresh (0x420183b8). Check the range where a setpoint arrives (B60), because nothing else does.
- R. 3.0.1.a: same.

### B112 Touching the dark screen while the STM32 is being updated leaves it without a program
- **Trigger:** `/fw-upload-stm` is running, the screen is dark, and somebody touches it.
- **Result:** "Target flashing failed" after the erase: the STM32 has no program, so no OpenTherm and no heating, also after a restart. The page reports success (B26). A second upload repairs it.
- **Cause:** GPIO 11 and 12 carry the panel's commands and the UART to the STM32. The wake (0x42014f3c, 0x42014524) takes them for 119 ms; the update (0x42029e04) neither locks the display nor repeats a lost byte. In normal operation a wake loses one message.
- **Also** (C): a restart in that time, after an update of the ESP32 or by the watchdog (Wi-Fi lost, 0x4203bdbc waits for the upload).
- **Fix:** no wake and no restart during the update (0x42029e04 already sets a flag, `+0x115`).
- R with a simulated boot loader. 3.0.1.a: same.

### B181 A weather service is asked although its position or key was never entered
- **Trigger:** outside temperature from WeatherAPI or OpenWeatherMap, and the position left at its default 0/0, or no key.
- **Result, position missing:** the answer for a place in the Atlantic at the equator counts as the outside temperature. At 27 °C the standard curve asks for 22 °C water, and the heating limit of Hybrid keeps the heating off: a cold house in winter, while page and Home Assistant show a healthy source.
- **Result, key missing:** the service refuses, and is asked again every 6 s for as long as it is chosen. The curve uses 0 °C.
- **Cause:** neither 0x42038154 (when to ask) nor 0x42038f14 and 0x420389f4 (the two addresses) look at key or position.
- **Fix:** no request until both are there (one 0 alone is a real place); until then the source counts as one without a value.
- C, not run; that it is about 27 °C there is an assumption. 3.0.1.a: same (0x42038894, 0x420397b8, 0x420391e0), only the longitude is brought into -180 to 180.

### B182 From 24.9 to 49.7 days after a start, a weather service that is newly chosen is never asked
- **Trigger:** 2^31 ms or more since the start; then another outside source and a weather service after it are chosen, or the position is changed while one is in use (WeatherAPI, OpenWeatherMap, DIYLESS). A service that is left alone goes on.
- **Result:** no request until a restart or until day 49.7, without a message. After a change of the position the control keeps the last value without a limit; a service that has not answered since the start stays at 0 °C (this part read, not run).
- **Cause:** "at once" is stored as time 0 (0x42038185, 0x420381cb, 0x420381de), and 0x420131f4 tests "due" with a signed difference, which is negative from 2^31 ms on. Same family as B05 and B119.
- **Fix:** store the current time, or keep "at once" as a flag.
- R with the original's loop, for WeatherAPI; the request itself was replaced: 6 requests an hour if chosen on day 10 or 24.8, none on day 24.9, 30 and 49.6. The other two share the code. 3.0.1.a: same (0x42038894, 0x4201334c).

### B120 Start: the UART to the STM32 may be set up in the middle of the panel's commands
- **Trigger:** power-up, and `setup()` sets up the UART (0x4202a280, called at 0x42010e28) while the display task sends its commands, 192 to 311 ms after that task was created. Whether real units get there was not measured.
- **Result:** nothing the ESP32 sends reaches the STM32 until the next restart: no OpenTherm, no heating. The picture stays dark until the next wake.
- **Cause:** the panel code saves the routing of GPIO 11 and 12 (0x4204626c) and restores it afterwards (0x42046280), which takes the pins away from the UART.
- **Fix:** set up the UART after the display task has reported ready.
- R with an added delay before the UART. Sign in the start log: "Power config" between "Found GT911" + 70 ms and "Display mode" - 166 ms. 3.0.1.a: same.

### B113 `RoomSpMin` = `RoomSpMax`: a touch on the ring restarts the thermostat
- **Trigger:** both limits equal (the page and `/save-config` accept it), heating page, finger on the ring. In manual mode the same with a boiler limit of 10.
- **Cause:** LVGL 8.4, `lv_arc.c`: while pressed it divides by `arc->max_value - arc->min_value`, here `quos` at 0x4208a692 with 0. The panic handler restarts the unit.
- **Fix:** give the ring a range of at least one step, or make it not clickable while both limits are equal; refuse min >= max when saving.
- R for the division by zero, C for the restart. 3.0.1.a: same.

## 3. Crashes, lost settings, access

### B20 Stack overflow with the OpenTherm log format "text with time" (`OtMqttOut` = 3, default is off)
- **Trigger:** 11.6 days after a start (`millis()` has 10 digits). Already after 27.8 h (9 digits) if the lowest byte of the stack guard is not 0.
- **Result:** the stack check fails (`__stack_chk_fail`), so the thermostat restarts.
- **Cause:** 0x4201b3b8 prints `"%lu %c%04lx\n"` with `sprintf` into a 20-byte stack buffer. With an 8-digit word, 9 digits of time need 21 bytes, 10 need 22.
- **Fix:** 24 bytes and `snprintf`.
- R up to the failed stack check, C for the restart. 3.0.1.a: same. See also B81.

### B21 Settings changed less than 5 s before a restart are lost
- **Cause:** main loop 0x4200f098 checks the pending restart (0x4202da34) before the delayed save; `/restart` is due after 0.7 s. **Fix:** save before restarting.
- R for the request, C for the order in the loop. 3.0.1.a: same.

### B154 A change at the wrong moment ends all saving of settings until a restart (listed as fixed in 3.0.0)
- **Trigger:** a setting changes between the write and the next look of the main loop, at most one pass later. Turning the ring on the screen for more than 5 s does it.
- **Result:** nothing is stored any more; the next restart loses all later changes, the target temperature included.
- **Cause:** 0x420137cc starts the 5 s only on the step from "nothing unsaved" to "something unsaved", which never comes again. Also, 0x4212037c clears a setting's mark after the write, so a change during the write counts as saved.
- **Fix:** a save is due as long as something is unsaved; clear the mark before the write.
- R: ring turned for 7 s, 19.5 in use, 17.0 stored. 3.0.1.a: fixed (0x42013924), except for the mark.

### B22 A schedule of 4000 characters or more is lost at the next restart
- **Cause:** NVS strings end at 3999 characters. `/save-schedule` (0x42031e1c) takes a longer text and uses it, but the write (0x42012834) fails. **Fix:** refuse it, or store a blob.
- R. 3.0.1.a: same.

### B165 A changed schedule is not saved when the settings storage is too full, and the page says OK
- **Trigger:** a schedule with many points is changed. With usual settings, the radio calibration and a joined network: from 24 points a day on all 7 days (3,746 characters). With all settings in use and long texts: from 10 points a day.
- **Result:** `/save-schedule` answers 200 "OK" and the new schedule is used, but after the next restart the old one is back. The only sign is a line in the log, `nvs_set_str fail: schedule NOT_ENOUGH_SPACE`.
- **Cause:** `nvs` has 5 pages of 126 entries, one of them kept free. A text must fit into one page (24 points: 119 entries), and the new one is written before the old one is erased. 0x42012834 logs the error and returns 0; 0x4212037c
  ignores that and clears the mark "unsaved", so there is no second try. Every other setting is lost as silently.
- **Fix:** keep the mark if the write fails, and tell the page. For the room: store the schedule in several parts or as a blob, or use `nvs1` (0x7b0000, 256 KB), which is in the partition table and not used.
- R. 3.0.1.a: same (0x4201298c, 0x421210c8).

### B190 First web password with little storage left: the page refuses everybody after a restart
- **Trigger:** `nvs` has 1 to 5 free places (32 bytes each); a password is set for the first time and the login switched on. Tried with 1, 4 and 5; with 0 and with 6 it does not happen. In a power cut between the two writes the same [C].
- **Result:** the switch `webAuthEn` (1 place) is stored, the text `webAuthHash` (5 places) is not. After the restart every request is answered with 401, and no password is accepted.
- **Cause:** 0x42013734 writes `webAuthEn` before `webAuthHash` and does not look whether the second write worked (B165). **Fix:** write the hash first, and "on" only if that worked; when switching off, the switch first. With B23's check of the hash at the login nobody is locked out either.
- R with the image's own storage code on a storage filled up to n places. 3.0.1.a: not tried.

### B191 A reset of the settings does nothing when the settings storage is full, and the page says OK
- **Trigger:** `nvs` has no free place; `/reset-config`, then a restart.
- **Result:** the answer is 200 "OK", the defaults are used until the restart, then all old settings are back (17 of 17 changed ones).
- **Cause:** the reset writes the default of every setting over the old value, and NVS needs a free place for that before it gives the old one back. Each write is refused (0x42012834), 0x4212037c ignores that, only the log says so (B165). **Fix:** erase the entries of the settings (`nvs_erase_key`): a missing one has its default at the next start, and erasing needs no
  place. `chMode` first, `chLimit` later: if the power goes in between, nothing heats without the limit that was set. Write `mqttIdTopics` after that, because the start chooses the old topics if it is missing and a broker is stored.
- R with the image's own storage code. 3.0.1.a: not tried.

### B166 A power cut while a decimal setting is saved can lose it completely
- **Trigger:** the power fails between two certain flash writes, 1 of the 8 that one save makes. Only decimal numbers, for example `chLimit`, `emitterCap`, `roomSp`, `pidKp`; whole numbers and texts are not affected.
- **Result:** neither the new nor the old value is there after the start, so the default applies. For CH max and `emitterCap` that is "no limit". Example: `roomSp` 20.5 stored, 21.5 being saved, cut before the 5th of the 8 writes: the thermostat starts with 21.
- **Cause:** ESP-IDF 5.5.5, `nvs_page.cpp`, `Page::mLoadEntryTable()`: a decimal is stored as a blob of two entries; at the start the first entry of the new value is taken for a repetition of the old one, which is then erased. **Fix:** Espressif's commit 40da083517
  (one line, 22 Dec 2026); it is not in 5.5.7 yet.
- R with the image's own storage code (0x420a2994 to 0x420a5e00) and a cut after each write. Very rare. 3.0.1.a: also 5.5.5.

### B23 Restoring a backup with web login on but no password hash locks everybody out
- **Trigger:** `/upload-config` with `webAuthEn` on and a `webAuthHash` that is missing, empty or not 96 hexadecimal digits.
- **Result:** every request is answered with 401, and no password is accepted.
- **Cause:** 0x4202d074 stores both without a check; 0x4203c61c takes only 96 digits. Unknown modes and a state period of 0 are stored too.
- **Also:** B190, the first password with little storage left.
- **Fix:** login off without a valid hash, tested where the login is checked; check values as `/save-config` does.
- R. 3.0.1.a: same.

### B24 Wi-Fi names are cut
- On the screen to 19 characters (0x42015554), in the set-up portal to 31 (0x42033d14). Such a network can never connect. **Fix:** 32 characters.
- C. 3.0.1.a: same.

### B26 STM32 update always answers "File uploaded successfully"
- **Cause:** 0x4202d224 does not use the result; errors are only logged. 0x42029d7c also returns 1 (good) after "Target flashing failed", and 0x42029e04 returns nothing. **Fix:** pass the real result through all three.
- R (as in B112), C. 3.0.1.a: same.

### B111 A web password of more than 241 bytes can be set, but nobody can log in with it
- **Trigger:** a password longer than 241 bytes in UTF-8 (`"` and `\` count twice), by the settings page or MQTT `config`. **Result:** accepted; then every login gets 400 "Invalid body" and the page says "Wrong password".
- **Cause:** 0x420312b8 and 0x4203c8bc hash any length, `/login` 0x4203cdac takes at most 256 bytes. As `Authorization: Bearer` only up to 152 bytes work (buffer in 0x4203c714).
- **Fix:** refuse more than 241 bytes; login and Bearer take all up to that.
- R. 3.0.1.a: same.

### B121 Memory is lost every 5 s while the built-in sensor has never answered
- **Trigger:** room source "built-in" (the default) and an AHT20 that has not answered since the start.
- **Result:** each try adds the same device to the I2C bus again: 40 bytes plus the heap's own share, about 17,000 entries and 0.7 MB a day. By calculation the internal memory runs out within hours.
- **Cause:** 0x42043bfc calls `i2c_master_bus_add_device` (0x42131508) before it asks the sensor. Without an answer the "started" flag 0x3fca82d8 stays 0, and 0x42039f88 begins again without removing the device.
- **Fix:** add the device once and keep the handle; repeat only the question to the sensor.
- R for the growing list. 3.0.1.a: same.

### B149 One wrong password locks the Wi-Fi set-up
- **Trigger:** set-up page, network name or password wrong once.
- **Result:** every further try gets `{"success":false,"error":"ESP_FAIL"}`, also with the right data. After a restart the unit looks for the wrong network for ever and the set-up network does not come back. Way out: Wi-Fi page or reset on the screen, or the console.
- **Cause:** 0x42034fb4 and 0x420342f0 never call `wifi_prov_mgr_reset_sm_state_on_failure()` (0x4204ba00), without which the provisioning manager takes no new data. The start (0x4204aa40) only asks whether a name is stored.
- **Fix:** call it after each failure; it also deletes the wrong data. Take the reason shown from the driver's event: now it lags one failure behind, and the first is always "Incorrect password".
- R; with that call the second try succeeds. 3.0.1.a: same.

### B150 Each loss of the Wi-Fi costs 3.6 KB of memory for good
- **Trigger:** Wi-Fi lost and back. The main loop stops and starts the web server (0x4202d9e8).
- **Result:** 164 blocks, 2,988 bytes (about 3.6 KB with the heap's share) of internal memory are never freed. By calculation 95 to 150 KB are used up after 26 to 42 losses; the web server, whose task needs 6 KB in one piece, should fail first.
- **Cause:** 0x4202d4e8 creates the data of all 57 routes anew each time (0x42032414, 0x42032468, 0x4203bdd0). The HTTP library frees only its own copies.
- **Fix:** create the routes once and register them again.
- R for the loss. 3.0.1.a: fixed (0x4202da84, 0x4203c6b8).

### B151 The 30 s retry for the Wi-Fi never runs
- **Trigger:** the driver refuses a new attempt after a loss, for example for want of memory. How often that happens is unknown.
- **Result:** no second attempt, no network until a restart. Otherwise nothing is noticed, because each failed attempt gives an event that starts the next one.
- **Cause:** the retry in 0x42033bdc asks for "not connected" and "link not lost" together, which happens only in set-up mode, where another branch comes first. The result of `esp_wifi_connect` is ignored (0x420342f0).
- **Fix:** try again after 30 s without an address and without an event.
- R: no retry in any of the 16 states. 3.0.1.a: same.

### B123 A text that is no schedule replaces the whole schedule
- **Trigger:** `/save-schedule` with `{"skd":"unavailable"}`, `{"skd":5}` or the like, for example from a Home Assistant template. MQTT `schedule` does the same.
- **Result:** the answer is OK, the stored schedule is lost and no point acts any more.
- **Cause:** 0x42031e1c stores any JSON value without a check. **Fix:** refuse what is not a JSON object with 400 (MQTT: ignore it) and keep the old schedule.
- R. 3.0.1.a: same.

## 4. Schedule and hold

3.0.1.alpha: B30 and B38 are fixed, B37 is not; the others were not compared.

| ID | Bug | Cause and place | Fix | Evidence |
|---|---|---|---|---|
| B30 | After a restart in the middle of a slot the slot is not applied (listed as fixed in 3.0.0) | 0x42026bc4 accepts only a point of the current minute | when the clock becomes valid, apply the point that is in force (0x420270dc finds it), but keep a setpoint the user chose after it. 3.0.1.alpha does not keep it | R |
| B31 | Every point is applied twice, about 40 s apart; a change by the user in between is lost | 0x42026bc4: the search accepts the current minute again | remember the last applied point | R |
| B32 | Schedule switched off before a point and on after it: the old point is applied, however old. Only if it is switched on by page or HTTP; by MQTT nothing is applied | 0x42026bc4 keeps the waiting point | search again when switched on | R |
| B33 | User lowers the setpoint during an early start (optimum start): it is raised again at the next check | 0x42026214 | no early start for this point after a user change | R |
| B34 | Early start by the full `maxPreheatMin` after a restart | 0x42026214 uses the room temperature 0.0 before the first value | wait for a valid value | R |
| B35 | Time zone changed: the next point comes at the wrong hour, once | 0x42026bc4 keeps the point calculated with the old zone | search again | R |
| B36 | Schedule entries out of time order never run | 0x42026bc4 takes the first entry that is not past | sort when loading | R |
| B37 | A hold with a duration never ends while the clock is not set | 0x4201aadc | count by uptime until the clock is valid, in seconds (90 days do not fit into 32-bit ms), and save the remaining time | R |
| B38 | `/hold` answers "OK" in mode Cool, but nothing happens | 0x420309fc ignores the refusal of 0x4201abe8 | return an error | R |
| B159 | A hold that starts 0 to 20 s after a point loses the point: 06:00 = 21, before it 16; "away" for 10 min at 06:00:03 ends with 16, and that stays **until 22:00**. A boost then gives 18 instead of 23. A Home Assistant automation at the full hour always hits this. A setpoint sent in that time is overwritten by the point | 0x42026bc4 applies a point only at its next check, every 20 s; 0x4201abe8 keeps the setpoint of before the point as the one to put back, and 0x420270dc looks only for points after the start of the hold | apply a point that is due before a hold or a setpoint is taken, and in the first pass after its time | R. 3.0.1.a: same (0x4201ad40, 0x420270b4) |
| B173 | Power cut within 5 s after a hold has ended: the hold is gone, but its target stays, for example the 16 °C of Away, until the next schedule point, or for good without a schedule. The same if a new hold replaces it. Within 5 s after the start of a hold: the target is still the old one, and the first check then ends the hold | 0x4201a9e8 writes the end of the hold to `ot-hold` at once (0x4201a918), but the target only with the settings, 5 s after the change (0x4200ee68 only marks it). At the start both are taken as they are; 0x4201aadc ends a hold whose value differs from the target | write the target first, then the hold, both at once | R for the end of a hold (whole image, schedule off, target 20, Away): cut 2 s after "off": 16 and no hold after the start; cut after 10 s: 20. Start and change of a hold: C |
| B174 | A setpoint sent during a hold is lost if the hold is ended or replaced within the next second. Boost to 22, before it 20: a Home Assistant script sends 24.5 and then "off", and 20 stands. A new boost gives 22 instead of 26.5 | Only 0x4201aadc, once a second, sees that the setpoint is no longer that of the hold. 0x4201aaa8 ("off") and 0x4201abe8 (new hold) do not look and put back the old value | compare at once: a setpoint from outside ends the hold | R. 3.0.1.a: same code (0x4201ac34, 0x4201ac00, 0x4201ad40) |
| B185 | After a reset or a restore without a restart the old learned values come back with the next hourly save. Seen for the warm-up rate `learnM0`: 45 before `/reset-config`, 30 after it, 45 again after the save; a restored 60 becomes 45 the same way, is not used while the unit runs, and stays only if it restarts within the hour. A restored `learnFad` is lost at once if the file also brings another `flowAtDesign`; the same file a second time keeps it | the settings are read into the control only at the start (0x4202be6c); 0x4202c34c writes all five from there every 3,600,000 ms (`learnFad`, `learnM0`, `learnTflow`, `learnOpv`, `learnDemandH`). Related: B77, "Reset learned values". `learnFad` with another `flowAtDesign`: 0x4202c34c clears it in the next pass, wherever the change came from | when the setting is changed from outside, the control takes it over; a `learnFad` from the same file as the new `flowAtDesign` stays | R for `learnM0`, C for the other four. `learnFad` with another `flowAtDesign`: the clearing R, the way through a restore C. 3.0.1.a: not looked at |

### B148 After a clock change the end of a hold can put back the wrong value
- **Trigger:** schedule on, the clock changed between the last point and the end of a hold, and the hold ends between 00:00 and 01:00 (summer time began) or 23:00 and 24:00 (it ended). Also at a point in the missing or repeated hour.
- **Result:** wrong setpoint until the next point. Example: target 21, point Sun 22:00 = 16, hold from 29 Mar 12:00 to 30 Mar 00:30: 21 comes back instead of 16.
- **Cause:** 0x420270dc goes back in steps of 86,400 s, so a point can count for the day before or after; today's entries are compared by hour and minute only.
- **Fix:** count the days on the calendar, and accept an entry only if its Unix time is not later than now.
- R. 3.0.1.a: same (0x42026dd8).

## 5. Web page, API, MQTT, screen, other

3.0.1.alpha: B40 is fixed; B95, B104 and B105 are corrected; B41, B43, B47, B49 to B62, B64, B88, B89, B91 to B94, B96 to B103, B106, B115, B126 to B130, B132, B133, B135 to B138 and B141 are the same; B153 is fixed (B60 for MQTT and WebSocket code); the others were not compared.

| ID | Bug | Cause and place | Fix | Evidence |
|---|---|---|---|---|
| B40 | `ierr` in `/api/set` and `/pid-ierr` sets the integral to a random value, not to the one sent | 0x420321c0, 0x4202d14c: the callback reads a local variable that was never set | use the parsed value | R |
| B41 | `outsideTemp` in `/api/set` is ignored, the answer is OK | the receiving function 0x42121780 is empty | store it like the MQTT value | R |
| B42 | Broken or cut JSON is applied up to the error | POST wrapper 0x42032ec8 and the handlers behind it | parse completely first, then apply | R |
| B43 | Errors of the request are answered with 500 instead of 400 | the POST wrapper 0x42032ec8 ignores the status set by the handler and passes 0 (call at 0x4203329b) | pass it on | R |
| B44 | Tile "Outside" shows 0 °C if the source is not the boiler | `app.js`, tile `#tvOut`: uses `outsideTemperature` (ID 27) | use `outsideTemp` | C; T3#47, T3#41, T1#77 |
| B45 | Tile "Flow" and the CH setpoint row show the upper limit | `app.js`, tile `#tvFlow` and row `rowSet`: both use `boilerUpper` | as in 3.0.1.alpha: tile "Flow" = measured flow (`chTemp`), row "CH setpoint" = setpoint sent now (`chTarget`, "off" at 10 or less); `/system-status` must send both, in 3.0.0 it sends neither | C, P; T1#80, T1#89 |
| B46 | Manufacturer code 255 is shown as a fault | `forms.js`, System, row `faultCode`: red if the code is not 0 | test the fault flag | C; T3#41 |
| B47 | Page says pushed values expire after 15 min; it is 120 s (room: sensor failure; outside: only shown as lost) | 0x4201f504, 0x4201f878 | one value for both | R; T3#41 |
| B48 | "Sensor fault change threshold", "sensor fault count ignore" and `mqttTimeout` have no effect | stored by `/save-config` (0x420312b8) as `OwFaultThrsh`, `OwFaultCntIgn`, `mqttTimeout`; no code reads them. The external sensor (0x4202a5b4) and the MQTT client (0x42019ccc, always 10 s) are the places that should | implement as the page describes them, or remove. The default 200 ms of `mqttTimeout` is too short to be used as it is | R, `mqttTimeout` C |
| B49 | MQTT `tempSource` = 2 or `Bluetooth` erases the sensor address; saving Bluetooth without an address stores the text `null` | 0x4202ca84 stores whatever address it gets; called from 0x4201e19c (MQTT) and 0x42031d98 (`/save-sensor-config`) | keep the address; refuse an empty one | R |
| B50 | Climate entities stay "available" when the thermostat is off | 0x42019ccc: no last will; `~/avail` not retained | last will `offline`, retain | C |
| B51 | MQTT outside entities are "unavailable" unless the room value also comes by MQTT | 0x4201b7b0: `mqttSensor` covers both | own key for the outside value | R |
| ~~B52~~ | ~~After changing "ID in topics" commands do not arrive until the next reconnect~~ | Withdrawn: 0x42019a34 sees the change in the next pass and breaks the connection itself; the library connects again after 10 s and subscribes to the new topics. What is really wrong (outside temperature, schedule): B141 | - | R |
| B141 | After changing "ID in topics" two commands are still heard on the old topic only. The outside temperature until a restart; control goes on with the last value (B06). `schedule`, and with it the schedule switch in Home Assistant, while the schedule is off; if it was never on since the start, until a restart | 0x4201f878 remembers the old setting in one `static` for both value objects: the room value comes first, the outside value then sees no change. 0x42026bc4 renews the schedule's topic only while the schedule is on, and its first pass takes the setting it finds as the old one | renew all topics together | R. 3.0.1.a: outside temperature same, schedule not compared |
| B153 | Web password set, page opened with Chrome or Edge: the text `{"error":"unauthorized"}` instead of the login page. Who types `/login` gets in | 0x4203c714 reads `Accept` into 128 bytes and takes "does not fit" for "wants no HTML"; Chrome sends 145 characters (version 159, measured), Safari and Firefox about 63 to 110 | a header that was cut still counts | R. 3.0.1.a: fixed (0x4203d154) |
| B53 | "Heating Manual Mode" is announced with min = max = 10 °C | 0x4201d9b8 runs before the boiler limits are known, later only on a settings change | announce again when the limits change | R |
| B54 | 74 discovery messages after every setpoint change | main loop 0x4200f098 sets the flag on any settings change | only if a discovery message changed | R |
| B55 | Boiler lost: numbers are sent as `""`, binary values too | 0x4201c324 | `null` | R |
| B56 | `max_modulation` is cut to 8 bits (256 = 0) | 0x4201e19c | refuse values outside 0..100 | R |
| B57 | Schedule topic is not sent when only the text changes | 0x4201c324 | send on change | R |
| B172 | Home Assistant, sensor "Fault Flags": with a fault it stays "unknown" and the log gets an error ("...it has the non-numeric value..."), so the text is missing just when it is needed | 0x4201eb30 announces every sensor with `suggested_display_precision`, and this one with `state_class` `measurement` too; Home Assistant then expects a number. The state is a text, such as "service required, low water pressure". It is the only text among the sensors | leave both keys out for this sensor; name, unique ID and topic stay | R: the announcement. Home Assistant 2026.12.4 with the same announcement, sent by our program: error and "unknown"; without the two keys the text is shown. 3.0.1.a: same (0x4201ec88) |
| B175 | MQTT over TLS: a retained message of more than 6,144 bytes on a command topic (in practice `config` with a long schedule) ends every connection right after the login, until somebody deletes it at the broker; no values reach Home Assistant. A server whose certificates come in one record above 6,144 bytes is refused | `MBEDTLS_SSL_IN_CONTENT_LEN` is 6144 (0x420c65a0, compared at 0x420c57a4 with 0x1800); TLS allows records of 16,384 | the default, 16384; the buffer lies in PSRAM | C for the limit. What follows was seen only with our own client, built with the same option, against Mosquitto; the original was not run. 3.0.1.a: same limit |
| B183 | MQTT: a command that the broker has kept ("retained") is carried out again at every login, also months later and after every short loss of the Wi-Fi. A kept `mode` `off` switches the heating off each time; a kept target replaces the present one and ends a boost; `config`, `schedule`, `chmax` and the others the same. Only a sender that sets "retain" leaves such a message; Home Assistant's own card does not | 0x4201a13c hands on topic and content; the mark in the event (offset 0x2c) is never read | ignore kept commands and say so in the log; `iterm` stays as it is (decision 72) | C. 3.0.1.a: not looked at |
| B184 | MQTT: a kept `temperature` or `outside_temperature` counts as fresh at every login. The sensor may be dead for days: the room value lives 2 min more each time, the outside value stays for ever | as B183 (0x4201a13c); 0x4201f5bc stores the value with the time of its arrival | take a kept value only while none has come since the start (decision 72) | C. 3.0.1.a: not looked at |
| B58 | The first touch on a dark screen also presses the button under the finger | 0x42015cc4, 0x420155d4: wake-up and press use the same event | swallow it until release. The reset buttons ask nothing, so this can reset the device | C; T1#30 |
| B59 | "Display off" is ignored if the off time is 0 | 0x42015d58 | switch off anyway | C; T1#4 |
| B60 | Setpoints by MQTT and WebSocket (`c_target`, `w_target`) are not checked against the announced range | 0x4201e19c, 0x4202e290 | limit to min..max | R |
| B61 | `cool` can be sent as `mode` although it is not in the announced `modes` | 0x4201c324, 0x4201d9b8 | keep both consistent | R |
| B62 | Pushed values: a change of more than 50 % is dropped once, so outside 1.0 -> 1.6 °C is ignored; below 0 °C nothing is ever dropped | 0x4201f5bc | limit in kelvin, not percent | R |
| B63 | External 1-Wire sensor: the power-on value 85.0 °C is taken as a reading | 0x4202a5b4 accepts -55..125 | drop 85.0 unless the neighbouring values fit | R |
| B64 | A pushed room value counts as fresh again for 2 min when it is 49.7 days old | 0x4201f504: age by `millis()` only | latch "expired" until the next value | R |
| B65 | Settings and OpenTherm task share variables without a lock: one control pass can see half of a change (manual mode, old setpoint) | written in 0x4202c34c, read in 0x420215d0 | copy under a lock | C |
| ~~B66~~ | ~~OpenTherm statistics: percentages above 255 wrap~~ | Withdrawn: 0x42021918 does cut the result to 8 bits, but a counter never exceeds the number of requests, so 100 % is never passed | - | - |
| B67 | Bluetooth page: the chosen sensor is lost if the page closes by time-out or restart | 0x42016c04, the menu button of that page, is the only place that saves it | save on selection | C |
| B80 | DATA-INVALID answers for IDs 18, 25, 26, 28, 32 are sent to the page and MQTT as a real 0.0 (pressure 0 bar, flow 0 °C) | 0x420206a4 | "no value" | R |
| B81 | OpenTherm log lines lose leading zeros (`T0300` instead of `T00000300`); the OTGW format has always 8 digits | `%04lx` in 0x420202ac, 0x420215d0, 0x4201b3b8 | `%08lx`, together with B20 | R |
| B82 | The hot-water boost lowers a setpoint above 60 °C to 60 for an hour | 0x420212d8 | send the higher of the two | R |
| B83 | A boiler that was silent for 49.7 days (switched off over the summer) counts as connected again for 1 min, and CH is requested | 0x420210a8: age by `millis()` only | latch "lost" until the next answer | R |
| B88 | Screen: after a start with the target at its lowest value (heating 5.0, hot water 30) the page shows `00.0°C` until the value changes | 0x42015370: the text is written only by the ring's event, and that is sent only if the ring moves; it starts at its minimum | write the text in every refresh, as for B86 | R |
| B89 | Screen, System info: the Bluetooth packet loss is never shown. 0 %: nothing behind the colon; 3 %: `87%E packet loss:`; 40 %: `87%abled` | 0x42018fff adds the number to the address of the text `"\nBLE packet loss: "` (`"text" + int` in C++) | convert the number to text first | R |
| B91 | Home while "Offline": changes of target and mode are kept without a word and sent at the next connection, even hours later; they overwrite what was set meanwhile | `app.js`: `DL.ws.send` puts them into `queue`. The dial has a `locked` state for this, never used; the hold buttons are blocked while offline | set `locked` while the connection is lost, queue nothing then | P |
| B92 | A number the firmware does not take is answered with "Saved" and stays on the page until the next load: an empty field, 11 to 100 in "Readings to tolerate" (the page offers 100, the firmware takes 10), 0 in "Fallback CH setpoint". Other numbers outside the printed range **are** stored, e.g. CH min 95, `curveOffset` 500, `pidKp` -1 | `forms.js`: `saveAll()` never looks at `min` and `max` or at an empty field | check before sending, show the range at the field; range 0 to 10 | R, P |
| B93 | Every error on Home is called a boiler fault: "Boiler fault: Sensor error", "Boiler fault: MQTT error: ..." | `app.js`: fixed words before `c_error` | show `c_error` alone; the boiler's own errors already start with "Boiler" | P |
| B94 | Unknown values look like measured ones. System: "0 s ago" while the sensor has never answered, "Boiler max setpoint 0°C" if the boiler does not report it. Hybrid: "0 min", "0%" before there are any figures | 0 means "not known" in `boilerMax` and, with `sensorState` "Waiting...", in `sensorLastSeen`; `/algo-state` sends `null`, and `forms.js` calculates with it (`Math.round(null)` = 0) | show "–" in these cases | R, P |
| B95 | Next schedule change, and the end of a hold, are shown in the time of the phone, not of the house: "21.5° at 17:00 tomorrow" instead of "16° at 22:30" | `app.js`: `DL.nextSlot`, `fmtUntil` use the browser's clock and zone | as in 3.0.1.alpha: date and time in `time` of `/system-status`, page calculates with it | P; hold read |
| B176 | Home, next schedule change: names a point that is not the next one, or that never acts. Monday 06:30: with "7:05" and "22:00" it says 22:00; "07:05" without a value and "25:00" are named although the thermostat skips them; a point whose time was emptied on the page Schedule is named without a time on the day before. The first three only from HTTP, MQTT or a restored file | `app.js`, `DL.nextSlot`: sorts the times as text and checks neither time nor value; the thermostat reads numbers, skips what does not fit and does not sort | the thermostat sends the point it waits for, the page shows that one | P with the page's own function; what the thermostat skips: R. 3.0.1.a: same sorting, no check |
| B96 | Bluetooth thermometer picked, then "Discard": the page goes on showing the discarded address, and the next save of the source as Bluetooth stores it | `forms.js`, page Room sensor: `pickedAddr` and the text are not reset by `discardAll()` | reset both | R, P |
| B97 | After "Reset all settings" or "Restore" the page still shows the old settings | `forms.js`: both handlers do not load again | reload the page | P; restore C |
| B98 | Help texts name wrong defaults: brightness 200, dimmed 10, screen off 0 (real: 255, 150, 60). "Member ID: 0 = default", but the default is 255. "OpenTherm frame publishing" names the topic `~/ot`, the firmware sends to `~/otlog` (03d) | `forms.js`, page System | correct the texts | R |
| B99 | Time zones as of January 2023 (tzdata 2022g). By tzdata 2026f the hour is wrong for all or part of 2027 in Cairo, Casablanca, El Aaiun, Asuncion, Vancouver, Edmonton, Inuvik, Yellowknife, Winnipeg, Rainy River, Nuuk/Godthab, Scoresbysund, Casey, Vostok, Almaty, Chisinau (2 hours a year), Havana (until 14 March 2027; one rule cannot express it, so it stays wrong until then); the schedule runs an hour off there (Casey 3) | `tz-data.js`; the page sends the rule, the firmware only applies it | newer table. A stored rule changes only when the schedule is saved again | C: compared with tzdata 2026f |
| B100 | Each return to the browser tab while a request is under way adds a poll loop for good (3 requests in 8 s became 10 after four quick changes); load for the device until the page is left | `app.js`: `DL.poll` clears the timer, not the running round | ignore the end of an older round | P |
| B101 | Schedule editor: typing "11" as the hour gives 01, because the row is sorted away after the first digit and loses the focus. The same time can be entered twice, then only the first one counts. An emptied time is saved as `""` and never runs | `schedule.js`: `change` of the time field sorts and draws again at once; `addSlot()` and `change` check nothing | sort when the field is left; refuse a time that exists; an emptied field gets its old time back | R, P |
| B102 | "Copy day to": a tap on the name of a day does nothing, only the small box reacts; the boxes have no name for screen readers | `schedule.js`: a `<label>` around `dl-checkbox`, which a label cannot operate | handle the click on the row, `aria-label` on the box | P |
| B103 | Room sensor, MQTT, on a phone: the end of the topic is cut off and cannot be scrolled to (text up to 612 px, card up to 374) | `forms.js`: `#mqttTopicHint` cannot break. Chrome and Safari (WebKit); in Firefox our page without the correction does not show it | `overflow-wrap: anywhere` | P |
| B104 | Heating curve: with a handle at a limit, one step changes the whole curve. Offset 54, slope -1.2, CH max 65: "up" on the cold handle gives 47.3 and -0.75, so 6.7 °C **less** at 0 °C outside | `curve-editor.js`: `_flowAt()` returns the limited value, `_apply()` draws the new line through it | as in 3.0.1.alpha: the handle stands where the line meets the limit | P |
| B105 | Boiler lost: flow, flame, pressure and outside on Home stay at the last values and look current | `/system-status` goes on sending them; `app.js` does not look at `otStatus` | tiles with values of the boiler pale while `otStatus` is "No connection". 3.0.1.alpha: all four while it is not "OK", so also at "Fault", when they are current | R, P |
| B106 | Dial while cooling: four dots instead of the snowflake before "Cooling" | `diyless-dial.js`: the status symbol is drawn filled without its line; the snowflake has only lines | draw it with the line, as on the mode button | P |
| B114 | Hot-water page of the screen always says "Heating", also while hot water is off | the label (variable 0x3fca823c) keeps the text of its creation (0x4203f224); the refresh 0x420183b8 sets only the one on the heating page. The web page says "Off", "Heating" or "Idle" there | same words from the same state | C, R |
| B115 | "+" or "-" on the screen held down: one more step after the finger is lifted | 0x42016348, 0x42016420 (heating), 0x420167dc, 0x42016880 (hot water) react to `LV_EVENT_LONG_PRESSED_REPEAT` and to `LV_EVENT_CLICKED`, which LVGL also sends after a long press | on `CLICKED` step only if no repeat came since the press. `SHORT_CLICKED` alone would lose presses of 0.4 to 0.5 s | R heating, C hot water |
| B116 | Long status lines on the screen lose both ends, e.g. "MQTT error: Bad username or password (CONNACK 5 NOT_AUTHORIZED)", or a boiler error with several flags: the code number is outside the screen | 0x420183b8 writes the text into a label (variable 0x3fca8270, made in 0x4203f224) that is centred and as wide as its text: 1,062 px with all flags | width 400, `LV_LABEL_LONG_SCROLL_CIRCULAR` for longer texts | R |
| B178 | Page Schedule on the screen: a point without a time shows `Text`, one without a value `null °C`. A time emptied on the web page is stored as `""` and should give a row without a time (concluded, not run) | 0x420183b8 builds a row for every entry: without `t` it passes no text to 0x42014bec, so the label keeps LVGL's first text; a `v` that is no text is printed as JSON (0x42017e30) | `--:--` and `-- °C` | R for the two texts, cause C. 3.0.1.a: same code (0x42018510) |
| B180 | Page Schedule on the screen, delete button: of several points with the same time the first one goes, not the one that was tapped. 06:00 with 20, 21 and 22, second row tapped: 20 goes. A row without a time cannot be deleted. Two points with one time are easy to make, because "Add" does not replace one | 0x420181c8 takes the text of the row's time label and removes the first point of the day whose `t` is the same (0x42016f48) | remove the entry that belongs to the row | R. 3.0.1.a: same code (0x42018320) |
| B179 | System info on the screen, line "Setpoint:": `Undefined` during every hold and for up to 20 s after a start or a point, although the next point is known | 0x42026530 shows the inner state "search" of the schedule; 0x42026bc4 sets it in every pass of a hold and looks for the next point only every 20 s | look for the point at once, also during a hold. In mode `cool`, where no point acts, `Undefined` may stay | R before the first look; hold: C. 3.0.1.a: same (0x42026744, 0x420270b4) |
| B117 | A Bluetooth thermometer that has been silent for 49.7 days counts as good again for its age limit (90 to 480 s, connected 240 s), with its old value | 0x4203b648: age by `millis()` only; 3.0.1.a: same function | latch "failed" until the next value | R |
| B118 | A Bluetooth thermometer that never answers is never reported as failed, so "keep heating on sensor failure" does not act and no message appears | 0x4203b440 clears the start limit of 180 s just before 0x4203b4e4 tests it; 3.0.1.a: same | test first, then clear | R |
| B119 | A thermometer with stock firmware that is first heard 24.9 to 49.7 days after a start, or chosen again after more than 24.9 days, is not read for up to 24.8 days, without a message | 0x4203b130, 0x4203b409: signed test of an old or empty "next read" time; 3.0.1.a: same | a flag instead of a time | R |
| B161 | A Bluetooth thermometer whose sensor chip has died is never reported. pvvx firmware up to 4.7, so also the recommended 4.6, then repeats its last packet for ever. Its old value stays good; if that is below the target, heating stays on | 0x4203a7fc renews the age with every packet, also if the packet counter (last byte but one) has not moved | count the age from the last change of the counter; the longest pause pvvx allows between two values is 250 s, so 480 s is safe | R for the thermostat: same packet for 6 h, still good. C for the thermometer (pvvx v4.6 and v4.7, `sensors.c`, `ble.c`). 3.0.1.a: same function |
| B162 | The same thermometer, chip dead since its start: it sends 0.00 °C and 0 % humidity, and the thermostat heats for a room of 0 °C | 0x4203a8d0 takes every value | 0.00 °C together with 0 % is no value | R for the thermostat, C for the thermometer, as B161. 3.0.1.a: same function |
| ~~B163~~ | ~~Thermometers that send BTHome v2 are ignored without a word~~ | Withdrawn: a missing format, no fault. 0x4203a8d0 knows only service data 0x181A with 15 bytes and Xiaomi's 0xFE95; pvvx sends BTHome v2 (0xFCD2) by default since 4.7 (June 2024), and an update to 5.8 or newer can switch a working thermometer to it. Fits T3 no. 7, T1 no. 8. Ours reads it: `features/F12-more-thermometers.md` | - | R; the default in the sources of pvvx v4.6 (custom) and v4.7 (BTHome). 3.0.1.a: same function |
| B124 | Stock-firmware Bluetooth thermometer: a scan started within about 0.5 s after a read can stop all Bluetooth reading until a restart; new scans are refused | the stop after a good read (0x4203b3a5, 0x4203b06c) clears "listening" but not the scan mark at +0x29; 3.0.1.a: same functions | do not stop the stack during a user scan, or end the scan with it | R with a stand-in for the Bluetooth stack; not seen on hardware |
| B126 | Home sends a boiler setpoint nobody chose. (a) Target changed, "Manual" tapped within 2.5 s: the dial shows 60.0 although the thermostat has 50.0, and "+" sends 60.5. (b) Heating set to manual elsewhere while a finger drags the ring: lifting it sends `c_target=60` | `app.js`, `DL.bindDial`: after any own change all targets from the thermostat are ignored for 2.5 s, also those of another mode; `diyless-dial.js` then takes its built-in 60 | hold back only the target of the changed mode; show "–" and take no input until the new mode's target has arrived; a change of mode ends a drag without sending | P |
| B127 | Dial, end of a drag. Held still for more than 2.5 s: the next message moves the knob back under the finger, and lifting it sends the old target (24 chosen, 18 sent). Mode set to "off" elsewhere during the drag: the value is still sent and counts later. The right mouse button sets the target too | `diyless-dial.js`: `_onUp` always sends, `_pointerDown` does not look at the button; `app.js`: 2.5 s since the last movement | no target from a message while a drag is on; see B126 for the mode; main button only | P |
| B128 | "Schedule saved" cannot be read (page left 6 ms later), and the editor jumps to today | `schedule.js`: `location.reload()` right after the message | read again and draw in the same page | P |
| B188 | Schedule: a page that was left open undoes, without a word, what was changed meanwhile. With only the switch or only the time zone changed on it, "Save schedule" puts the old week back: points set on the thermostat's screen or by MQTT are gone. With only a point changed on it, a schedule that Home Assistant has switched off is on again | `schedule.js`, click handler of `#skdSave`: the payload is always `skd_en`, the complete `skd`, and `tz_id` with `tz`, as loaded with the page. The firmware takes each part alone and leaves the others | send only what was changed on this page; if the week was changed in both places, ask which one counts (decision 73) | P with a simulated thermostat: page loaded, change made by another request, one part changed on the page, saved; all three cases as described. 3.0.1.a: same file |
| B129 | Thermostat without power or Wi-Fi: Home goes on saying "Online" with the last values, and a change looks accepted, because nobody closes the connection | `app.js`, `DL.ws`: only `onclose` and `onerror` count; nobody misses the message that comes every 5 s | no message for 12 s = lost: open a new connection, "Offline" | P with a simulated thermostat that stops sending |
| B130 | Sign in: every error is "Wrong password", also 500 or 400 ("Invalid body", if the request does not arrive in one piece) | `app.js`: only 429 is told apart; 0x4203cdac | 401 as now, else "Sign-in failed — HTTP 500" | P, C |
| B132 | Screen, page Room sensor, source Bluetooth, no thermometer stored: the menu button stores the first address found, so a look at the page can hand the control to a neighbour's thermometer. After a new scan it stores whatever now stands in the line chosen before | 0x42016c04 stores the text of the list field whenever the page is left with the menu button; a new scan (0x42014b0c) empties the list but keeps the line number | store an address only when it was tapped (together with B67); show the stored address, not a line number | R, C |
| B133 | Screen, "Dim brightness": while the finger moves the slider, knob and number follow only every 350 to 490 ms | 0x4201910c runs the page only in every 7th pass if the brightness is below the normal one; the preview of the dim value counts as dimmed | run it in every pass while a finger is on the screen | R |
| B134 | Screen, list of Bluetooth thermometers. Open while another one is found: the list goes empty or shows rubbish. A tap on its lower edge chooses an empty line after the last one | `lv_dropdown_add_option()` moves the text in memory, the open list keeps the old address; the list starts with `""`, which LVGL counts as one entry (both in 0x420183b8) | add new addresses only while the list is closed; start with `lv_dropdown_clear_options()` | R, C (LVGL 8.4) |
| B140 | Screen, WiFi page: a new scan takes the choice back. Third network tapped, password typed, round arrow: the field shows the first name of the new list, the password stays, and OK stores **another network with this password** and restarts. The thermostat is then off the network | 0x420183b8 fills the list again with `lv_dropdown_set_options()`, which sets the choice to line 0 | choose the name shown before again; if the scan did not find it, keep it in the list | R: "Garage" and `abc` entered, `Neighbour`, `abc` stored |
| B167 | Screen, WiFi page: "WiFi settings updated." appears and the unit restarts also when the network could not be stored | 0x42033fe4 writes the result of the storing only to the console and returns nothing; 0x42015554 then shows the text and restarts | return the result; on an error say so and do not restart | C. 3.0.1.a: same (0x4203466c, 0x420156ac) |
| B168 | Screen: with a wrong password or a network that is not found, the bar says "WiFi: connecting..." for ever. The reason is known, but only the console gets it. The set-up page does name it | 0x420342f0 prints "Disconnected (reason %d)" and keeps nothing; 0x4201513c only looks whether there is an address | keep the last reason; 201: network not found, 15 and 204: check the password | C. 3.0.1.a: no such text either |
| B170 | Screen, WiFi page: OK before the first network was found deletes the stored network. The page says "WiFi settings updated.", the unit restarts and opens the set-up network. It happens while no network is in range (the router restarts), or with a tap in the first seconds of the search | 0x42015554 takes the chosen line of the list, one empty line until names are found, and 0x42033fe4 stores it (0x42033d14) without a check; "WiFi reset" (0x42033db0) deletes with the same call and two empty texts. The set-up page refuses an empty name (`missing ssid`, 0x42034fb4) | with an empty name store nothing, do not restart, and say why | R: the empty name is stored; C: the set-up network after the restart. 3.0.1.a: same (0x420156ac, 0x4203466c) |
| B171 | Screen, WiFi page: OK with an empty password for a protected network stores it without a try, in place of the working one, and says "WiFi settings updated.". After the restart the unit cannot join. The first network found is chosen by itself, so one tap on OK is enough, and it is often the own one | 0x42015554 passes on the text of the password field without a check, 0x42033d14 stores it. The kind of encryption is known from the search, but the screen does not show or use it. The set-up page takes an empty password too (0x42034fb4), but it tries the network at once and says "Incorrect password" | if the search says that the network needs a password and none was typed: store nothing, do not restart, and say why. Open networks as now | C. 3.0.1.a: same (0x420156ac, 0x4203439c) |
| B142 | After an update of the STM32 the UART's wake-up threshold (3 edges) is not set again, until the next restart. No harm is known, because GPIO 11 also wakes the unit by its level | 0x42029e04 removes the driver, which resets the registers, and sets the UART up again with 0x42029b00; `uart_set_wakeup_threshold` is called only in the set-up 0x4202a280 | call it after the update too | R for the calls. 3.0.1.a: same |
| B143 | Console: `wifi set MyNet`, with the password forgotten, stores a network called "set" with the password "MyNet" and restarts; the unit is then off the network. The same with `wifi reset now` and `wifi scan now` | 0x42027938: three words are always network and password, which is meant for the short form `j <ssid> <pass>` | three words that start with `wifi set`, `wifi scan` or `wifi reset`: print the usage text | R. 3.0.1.a: same (0x42027bc0) |
| B135 | A message box covers "Discard" and "Save changes": for 5 s after "Save failed" (3 s after "Saved") a click there does nothing. Phone and computer, page scrolled to its end | `device.css`: `#toasts` lies 84 px above the lower edge, over everything else, and takes the clicks | `pointer-events: none` for the boxes | P |
| B136 | A field changed while a save is still running counts as saved: Kp 12 stands on the page, the save bar goes away, and 12 was never sent | `forms.js`: `saveAll()` takes over all changed fields after the answer, not only those it sent | take over only the values that were sent; the rest stays a change | P with an answer after 1.5 s |
| B137 | Heating curve: the warning "No outside temperature ... heating stays off" is missing in the cases where the curve really has no value although the boiler sends one: value moved less than 0.1 °C in an hour (message 27 is given up then), or exactly 0.0 °C. The other way round it appears when another source is only picked on the page and not saved, although heating runs | `forms.js`, page Heating: judges the source picked on the page by `outsideOtTemp` or `...Connected`, never `outsideTemp`, the value the curve gets | show it if the stored algorithm is the curve and `outsideTemp` is `null` | R, P |
| B138 | Keyboard only: on Schedule and the settings pages the menu cannot be opened. The tab bar has one stop, "Menu"; Enter and Space do nothing there, and an arrow key opens Home or Hot water at once | `diyless-kit.js`: `tabKey()` knows the arrow keys only and selects at once; `dl-tab` has no key handler | each tab a stop, Enter and Space open it | P |
| B156 | System, "Restore…": after "Cancel" in the question, or after "File too large", choosing the same file again does nothing, without a message, until the page is loaded again or another file is chosen | `forms.js`, page System, `change` handler of `#restoreFile`: `e.target.value=''` stands only at its end, the two early returns skip it. The field still holds the file, so the browser reports no change | empty the field right after reading `files[0]` | P. 3.0.1.a: same |
| B160 | Computer: number fields cut off allowed values. Ki 0.003, 0.005 and 0.008 lack part of the last digit (5 px), Kp 12.75 too, the sensor offsets -6.25 and PID integral -14.9 by 1 px, longitude -179.9999 in its wider field by 5 px. `hysteresisTop` and `hysteresisBot` cut off -0.15, the default of the second one, by 1 px; in Firefox its minus is not visible while the field has the focus. Display only: the right value is stored and sent | `device.css`: `input.num` is 64 px wide; padding and border take 18 px and the browser's arrows 15 px more, which leaves 31 px | wider fields (92 px for the narrow ones), or no arrows: `appearance: textfield` | P: Chrome, 1280 px wide, `scrollWidth` greater than `clientWidth`, and picture. 3.0.1.a: same |
| B169 | Schedule on a narrow phone whose browser shows AM/PM: the row of a setpoint is wider than its card, and "Delete" is cut off. 360 px wide: the card ends at 344, the button starts at 332 and nothing of the bin can be seen, so a setpoint cannot be deleted. 320 px: "+" is cut too, and with a 24-hour clock the bin | `device.css`: `.slot` is a flex row that does not wrap, and the card hides what sticks out | `flex-wrap: wrap`, or a narrower time field | P: Chrome and Firefox on a computer; the time fields of real phones may be narrower. 3.0.1.a: same page code |
| B157 | POST requests answer 200 "OK" although a value was left out: `/save-config` with a number as text (`"35"`), a number outside its limits, or `webAuthEn` without a password; `/save-sensor-config` with an unknown `mode`; `/api/set` while another sensor source is chosen, or when the value is dropped as a jump. `/hold`, `/algo-action`, `/save-member-id` and `/save-max-mod-level` do refuse with a text | 0x4201f5bc returns whether the value was taken, 0x4202c0ec drops that; 0x420138c0 reports an unknown source name, 0x42031d98 answers "done" all the same; 0x420312b8 skips a field without a word | 400 with the name of the field for a value that cannot be taken; a text for one that is not needed now | R |
| B158 | `/hold` with `minutes` as a text or with a decimal point (`"120"`, `30.0`; Home Assistant sends the value of a number field as `30.0`) answers "OK" and takes the default time: a boost of 30 min lasts 60, and "away" for 120 min **never ends**. `temp` as a text (`"24"`) is dropped too: + 2 K instead of 24 °C. `/api/set` does read numbers in texts | 0x420309fc counts every other type as "not given" | read numbers in texts and whole numbers with a point; refuse anything else with a text | R. 3.0.1.a: same (0x42030fe0) |

## 6. Hybrid

The core is identical in 3.0.1.alpha: 100 test sequences gave the same results, so B70 to B76 are still there.

### B70 No heating for hours after a short burn (`off-lock`)
- **Trigger:** a CH burn shorter than `minBurnSec`. Usual cause: a hot-water draw. A burner that goes out by itself does it too.
- **Result:** locked until dm <= -`dmRelease`, without a time limit. dm keeps counting during hot water and reaches +50. With water that stays warm: still locked after 48 h.
- **Cause:** burn tracker 0x42036428, governor 0x420366a4.
- **Fix:** a burn that ends while DHW is active is not a short burn and returns to `demand`; stop dm during DHW; end the lock after for example 3 x `minOffSec`. Dropping only the
  lock is not enough: burn-hold would then follow the hot-water temperature.
- R. Reports: T1#83, T3#51, T1#100.

### B71 "Open window" on a normal temperature step
- **Trigger:** one step of -0.19 K while CH is active, for example a sensor change. Ends after 30 min without a further fast drop.
- **Cause:** 0x42037334. **Fix:** total drop of 0.5 K instead of 0.1 K (one step of up to 0.58 K is then ignored, a room that cools by 5 K/h is still found after
  9 min instead of 3.5), and no detection for 5 min after a change of source; a running pause ends with it.
- R. Reports: T1#98.

### B72 Trim winds up while no heat is requested
- **Trigger:** idle, coasting, heating limit, open window or heating off with a room that is slightly too warm.
- **Result:** the trim falls to -`trimAuth`; the next heat-up is about 8 K too cold and recovers with 0.7 K per hour.
- **Cause:** the inhibit passed to 0x420361d0 does not cover these states. **Fix:** while nothing is requested the integral falls to 0 at the lowest; it stands still while heating is off.
- R. Reports: T1#78.

### B73 A setpoint rise of more than 1 K is cancelled
- **Result:** rise from 17 to 21 °C: flow stays at 50 °C. The same rise in steps of 0.9 K reaches 68 °C after 4 h.
- **Cause:** the "bumpless" preset 0x42121bf0, called in 0x420376b0, drives the integral to its lower limit, and above 1.5 K error it does not integrate back.
- **Fix:** no preset on a rise.
- R. Reports: T1#78.

### B74 Fallback PI ignores its inhibit
- **Cause:** in 0x420376b0 the condition "not inhibited or error known" is always true when it matters; the integral (0x42121c2c) goes on during hot water and off-lock.
- **Fix:** hold the integral while inhibited.
- R.

### B75 "24 h" statistics count since boot
- **Cause:** 0x42036f44 always writes to the same hourly slot; its index is never advanced. A burn interrupted by hot water counts as two starts.
- **Fix:** advance the index every hour and clear the new slot; count a burn that hot water interrupted once.
- R. Reports: T3#48, T1#78, T1#88.

### B76 Heat pump: defrost state returns 24.9 days after a defrost
- **Result:** heat is requested for 24.9 days whatever the room temperature.
- **Cause:** as B07, end time in the governor 0x420366a4. **Fix:** set it to 0 once it has passed, in every control pass: the governor returns before the test while heating is off.
- R.

### B77 Smaller ones
| Bug | Cause and place | Fix | Evidence |
|---|---|---|---|
| "Reset learned values" leaves `steadyFlow`, `opv` and `demandHours`; they are saved again | 0x42020cd4 | clear these three too, also in the storage | R, saving C |
| Editing the curve by hand doubles `demandHours` | restore 0x42037604 adds instead of setting | set it | C |
| Pulse mode `burn-hold` stays without a flame if the burn ends in the same step in which it completes `minBurnSec` | 0x420366a4 | leave `burn-hold` whenever the flame for heating is out | R |
| Any boiler with a heating maximum (ID 49) of 60 °C or less is taken for a heat pump; the ramp is then limited to 1 K/min | 0x4201ffd8 | ID 49 cannot tell the two apart: show the guess on the page, where the heat source can be chosen | R |
| Saving any setting during a calibration or low-load pulsing ends "maximum modulation 0"; a modulation limit changed in that time is overwritten by the old one at the end | 0x4202c34c; 0x42020d18, 0x42020d54 | in that time put a new limit into the saved value that comes back at the end | C; second part R |

### B139 The catch-up boost writes itself into the learned curve for good
- **Trigger:** the room stays 0.8 K or more too cold for over 20 minutes while the trim is at its limit: after a night setback, an absence, or with windows open every morning.
- **Result:** the learned design flow rises by 0.1 K a minute, up to 85 °C, and is stored; the nightly step takes back at most 1 K a day. The boiler runs too hot for weeks.
- **Cause:** 0x42037444 writes its rise to `learnedFlow`. The page promises "±1 K/day". Today the trim preset of B73 mostly hides it; without B73 it happens every morning.
- **Fix:** a temporary addition that falls again when the room is warm.
- R; the weeks in a simulated house. 3.0.1.a: same.

### B107 Calibration stores a wrong lowest temperature
- **Trigger:** "Start OPV calibration" with a boiler that ignores ID 14 and has warm water at the start; or hot water drawn during the run.
- **Result:** a wrong value is stored and survives restarts and "reset" (B77): 65 °C instead of, for example, 43 to 57, and low-load pulsing heats the water to it. Hot water can store 70, or mark a good boiler as "ignores ID 14".
- **Cause:** 0x42021148 recognises such a boiler only above 70 % for 60 s after the third minute, and tests the flame, not whether it burns for heating.
- **Fix:** count only a flame for heating, as 0x4201ffd8 does. With no value at all for a boiler that ignores ID 14, the burner starts more often.
- R with a simulated boiler. 3.0.1.a: same (0x42021300).

### B108 A modulation above 100 % counts as "boiler ignores ID 14"
- **Trigger:** boilers that send 131 or 150 % at their lowest power (reported for the Immergas Tera), with a modulation limit of 1 to 99 %, during a calibration, or with "maximum modulation 0" while pulsing.
- **Result:** calibration refused and "maximum modulation 0" off until a restart or "reset"; the page says "this boiler ignores the modulation cap". Heating is not affected.
- **Cause:** 0x4201ffd8 and 0x42021148 use the raw byte; 0x42020e28 treats more than 100 as unknown. **Fix:** unknown in all three.
- R. 3.0.1.a: same.

### B109 Calibration and "maximum modulation 0" ignore `emitterCap`
- **Result:** with a limit of 40 °C the calibration asks for 65 °C for up to 20 min, the hold while pulsing for CH max (80 °C). The page calls the limit "a hard flow-temperature ceiling applied after every control stage", for the screed of underfloor heating.
- **Cause:** the limit is applied inside 0x420366a4 only; 0x420215d0 and 0x42020d54 set the flow setpoint afterwards. **Fix:** the lower of both, if `emitterCap` is above 0.
- R. 3.0.1.a: same.

### B186 The heating limit of an outside value that is gone keeps the room 1 K too cold
- **Trigger:** Hybrid with the outside temperature of the boiler; warm outside (long mean above the target minus 3 K, the limit's default); the value is lost, and then it gets cold.
- **Result:** after 4 h Hybrid works without an outside value (`fb-pi`), but "too warm outside to heat" stays on for ever. The burner starts only when the room is more than 1.0 K below the target and stops as soon as it is back at 1.0 K, until a value or a restart comes. In the control run with a value that follows (0 °C), heating is free again within 24 h.
- **Cause:** 0x420366a4 compares the long mean only with NaN; the mean stands still when the value is lost, and 0x42036078 (valid for 4 h) is not asked. **Fix:** no heating limit while the outside value is not valid.
- R. 3.0.1.a: same. Sources 2 to 5 never lose their value in the original: they keep the last one for ever (B06), so there the limit stays with it.

### B187 A lost outside value counts as valid again for 4 h after 49.7 days
- **Trigger:** Hybrid with the outside temperature of the boiler; no value for 49.7 days without a restart.
- **Result:** for 4 h the curve works again with the outside temperature of 7 weeks ago; then the fallback returns. It comes again every 49.7 days.
- **Cause:** 0x42036078: age by `millis()` only. **Fix:** latch "lost" until the next value, as for B64, B83 and B117.
- R (valid again from hour 1,193.1 to 1,197 after the last value). 3.0.1.a: same.

## Not listed
Behaviour the vendor documents or intends (CH min keeps heating on, no time limit for "heat on sensor failure"), reports we could not confirm, and
reports that 3.0.0 refutes. Those are in `research/known-bugs.md` with their verdicts in `decisions/0003-defects-of-the-original.md`.

**One hint that only the board's drawing can settle.** GPIO 44 (BOOT0 of the STM32) and 13 (its reset) are not among the pins that keep their level in light sleep (0x420070e8; kept are 1, 11, 12, 17, 18, 43). If the STM32 resets while the ESP32
sleeps, for example after a dip of the supply, BOOT0 floats, and it could start its boot loader instead of its program: no OpenTherm until the power is cut, because a restart of the ESP32 does not reset the STM32. That would fit reports of a lost link that only a
power cut brings back (T3 no. 32, 50, 53, 58). With a pull-down on BOOT0 it cannot happen. Cure: `gpio_sleep_sel_dis()` for both pins after 0x4203967c. C for the pins; that it happens on a unit is not shown. 3.0.1.a: same.

**ESP-IDF 5.5.5** is what 3.0.0 and 3.0.1.alpha are built with (image header). Five faults of it that Espressif has repaired since and that may matter here. Read in Espressif's source, not seen on a unit. Advice: move to 5.5.7, not to 5.5.6, which has a new lock that can
block all flash writes for good (repaired in 5.5.7, `5a4a7a31b0`). The repair for B166 comes on top.
| Fault | Repair |
|---|---|
| With code running from PSRAM, as here, a flash mapping can deliver wrong bytes while another task writes or erases. The check of a new image reads that way; 0x420137cc saves settings without asking whether an update is running | 5.5.6, `3d76ced5bb` |
| `esp_restart()` resets flash and PSRAM while the display's DMA may still read; the next start can hang until a watchdog ends it. In 5.1.5 too, so in 2.2.3 | 5.5.7, `e0e1f774c1` |
| I2C: after a device that did not answer, the next transfer can report success without data. The AHT20 is protected by its checksum | 5.5.7, `1d76676c78` |
| Small allocations use up the internal memory for DMA before PSRAM; later requests of Wi-Fi or DMA can fail | 5.5.7, `aa202d1bac` |
| Bluetooth: an answer of the radio that comes after NimBLE's limit of 2 s, or twice, is taken for the answer to the next command (`ble_hs_hci.c`, `ble_hs_hci_rx_ack()`): NimBLE starts the radio anew again and again, or the unit restarts. Only if the radio is silent for more than 2 s; caused on purpose in an emulator with 5.5.5 | not in the 5.5 line; NimBLE 1.9.0 and 1.10.0 (first part: `15f6d7526`) |
