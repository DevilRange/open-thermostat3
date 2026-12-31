# F11 Taking over the original's settings, and the way back
Source: a request (2026-12-30): "when we upload the firmware it should work with the (incomplete) settings of the official one and set sane defaults for missing. Also, we need a way to go back to stock if we want to (since we have extra settings which might make it difficult or impossible)".
Builds on 03a, 4.1 (storage), F08, sections 7 and 11 (vendor's firmware, first installation). What is already right: same storage, same key names and types; a missing key means its default; the original ignores keys it does not know.

## A. Moving in: the original's settings just work
1. **Nothing to enter again:** Wi-Fi, web password, MQTT, sensors, schedule, control, learned values, hold.
   The emulator has no radio: it shows that the Wi-Fi name and password are stored and read in the same form. That the thermostat really connects is bench test B18.
2. **Missing keys** (older version, new unit, our own settings): default, and heating behaves as the original with the same storage. Every one of our extra settings has a default that changes nothing, or is a correction from the bug list. One exception since 2026-12-31: a storage with which nobody has heated gets start values for the PID (`design-decisions.md`, no. 89). One table in this file: key, default, why it is safe.
3. **Bad values:** the original checks nothing when it reads. Not a number, wrong type, text too long, or a value that cannot be used (`design-decisions.md`, no. 59; the limits of the page are no reason): the default is used, the log names the key, and the stored value stays until the user saves that setting. No value from the storage may lead to a restart, to heating
   without a limit, or to a thermostat that cannot be reached.
4. **From every version:** the keys of the 15 published versions; the old "floor mode" (03a, 4.1, 3).
5. **A unit with the PID floor patch:** its CH min was the PID's floor. This cannot be seen in the storage, so nothing is converted silently. While `pidFloor` is missing, PID is chosen and CH min is 10 or more, the Heating page shows one line: "CH min is 37 °C. If you used the PID floor patch, set this as PID floor instead."
   with the buttons "Use as PID floor" (PID floor = CH min, CH min = 0) and "Keep". Either answer stores `pidFloor`, so the line never comes back.
6. **The settings file** (`/download-config`) of the original can be restored in ours, and ours in the original.

## B. The way back: three ways, from easy to certain
| Way | Needs | When it works |
|---|---|---|
| 1. "Go back" on the update page | nothing | as long as the vendor's version is still in the second slot (until our first update from a file) |
| 2. The unit's own copy of the vendor's program, installed from a file on our page | the file `original-app.bin`, which the first installation cuts out of the full backup and checks (unit's number, checksum) | always, without a cable |
| 3. The full backup over USB, or the vendor's web flasher | cable | always, also when nothing starts any more |

**The normal way back without a cable is way 2;** the instructions name `original-app.bin` first. Way 1 is only the quick one and ends with our first update from a file.

**Before "Go back" our page says one thing about data:** "The original sends measured values to its maker until you switch that off there." It says so always, because after a reset of the settings the original's switch is on again.
Our reset does not keep that switch: a reset that leaves something behind would be a surprise of its own.

1. The first installation does not go on without a full backup that was read twice and is equal, and without `original-app.bin`. It tells the user to keep both.
2. **Our extra settings must never be in the way:**
   - A key of the original only ever holds a value that the original's own page can store. A new choice (sensor source, algorithm, mode) gets a key of its own. A check in the code: table of keys, types, limits against 03a; our own keys are listed apart.
   - **Place and space: nothing of ours in the original's area `nvs`.** It has 504 usable places. The original with every setting and 24 schedule points a day takes 335, the calibration of the radio 67, Wi-Fi data perhaps 100 [?]: next to nothing is left, and a full area means that settings are no longer saved, in ours and in the original.
     So all our own keys go to the area `nvs1` (0x7b0000, 256 KB), in namespaces of our own (`ot3` for settings, `ot3-update` for the update record). None of the 15 published versions contains its name. We use only its first 20 KB, to keep the memory for it small.
     1. **First opening:** nobody has ever used `nvs1`; it can be blank or hold old rubbish. Blank or unreadable: erase only `nvs1`, start with the defaults, never touch `nvs`. If that fails too: our extras have their defaults, the page says so for these settings only, saving them fails visibly; heating and the original's settings go on, without the "Storage error" of B144.
     2. **Two areas, one save:** a power cut can leave only one half new. No pair may be dangerous then. "Use as PID floor" writes the floor first, then CH min = 0; in between both are in force, which only means warmer water at the lowest. The control limits the floor against CH max at every pass anyway (F10, rule 1).
     3. **Resets and the settings file:** every reset of ours (page, screen, console; config, Wi-Fi and config) covers both areas as its text says. The settings file, download and restore, contains both.
     4. **Coming back after a visit to the original:** our extras of before are still there, also after a "Config reset" in the original. They act again, but not silently: at the first start after an installation from outside, Home shows one line with those that differ from their default, "In use again from your last time with Open Thermostat: PID floor 37 °C, burner protection.", with "Keep" and "Reset these".
        How it is known: ours is started as a trial without an update record of its own (the USB tool marks it "new"), or it noted in `ot3-update` before "Go back" that the user is leaving. No comparison of settings, which could raise a false alarm after a power cut.
        At the same start `pointAt`, `pointValue` and `holdLeft` are erased before schedule and hold are read: they are older than what the original did meanwhile.
     Test: what the original could save before our visit, it can still save afterwards. (Not "everything": measured with its own code, the original's area is too small for some units by itself. With 24 points a day every setting fits, 454 of 504 places, but one changed value in that schedule is not saved any more, because the new text is written before the old one is removed; the page still says "OK" and the old schedule is back after a restart.)
     Ours writes into the same area with the same library: a save that fails is shown on the page and the screen, never "OK".
   - Before going back (ways 1 and 2) the question offers "Also remove the settings that only Open Thermostat knows" (off by default: they do no harm, and are there again if the user returns).
3. **What changes for the user is said before going back,** only the lines that apply now: "PID floor 37 °C is not known there: PID can ask for less.", "Burner protection ends.", "Fallback to the built-in sensor ends.", "Boost is +2 °C for 1 hour again.", "Hybrid's open window detection is on again." (Hybrid chosen, F06 off). With a PID floor above 25 °C, the start value, and CH min 0: "Set CH min there if your boiler needs a lowest temperature. From 10 °C on, PID then goes on heating in a warm room too."
4. Directly before the restart, whenever the vendor's version is the target: `OtaMark` empty, the extra settings removed if wanted. No running hold or calibration that the original would read wrongly.
5. The question also says: "Leave the power on for a minute afterwards." The original confirms itself only 60 s after its start; if the power goes before that, ours comes back.
6. **Bootloader:** the first installation keeps the one that is there. Older bootloaders start newer programs, but ESP-IDF does not promise the opposite (bootloader.rst, "Bootloader Compatibility"), so a new one could end the way back to a vendor version built with an older ESP-IDF.
   If the old one cannot do the trial start, our version counts its own starts (F08, section 5, 8). Replacing it is a separate choice in the tool, offered only when the vendor's version was built with ESP-IDF 5.5 too.
   On the test unit it is not known which bootloader is there: no backup is on this computer. So after the backup is read, and before anything is written, the emulator starts exactly the flash content that is to be written: ours, a failed trial, and back.
7. **`original-app.bin`** is cut out of the slot that really runs (by `otadata`), not always the first. Our file check then has to accept it on the PC, before the first installation goes on.

**Home Assistant after the way back:** if "Fault Flags" stays unavailable, restart Home Assistant once. (Only after a boiler fault was present at that moment; the original does the same to itself after its first fault. Tried with Home Assistant Core 2026.12.4; the unit's values came from a stand-in.)

## Our own keys (A.2)
The original's keys, with type and default, are in 03a, 3; all of them are marked "original" and stay in `nvs`, namespaces `ot-thermostat` and `ot-hold`. All others are "ours" and stand in `nvs1`, namespace `ot3`.
In the code: `is_ours()` in `settings_table.h` for settings, `our_entries.h` for the rest. Bytes: 32 for a number, 96 for a float or a small block.

| Key (ours) | Type | Default | Why the default is safe | Bytes |
|---|---|---|---|---|
| `openWindowEn` (F06) | flag | on | the original always looks for open windows (Hybrid) | 32 |
| `boostDelta` (F07) | float | 2.0 K | the original's fixed value | 96 |
| `boostMinutes` (F07) | i32 | 60 | the original's fixed value | 32 |
| `pidFloor` (F10) | float | missing, acts as 0 | 0 = no floor, as the original; missing is told apart because of the question in A.5. 25 is stored where nobody has heated yet (`design-decisions.md`, no. 89) | 96 |
| `sensorFallback` (F01) | flag | off | off = as the original (`design-decisions.md`, no. 88) | 32 |
| `exhaustOther` (F02) | flag | off | off = the exhaust temperature is read as in the original; only for display | 32 |
| `roomSensDiff` (F01) | block, 22 bytes | missing | nothing learned yet: the fallback uses the built-in sensor as it is | 96 |
| `capOutSeen` (B11) | u8 | missing = no | an outside value of 0.0 from the boiler does not count until another one was seen | 32 |
| `capChLimit` (B79) | u8 | missing = 0 | no limit of ours to take out of the boiler, as in the original | 32 |
| `holdLeft` (B37) | block, 24 bytes | missing | the whole duration of the hold counts, if it is known. It also holds the start, end and duration of its hold and counts for no other. Exception: the same duration, both without a clock; so erase it at the first start after a visit to the original | 96 |
| `pointAt`, `pointValue` (B30) | i64, float | missing | the setpoint in use stays, as at a restart of the original; the next point is applied (`design-decisions.md`, no. 66). Also erased at the first start after a visit to the original | 32 + 96 |
| planned: `burnerProt`, `bpRest`, `bpLimit` (F05) | u8, u8, float | 0 | 0 = protection off, exactly the original | 32 + 32 + 96 |

Boost by MQTT (F09) and the switches for the bug fixes are not stored.

**Resets:** our settings go to their defaults together with the original's; Kp, Ki and PID floor get their start values (`design-decisions.md`, no. 89). The other entries (`roomSensDiff`, `capOutSeen`, `holdLeft`, `pointAt`, `pointValue`) go with a reset on the screen, directly before its restart (`erase_our_other_entries()`); `capChLimit` stays, because the reset removes CH max too and the boiler still has it. `/reset-config` has no restart and leaves them:
the original keeps its hold there too, and a hold that goes on still needs `holdLeft`.

**A stored value that cannot be used (A.3):** the default counts, `load_settings()` returns the key for the log, the entry stays until the setting is saved (`stored_values_checked`). What counts as unusable: not a number or infinite, wrong type or size, a flag other than 0 and 1, an address of the
Bluetooth sensor that is none, and the values of `design-decisions.md`, no. 59: all of it in `settings_checks.h`, and requests and a restored settings file refuse the same. Three exceptions: hot water with an unknown text is off, a time zone that is no rule acts as UTC, and a room setpoint outside its limits gets the nearest one. A text that is too long cannot be stored.

**A setting that the storage refuses** (nearly full `nvs`, longest schedule): it stays in use, `Settings::not_stored()` names it for screen and page, and it is tried again once an hour, before a restart that was asked for, and when it is changed. The other settings are saved. There is no detour through `nvs1`:
the user can use fewer points.

## Proof (emulator, with the original's image and ours on the same flash)
1. **In:** storage written by the original itself: fresh, typical, every key missing once, all missing, each key with a bad value, storage nearly full. Settings in use in ours = in the original, except the documented corrections; the words to the boiler are the same.
2. **Back:** ours with every extra setting at an unusual value and a full schedule, then the original starts on that flash: reads everything, heats, saves every setting, no restart.
3. **Round trip** original, ours, original, ours: nothing lost, nothing changed that nobody changed. Power cut at every step of the change-over.
4. The test unit: the same with a copy of its backup, on this computer only; reports name keys, never values of names, addresses or passwords. The backup is never committed.
5. On the real thermostat, first day: in, back, in, before it goes on the wall.

**What ours may write into the original's `nvs` although nobody has asked for it.** The proof watches every call that writes or erases (`tools/hw/moving.py`, `reason_of`); anything else is a failure.
- First start of a blank storage: `mqttIdTopics`, as the original does.
- First start of ours on a storage with which nobody has heated: `pidKp` 20 and `pidKi` 0.005, once (`design-decisions.md`, no. 89). With any of `chMode`, `HeatingAlgo`, `pidKp`, `pidKi`, `chMin`, `chLimit`, `pidFloor`, `schedule` stored, or not readable, nothing.
- Every start: ours asks to erase the old "floor mode" entries, as the original does. Where they are gone already, nothing is written.
- Once an hour, first after 3,605 s: the learned values, as the original does.
- `roomSp`, when a point of the schedule comes while running; the entries of `ot-hold`, when a running hold ends or its time becomes known.
- The Wi-Fi library, inside ESP-IDF and only where no entry was: `ap.sndchan` at the first start of ours, `opmode` at the first start of the original, both in `nvs.net80211`. The stored network stays as it is.
  On a unit that has run with the original both are there already: the original asks for `ap.sndchan` at its start too (seen in its whole image), so ours adds nothing.
- A stored hold above a limit that was lowered in the original (hold and `roomSp` 25, `RoomSpMax` 20): only the values in use are limited, and the storage keeps the pair, so the way back finds the hold as it was. Until the tenth ours wrote both back with 20 in its first pass, without a good reason.

Result (2026-12-30, the program on the PC, storages written by the original's own code [E]): blank, fresh, typical, full, room limits 25/18, target 35 above the limit, manual flow target 80 above CH max, outside source 3; each with and without a clock,
first and second start, and 3,700 s of running. Core before the correction (a02d6d8): three writes that nobody had asked for, `roomSp` by the schedule after 20 s, `roomSp` into the limits after 5 s, `OutTempSrc` from 3 to 6 after 5 s.
Core with it (ee2d430): none (every write counted). Not compared: the values of the learned entries once an hour.

Not in this result, to be seen on the real unit (bench test B43):
- ESP-IDF itself: the Wi-Fi driver, the radio calibration, and `dhcp_state`, the last address. Name space, key (number of the interface, 1 for the station) and size (4 bytes) are written by the same function of ESP-IDF
  as in the original, so each finds what the other has left (read in the original and in our image b1ec2ac8, which has the option [C]).
  - Entry from another network: the unit asks for that address; if the router refuses, it searches at once, if nobody answers, after two tries of 1 and 2 s [W, dhcp.c of ESP-IDF 5.5.5].
  - Entry missing, damaged or of another type: ESP-IDF finds nothing and searches as without the entry [W, dhcp_state.c].

- **Rehearsal on one commit (2026-12-30, d77429a1 = main 51f21eb7 with the update from a file, and the test tools) [E].** Original: its complete image in the CPU emulator. Ours: the device program built for the PC; in the chains the image for the
  house, started by the vendor's boot loader in the chip emulator. Storages written by the original's own code, made-up values, a made-up Wi-Fi network in the chains. Nothing of it ran on hardware. A difference is everything that is not on the lists of
  this page; it ends the case with an error.

| Piece | What | Differences | Minutes |
|---|---|---|---|
| `full` | Storage with every setting changed: in, ours saves all, back, the original saves all twice, ours again; then the whole images in turn | 0 + 0 | 6.5 + 3.7 |
| `typical` | The same with a usual household | 0 + 0 | 6.3 + 3.7 |
| `fresh` | The same with a new unit | 0 + 0 | 5.4 + 3.8 |
| `crowded` | Only the original: what it can save by itself in a storage that is nearly full (3) | 0 | 0.2 |
| `overcrowded` | the same, storage too small for all settings (3) | 0 | 0.2 |
| `missing` | Each of the original's keys missing once, and all together | 0 | 1.8 |
| `bad_1` | Bad values, first third of the settings | 4, a fault of the check; repaired: 0 (2) | 7.9 |
| `bad_2` | second third | 0 | 7.0 |
| `bad_3` | last third | 0 | 7.4 |
| `too_high` | Highest room setpoint 35 and setpoint 33 (1) | 0 | 2.8 |
| `hold_limits` | A running hold above a limit that was lowered | 0 | 5.2 |
| `limits` | Room limits 25 and 18, crossed over | 0 | 4.8 |
| `flow_limits_pid` | CH min above CH max, and both equal, PID | 0 | 6.8 |
| `flow_limits_curve` | the same, curve | 0 | 6.3 |
| `flow_limits_constant` | the same, constant | 0 | 6.2 |
| `clock` | Schedule points and holds at a change-over | 0 | 13.9 |
| `nobody` | Nobody asks: ours writes nothing of its own, up to 3,700 s | 0 | 1.0 |
| `login` | The page's password | 0 | 0.0 |
| `first` | Our own area at its first use, with rubbish in it, or closed | 0 | 0.2 |
| `resets` | Resets on both sides | 0 | 0.1 |
| `cuts` | Power cut at every change of the flash, library of the original | 0 | 9.0 |
| `cuts_house` | the same, library of the house build | 0 | 0.2 |
| `brim_0` | The original's area with not one free place (504 of 504), usual household: both start on it, ours saves, power cuts, the original again; then the whole images in turn (4) | 0 + 0 | 3.0 + 3.6 |
| `brim_1` | the same with 1 free place | 0 | 5.0 |
| `brim_3` | with 3 | 0 | 4.7 |
| `brim_6` | with 6 | 0 | 4.1 |
| `brim_old` | full, and the name space of the hold is not there yet | 0 | 2.6 |
| `brim_radio` | full by the original itself: every setting used and all entries of the radio; and 455 places used | 0 | 5.3 |
| `brim_long` | full, 3,700 s | 0 | 0.2 |
| `brim_login` | the first password with 0 to 6 free places, power cuts (5) | 0 | 6 |
| `brim_reset` | a reset of the settings with no free place, power cuts (5) | 0 | 1 |

  Two numbers: storage and chain of whole images. The minutes are those of one core beside other work. (1) The case fails, as it should, with an older program (f65713f7) that lacks the rule for 35 and 33. (2) The check still
  expected no log line for a target below the lowest limit; ours names it since b2a5595d. Repaired in 38ae7b47 and run again on 84c73615, which differs from d77429a1 only in two files of `tools/hw`.
  (3) Ours does not run in it, so it says nothing about ours; for that see `brim_...`. It shows the limit that both have: with every setting used and 24 points a day the original cannot save another schedule, with more entries of the radio beside them 22 settings are lost, and its
  page says "OK" each time.
  (4) The `brim_...` cases (added by an independent reader on 790db613, the same `core/` and `firmware/` as d77429a1; `too_high` and `typical` ran again there: 0). Both areas are real bytes, kept by the storage library of the
  house build in ours and by its own in the original. The area is filled up with numbers in a name space of a stranger; what a unit has after its first start is in it. (5) Here the original fails and ours no longer does; run after the repairs B190 and B191: next point.
- **Full storage, what it shows:**
  - *In:* all 100 settings are read, heating and the words to the boiler are as in the original (but for B03, B13). The first start of ours changes no byte of the original's area; the whole image starts, and its Wi-Fi driver opens. Power cut at each of the 5 changes
    of that start: all of them are in `nvs1`, both sides find everything.
  - *Saving in ours:* settings of our own are always saved, because `nvs1` does not depend on `nvs`. For a setting of the original counts what counts there: with 1 free place the two whole numbers of five settings were saved, with 3 all five. What is refused is in use until the
    restart, is named on the page and is tried again; every other entry stays. Up to 1,275 changes of the flash in one saving, because the library moves pages: a power cut in three ways at about 200 of them, no value lost in ours.
  - *Back:* the original finds everything it had, sends the same words and can save exactly what it could save before. With no free place its area is the same byte for byte.
  - **Finding 1, first password with 1 to 5 free places:** the switch `webAuthEn` is saved, the text `webAuthHash` (5 places) is not. After going back the page of the original refused everybody (B23); it does the same to itself on such a storage.
    **Repaired (B190):** the password is written first, "on" waits as long as it is refused, and page and screen name both. `brim_login`: usable in the original after ours with 0, 1, 4, 5 and 6 free places and after a power cut in every phase; with the program before the repair locked with 1, 4 and 5.
  - **Finding 2, reset of the settings with no free place:** defaults are written over the old values, so all are refused, and after the restart the old settings are back; in the original too.
    **Repaired (B191):** a default that is refused is stored by erasing its entry; a missing key means its default (`missing`), and erasing needs no place. `brim_reset`: with the original, and with the program before the repair, 17 of 17 changed settings are old again after a restart; with ours none, also not back in the original, and the hold, the radio and the network stay. A power cut leaves each entry old or gone.
    While there is room, a reset writes the defaults as before.
- **What the rehearsal shows:**
  - *In:* all 100 settings of the original are in use in ours, for a new unit, a usual one and one with every setting changed; each of the 98 stored keys may be missing, alone or all together: the same default as in the original.
  - *Bad values:* 853 tried, one key at a time in a full storage: for decimals 0, -1, 1000, -1000, 1e-30, infinite, not a number, 2 and 8 bytes; for whole numbers 0, -1, 7, 100, 128, 255, 256, 65536 and both ends; for texts empty, "?", bytes that are no text, 300
    characters, a cut list, "null"; for each key an entry of another type. Ours uses the same as the original or the replacement of decision 59, with the key in the log; no other setting changes, the entry stays, ours goes on for 20 s and asks for no more
    than 70 °C. `mqttIdTopics` stored as a text, the one unwanted difference of the run before, is gone.
  - *Highest room setpoint 35, setpoint 33* (a restore in the original takes them): ours uses 30 and 21 on purpose, names both in the log and stores nothing, also in 3,700 s. **After the way back the original has its 35 and 33 again, and 33 is its target.** If
    somebody saves another setting in ours, only that one is new there; if somebody sets the target to 20, the original finds 35 and 20.
  - *Back:* the original finds all 100 settings, saves every one twice without an error and does not restart; it leaves `nvs1` alone. Original and ours in turn, four starts of whole images: nothing changes but the two entries of the Wi-Fi library.
  - *Holds and schedule:* a hold begun in the original ends in ours at the same minute with the same target; a point that was missed is made up for; after a visit to the original the target set there stays.
  - *Power cuts:* 208 writes ("Use as PID floor", every setting changed, a reset, "Go back"), each cut at every change of the flash. With the storage library of the house build 3,369 cuts: every time the first entries are new, the rest old, none is lost. With the
    library of the original one of our own entries (in this run none of the original's) is gone after 28 of 3,369 cuts (B166): its default counts then.
  - Different words to the boiler only from the corrections B03 and B13 (the original begins with a room of 0 degrees).
- **The checks can fail:** each of these planted faults was found: a setting written without being asked, a wrong room value, a wrong default for a missing key, the password switched off, a setting of our own not kept, a wrong reset, another value than the
  default for a bad one, a bad value not named in the log, a setpoint moved to a limit when the limits are crossed over, a wrong flow setpoint with CH min above CH max, and the faults planted in the whole images.
- **Not in the rehearsal:** the radio (bench tests B18, B43), a storage with real use behind it, the original with the PID floor patch, and what the page does when a person changes the limits (unit tests of B60, B86).
- **Independent review (2026-12-30; core of a9af436 on the PC, the original's code in the emulator, not the whole device program):**
  - In: 500 storages written by the original's own requests, with bad values among them (wrong types, NaN, cut schedule, missing keys): same settings in use, or the default with the key named and the entry kept.
  - Back: 370 runs with everything of ours on: same values, no foreign key, right types, holds go on; at most 235 of the 504 places used, 355 in a built worst case. 190 holds begun by one and continued by the other: only B37 differs.
  - Second storage closed, full or read-only: defaults, schedule and hold work, the settings of the original are saved, failing keys are named.
  - Found: swapped room limits (25/18, which the original accepts) made the device program store another target at the start; corrected, outside source 3 too (decision 65). With every write to `nvs` watched from the start on, the old state shows all three writes, the corrected one none (2026-12-30, PC build).
  - Not covered by it: power cuts during the change-over (`cuts`, `cuts_house`), and the original's `nvs` completely full (`brim_...`).
- Status: agreed, belongs to milestones "Settings" and "Update from a file"; must be finished before the first run on the real thermostat.
