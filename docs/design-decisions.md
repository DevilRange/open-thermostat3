# Design decisions
Begun on 2026-12-29, by the procedure of `decisions/0010-oversights-are-decided-objectively.md`.

"Oversight: no" means that the original is kept, unless the text says why not. Evidence: [E] run in the emulator, [C] code read, [W] vendor's page or public text, [M] own small calculation, [?] assumption.
Nothing here was tried on a real thermostat. Exact rules and numbers are in the specs.

| No. | Question | Original 3.0.0 | Decision | Oversight | Sure |
|---|---|---|---|---|---|
| 1 | Heating curve, boiler's outside sensor gives no value | heating off until it is back | a value that is **lost**: the last one for 4 h, then 0 °C. A value that has not come since the start: **as the original**, off | no, changed on purpose on 2026-12-31 | fairly |
| 2 | Heating curve, any other outside source gives no value | heats on with the old value or 0 °C, for ever | last value for 4 h, then 0 °C, and the page says so | yes | fairly |
| 3 | The boiler reports exactly 0.0 °C | counts as "no value" | counts if this boiler ever sent another value, also after a restart | yes | very |
| 4 | "Keep heating on sensor failure" | no time limit | **as the original** | no | very |
| 5 | Schedule after a restart, a new schedule or time zone, and when switched on | waits for the next point | the point in force counts; a setpoint chosen by hand in that slot survives a restart | yes | very |
| 6 | How long a pushed temperature is valid | 2 min; the page says 15 | 16 min, room and outside | yes | very |
| 7 | Pushed value that jumps | dropped once if more than 50 % off | dropped once if more than 10 K off; the sender still counts as alive | yes | fairly |
| 8 | Open window (Hybrid) | a drop of 0.1 K is enough | 0.5 K; no detection for 5 min after a change of the sensor | yes | fairly |
| 9 | The two sensor fault settings | do nothing | work as the page describes, for the wired external sensor | yes | fairly |
| 10 | Wired sensor falls silent | never noticed | failed after 2 min, built-in and external alike | yes | very |
| 11 | Hybrid: lock after a short burn, start of a rise, trim | no maximum; trim winds up | lock at most 3 x `minOffSec`; the other two as in spec 04 | yes | fairly |
| 12 | Backup restored with the login on but no password | nobody can log in | login off, and the answer says so | yes | very |
| 13 | Bluetooth chosen without an address | stored address is lost | stored one is used; none stored: refused | yes | very |
| 14 | "Outside compensation" bit in curve mode | sent | **as the original** (looked at again: no. 14 below) | in doubt | fairly |
| 15 | Names in Home Assistant | DIYLESS, Thermostat 3 | **as the original**; only the origin entry is ours | no | very |
| 16 | Permission header for the vendor's web site | sent | not sent | no | very |
| 17 | Bugs that stay as in the original, because nobody could notice the repair | - | confirmed | no | very |
| 18 | All other fixes of `original-bugs.md` | - | clear, no choice | yes | very |
| 19 | Stored PID integral: a message without a time | cancels the good copy in RTC memory; the PID starts at 30 | counts as not received, like one that is too old (H14). The original writes such messages itself while its clock is not set, so a house without a time server loses the integral at every restart | yes | fairly |
| 20 | Setpoints between two steps or outside the dial's limits, coming from elsewhere | the screen rounds, limits and stores them (B86) | kept as sent, but limited to the dial's range where they arrive; a touch rounds as before | yes | very |
| 21 | Home page while the connection is lost (B91) | changes are kept and sent later | dial locked, nothing is kept | yes | very |
| 22 | Heating curve with a handle at a limit (B104) | one step changes the whole curve | as the vendor in 3.0.1.alpha: the handle stands where the line meets the limit and can also move sideways | yes | very |
| 23 | Screen wake and the link to the STM32 (B112) | the wake takes the pins without asking | one lock for GPIO 11 and 12: no wake and no restart during an update of the STM32; otherwise the wake waits for an open answer | yes | very |
| 24 | Hot-water page of the screen says "Heating" also while off (B114) | fixed text | `Off`, `Heating`, `Idle` | yes | fairly |
| 25 | Extra step after a held "+" or "-" (B115) | one more step on release | none after a repeat | yes | fairly |
| 26 | Long status lines on the screen (B116) | cut at both ends | scroll if wider than 400 px | yes | fairly |
| 27 | Calibration of the lowest power, boiler that ignores ID 14 (B107) | stores the setpoint sent, about 65 °C | **as the original**; only the hot-water part is corrected | yes | fairly (65 %) |
| 28 | Boiler that reports its lowest power as more than 5 % | marked as "ignores ID 14" | **as the original** | in doubt | fairly |
| 29 | Web password of more than 241 bytes (B111) | accepted, login impossible | refused with 400; up to 241 bytes works everywhere, Bearer included | yes | very |
| 30 | The same wrong password again and again, for example from a script | - | counts once; one counter and one lock stay | yes | fairly (80 %) |
| 31 | Switch for the open window detection | none | not an oversight; added as a function, on by default, **agreed: F06** | no | very |
| 32 | What counts as broken JSON (B42) | what came before the break is used | a last comma and Python's `True` `False` `None` are taken; `unavailable`, `unknown`, `none`, `nan` or nothing in place of a value = not given; all else 400 and nothing changes; MQTT: one log line | yes | very; `/hold`, `WARNING` and separate fields fairly |
| 33 | Dial on the web page: end of a drag (B126, B127) | the value under the knob is sent whatever happened | sent only if the main button or finger was lifted in the same mode; right button does nothing; a touch taken away by the system sends nothing | yes; the last one: no | very; the last one fairly (75 %) |
| 34 | Thermostat gone without closing the connection (B129) | "Online" | "Offline" after 12 s without a message | yes | very |
| 35 | After "Save schedule" (B128) | page loads again | same page and day, values read again | yes | very |
| 36 | Sensor list on the screen (B132, B134) | the first address found is stored; open list breaks when one is added | only a tapped address is stored; an open list stays as it is, new addresses come when it is closed | yes | fairly (80 to 85 %) |
| 37 | Field changed while a save is running (B136) | counts as saved, is lost | stays a change; only what was sent counts as saved | yes | very |
| 38 | Warning "No outside temperature" on the Heating page (B137) | judges the source picked on the page | judges what the control has: stored algorithm, `outsideTemp` | yes | very |
| 39 | Tab bar with the keyboard (B138) | one stop, arrows open a page at once, menu cannot be opened | each tab a stop, Enter and Space open, arrows open nothing | yes | very |
| 40 | CH min as floor: when is 10 or less "off" (K05) | never, 10 is lifted to CH min | off only where the firmware itself means off: PID at the floor, Hybrid, link lost, heating not enabled; requests of curve, constant flow, manual and fail-safe are lifted as in the original | PID, Hybrid: yes; others: no | very; Hybrid 90 % |
| 41 | Reach assist of Hybrid (B139) | raises the learned flow by 0.1 K a minute, up to 85, and stores it | the same rise as a temporary addition; it falls again once the room is less than 0.3 K too cold; only the nightly step learns | yes | 90 %; way of falling 75 % |
| 42 | WiFi page of the screen: a new scan (B140) | first line chosen, password stays | the name in the field stays, also if the scan did not find it; password stays | yes | very; name not found any more: fairly (80 %) |
| 43 | Console: `wifi set <name>` without a password (B143) | stores a network called "set" and restarts | usage text, nothing stored | yes | very |
| 44 | Settings that cannot be opened (B144) | restarts every 30 s for ever | works with the defaults (mode off), says so; erases only when the user resets | yes | very; mode off: fairly (80 %) |
| 45 | "Send the modulation limit 3 times" (B145) | counts sent words | counts words the boiler has heard; still at most 3 | yes | very |
| 46 | Hot-water setpoint outside the boiler's range (B146) | sent as it is | limited as in 3.0.1.alpha; two more checks of the range | yes | very; the two checks: fairly |
| 47 | Weekly hot-water run while the boiler is away (B147) | counts as done | waits for the boiler; next night at 02:00 if it was away the whole hour | yes | waiting: very; next night: fairly (75 %) |
| 48 | Longitude beyond 180 (L06) | sent as typed, the service refuses it | **as the original** | no | fairly |
| 49 | Set-up portal after a failed try (B149) | no further try possible, wrong data kept | try again as often as you like; data kept only after a success | yes | very |
| 50 | Retry for the Wi-Fi (B151) | attempt at each event only | the same, and 30 s after the last event or attempt without an address | yes | very |
| 51 | State messages to the browsers | sent by the main loop | sent outside the main loop; a browser that takes nothing for 5 s is closed, and its page connects again by itself | yes | very |
| 52 | Stored integral after a restart without network (B155) | RTC copy restored when the network comes, hours later | restored 10 s after the start, network or not; saved without a network too | yes | very |
| 53 | "OK" for a value that was left out (B157) | 200 "OK" | cannot be taken: 400 with the name of the field, the rest is done; good, but not needed now: 200 and a text; nothing given: "OK" | yes; 200 for a value that is not needed: no | very; 200 with another source fairly |
| 54 | `/hold` with `minutes` or `temp` as a text (B158) | counts as not given: default time, "away" without an end; "OK" | read like the numbers of `/api/set`; what is no number: 400 and nothing changes | yes | very; the fraction fairly |
| 55 | Hold or setpoint in the 20 s after a schedule point (B159) | hold: the point is lost until the next one; setpoint: overwritten once | what is due is applied first, then the order; a point is applied in the first pass after its time | yes | very |
| 56 | Three follow-ups of the Hybrid fixes (B71, B72, B139) | idle: the trim falls to -8 K; pause: only a rise of the room value ends it; `emitterCap` below the learned flow: cut at once | idle: as the original, but to 0 at the lowest while the room cools down after a setback, and during a window pause or the heating limit; pause: a change of the sensor ends it as well; `emitterCap`: as the original, and the assist also works while pulsing | idle and pause: faults of our own fixes; cap: no | fairly; very; fairly |
| 57 | `Display Setup` (priority 20, any core) can hold up the boiler task `OT` (3, core 1) | possible, not shown | as the original; priority 1 if bench test B42 shows a gap | not shown | fairly; to be confirmed on the chip |
| 58 | Which tiles on Home are pale (B105) | 3.0.0: none; 3.0.1.alpha: all four while `otStatus` is not "OK" | only values of the boiler, only without a connection: not at "Fault"; "Outside" only if its source is the boiler | yes | very; an unknown source fairly |
| 59 | Values in the storage that make no sense (F11, A.3) | used as they are, some cut to 8 or 16 bit | default and a log line if a value has no meaning, does not fit, turns the control around or takes away its end; every other value stays, also outside the limits of the page. Requests and a restore refuse the same values | partly | very; the bounds of `frostTemp` and `dhwSp` fairly |
| 60 | Restart pulse for the STM32 (F13, part 2) | none | silent = no frame 5 for 90 s: on, again every 10 min. A second trigger, own switch: no answer from the boiler for 10 min; again after 10 and 20 min, then every hour: off | - (feature) | numbers very; second trigger fairly |
| 61 | WiFi page on the screen: why there is no connection, and "updated" | says nothing; "WiFi settings updated." also if storing failed | one line, only without a connection and with a known cause: `Network not found: Home` or `Check the password: Home`; "updated" only after it was stored, otherwise `Not saved, please try again` and no restart | yes, the line fairly | (a) fairly, (b) very |
| 62 | WiFi page on the screen: OK before a network was found (B170) | deletes the stored network, says "WiFi settings updated." and restarts into the set-up network | nothing is stored, no restart, the page stays; line `No network chosen, nothing changed` | yes | very |
| 63 | WiFi page on the screen: OK without a password for a network that needs one (B171) | stored; the network and password from before are gone | nothing is stored, no restart, the page stays; line `Password missing, nothing changed`. A password that is too short: as the original | yes, fairly | fairly |
| 64 | Weather services WeatherAPI and OpenWeatherMap: HTTP or HTTPS | plain HTTP; position and key can be read on the way | as the original | no | fairly |
| 65 | Outside source 3, the vendor's own weather service, is stored (moving in, restore) | asks the vendor's server | never asked. 3 stays stored; the boiler's outside value is used if it is valid, otherwise the curve goes on with 0 °C at once, and the user is told | - (scope, 0008) | decided |
| 66 | Schedule at a start without a remembered point: moving in, coming back, second storage closed (F11, B30) | keeps the setpoint in use, acts at the next point | as the original: the point in force is only remembered, not applied | no: it is a fault of our repair | very; second storage closed: fairly |
| 67 | Receive buffer for TLS (`MBEDTLS_SSL_IN_CONTENT_LEN`) | 6,144 bytes: a longer piece ends the connection | 16,384, the most that TLS allows | yes: the same firmware takes MQTT messages of up to 16,384 bytes | very; on the chip not tried |
| 68 | Crash after crash within 10 minutes of the start, and no other version to go to | restarts at once, without end | after the fifth in a row it starts without Bluetooth, MQTT and weather; heating, screen, Wi-Fi and page run. If that start crashes early too, also without the network; heating and screen run. After 1 hour, later every 6 hours, everything is tried again; a power cut or a wanted restart does so at once | yes: a protection is missing | fairly |
| 69 | What counts as a schedule point, and which ones the screen lists | a day or a point in quotes never acts; the screen lists every entry, with "Text" for a missing time and "null °C" for a missing value | the same; `--:--` and `-- °C` instead of the two texts | for the two texts, and for deleting another point than the one tapped | very |
| 70 | Info page of the screen, next point during a hold and in the first 20 s after a start or a point | `Undefined` | the next point, with the value that will be applied; in `cool` still `Undefined` | yes | very |
| 71 | Weather service chosen, but key or position never entered | asks all the same: at 0/0 for the weather of the Atlantic at the equator, without a key every 6 or 60 s in vain | no request; the curve works with 0 °C at once, Hybrid from the room alone, and the page says "No data" | yes | very |
| 72 | Messages that the broker has kept ("retained") on command topics | carries all of them out again at every login; a kept room value counts as fresh each time | commands: ignored, one log line. Room and outside values: taken only while there is no value since the start | yes, both | commands: very; values: fairly |
| 73 | Web page Schedule, save after the schedule was changed elsewhere meanwhile | always sends the switch and the whole week, so an old open page undoes the others without a word | sends switch and week only if they were changed on this page; if the week was changed in both places, it asks which one counts | yes | decided |
| 74 | Screen, flow or hot-water temperature that is not known (the boiler answered "no value", or no room value) | cannot happen by itself: shows 0.0 or an old value (B80, B03) | `--°C` on both pages and both menu tiles; before the first answer `0.0°C` as in the original | follows from B80 and B03 | very |
| 75 | The Bluetooth radio never reports the end of a connection attempt, of a connection or of a scan | attempt: refused for good, no limit; end of a connection: cleared, because Bluetooth is taken down after every good read; read that hangs: Bluetooth restarted after 68 s, 68 s later the unit | resets the radio after 68 s of silence, again with growing pauses, for as long as it is silent; never restarts the unit | yes, except for the restart of the unit | fairly |
| 76 | A Bluetooth thermometer reports an impossible temperature | - | outside -40 to 85 °C it is no value, by packet and by connection, as B162; the last one stays with its real age. All other ways keep their limits | yes | very; the upper limit fairly |
| 77 | Hybrid: frost protection with an `emitterCap` below 35 (B77d) | asks for 35 °C, whatever the cap is | **as the original**; our lower value goes out | no | very |
| 78 | Hybrid: a restored backup has another `flowAtDesign` and a `learnFad` (rest of B185) | the learned value is written and cleared in the next pass | the learned value of the file counts; without one it is cleared as before | yes, fairly | fairly |
| 79 | A weather service answers without telling the length of the answer (neither `Content-Length` nor chunks) | reads it to the end and then counts the request as failed, however short it is (0x700c) [C; specs/05b, section 8] | the answer is used if its JSON is complete, a cut-off one is refused [E, both services]. In our favour, no switch: it comes from reading piece by piece, which the size limit needs. Whether a service ever answers like that is not known | no | very |
| 80 | Log of ESP-IDF's own parts on the USB console | WARN [C; `research/build-recipe.md`, section 2] | WARN, as the original, from the version after 1.0.0 on; 0.9.0 and 1.0.0 had INFO, because it helps at the bench. Our own lines at INFO stay: `show_own_log_lines()` switches their tags on, `tools/check/rules.py` finds a tag that is missing there, `secrets_check.py` any other line at INFO. Two fixed lines of `esp_core_dump_flash` at the start stay, because that part does not ask for the level. Undo: `CONFIG_LOG_DEFAULT_LEVEL_INFO` in `firmware/sdkconfig.defaults`. The condition for INFO was: nothing at that level prints a password, a key or the unit's number. Checked on 2026-12-30 on the house image of 4a338e68 (its texts searched, the source read, not run): no password and no key; the number in three places, whose repair came later (start of the Wi-Fi, start of Bluetooth, our MQTT warnings), and in two rare errors of ESP-IDF, which stay. Printed on purpose now: what is typed, and the number by the command `mac`. The memory figures of 1.0.0 were measured with INFO; the few bytes for the eleven tags come on top | no | very |
| 81 | First word about heating after a start, built-in sensor (B03) | "on", because 0.0 °C counts as the room until the sensor was read, 5 s after the first contact | the first measurement is read after 0.2 s instead of 5 s, so the first word is the right one | our own correction of B03 caused it | very |
| 82 | The reset buttons on the wall screen | one tap erases Wi-Fi, schedule and settings, and then the heating stays off; the button that only restarts is called "Reset" | a button that erases asks "Tap again to erase", and only a second tap on it, 0.5 to 5 s later and on a bright screen, acts. Leaving the page, another button or a dimmed screen take the question back. If the settings cannot be opened, it says that Wi-Fi and all settings go (no. 44). The other button is called "Restart" and needs one tap. The web page asks by itself and is unchanged. Undo: `erasing_asks_first` in `corrections.h` of the screen | no: chosen for the user, one slip costs the heating | very |
| 83 | Values that the boiler has never sent | 0, or a start value: pressure 0 bar, outside 0 °C, "CH Boiler Temp Limit" and "CH Boiler Max Temp" 80 | unknown: "–" on the page, `--°C` on the screen, `null` in `/system-status` and MQTT. For flow, return, hot water, second hot water, outside, pressure, exhaust, the two limits of the flow (IDs 49 and 57), burner starts and hours. A 0 that the boiler sends stays 0. Reports only: the control keeps its start values, 80 for both limits. Marks: `ValueState::NeverSent` and `..._known` in `ot_boiler.h`. No switch: the comparison with the original gives the values as sent. Undo: `told_number()` and the functions beside it | yes: a made-up number in Home Assistant looks like a measured one | very |
| 84 | Vacation by our MQTT command `hold` without `temp` | no such command; `/hold` without `temp` takes `frostTemp`, 6 °C by default | the higher of 10 °C and `frostTemp`: as warm as the button of the page and the preset, never colder than before. `/hold` itself stays as in the original, and a vacation that is running keeps its temperature. In: `read_hold_command()` | ours: the same word gave 6 or 10 °C | very |
| 85 | Page "Room sensor": the offset and the two fault settings | always "Built-in sensor offset", always both fault settings | the offset is called "Wired sensor offset" while the wired sensor is chosen, because `intSensorOffset` acts on that one then (05b, 2 and 3). The fault settings, which act on the wired sensor only, are there while it measures the room or the outside. What is hidden is not sent and keeps its value. Undo: `sensorPageFollowsSource` in `fixes.js` | yes: names and places that are wrong | very |
| 86 | "Room dial min" and "max" | the help speaks of the dial only | they limit everything that sets a room temperature: the help says so, and a point of the schedule outside them says what it counts as. Undo: `tellTargetLimits` | yes, of the text | very |
| 87 | A boiler that sends the exhaust temperature in the other format while "Convert exhaust temperature" is off (F02) | the raw number | the raw number, as before, because a helper in Home Assistant may convert it already. After two values in a row from 501 to 32,000 the System page shows the number and where the switch is, else nothing; 32,767 means "no sensor". In: `ExhaustFormatFinder::look_for_other_format()`, `exhaustNeedsSwitch` in `/system-status`. Undo: `tellOtherExhaustFormat` | no: a hint | very |
| 88 | Fallback to the built-in sensor (F01), when nobody has chosen | has none: heating stops when the chosen sensor fails | **off**, as in 1.0.0; it learns the difference also while it is off | no, a new function; on by default was decided and reversed on 2026-12-31 | yes |
| 89 | Kp, Ki and PID floor of a thermostat that nobody has heated with yet | 30, 0.01, no floor | **20, 0.005, 25 °C**, stored once at the first start and after a reset. Everybody else keeps the values, and gets the new ones with the button "Standard" | no: other values for new thermostats, chosen on 2026-12-31 | fairly, in simulated homes only |

## 1 and 2. Heating curve without an outside temperature
**Evidence.** The page shows a message for every source: no outside temperature, so heating stays off until the source is back [W, also in 3.0.1.alpha]. The curve function asks for "no value" on purpose and goes off [C].
For the boiler's sensor page and firmware agree. For all other sources the firmware never says "no value": it heats on with the last value, or with 0.0 before the first one [E, C]. So page and firmware contradict each other there.

**Options for the other sources.** (a) off, as the page says; (b) the old value for ever, as the firmware does; (c) the old value for a while, then a fixed one.

**Reason.** (a) turns a failure of the internet or of Home Assistant into a cold house, for people whose heating works through such a failure today. It also hits senders that only send when the value changes.
(b) heats in January with the value of a mild day. (c) keeps today's good side. 4 h is the time Hybrid already uses. At 0 °C the curve gives its offset (54 °C by default), and the original starts with this value.
The room thermostat still switches off at the target, so a wrong outside value cannot overheat the room.
Before the first value the thermostat waits as long as a healthy source may need, so a restart does not cause a short burst of water that is too hot.

**Against it.** Similar cases end differently, and the page's sentence is the only written word of the vendor. At -15 °C outside, 0 °C is too mild: the house gets cooler than wanted, but does not freeze.

**Number 1, changed on 2026-12-31.** Until then a broken sensor in the boiler meant no heating in curve mode, because the page says so and because it was "the vendor's clear choice". That was no reason of its own: the house gets cold in January for one broken wire, and every other source goes on.
Now a value of the boiler that was there since the start and is lost is bridged like the others (switch `lost_boiler_value_bridged`; it acts only together with `outside_loss_bridged`).
**Not bridged,** after a safety review: a boiler that has sent no value since the start, or a last value that came from another source. Many boilers have no such sensor; with them the curve stays off as in the original, and nobody who has chosen it by mistake gets 54 °C water.
**The price:** after a power cut or a restart during the failure the heating is off again until the sensor is back. The page says so while the bridge is in use.
**Against it.** 0 °C is too warm in mild weather: more warm water than needed, but the room band still ends the heating. A sensor that fails for good is noticed later, because the house stays warm; that is why Home and Home Assistant tell it.
**How to undo it:** `lost_boiler_value_bridged = false` in `deviations.h`. No setting, nothing stored.

**What the user sees.** The message says that heating goes on, and with which value; with the boiler's sensor also that a restart ends it. Boiler without a value since the start: the original's message, heating stays off.

## 3. Exactly 0.0 °C from the boiler
Boilers without a sensor may answer 0.0 for ever, so the original ignores it; but 0.0 is also a normal winter temperature. The fix (B11) accepts it once another value has come.
Without storing that, a power cut at exactly 0 °C would keep the curve off until the temperature moves. So it is stored, and forgotten when another boiler is connected.
**Against it:** one more stored value; a sensor that is removed later may read as 0 °C, which still heats.

## 4. "Keep heating on sensor failure"
**Evidence.** The page describes the option without a time limit, off by default [W]; the code has none [C, E: 14 days]. So it is the vendor's intent, not an oversight, and step 1 of decision 0010 ends here.

**What limits the heat.** The water has the fixed temperature the user set for this case (45 °C by default, up to 80 possible), never more than the user's CH max and the boiler's own limits.
Only in mode heat (B02). The sensor error is on the screen, the page and in Home Assistant from the first moment, as in the original.

**For information: what that means for the room** [M: simple model, radiators made for 55 °C water at -10 °C outside and 21 °C inside; real houses differ]

| Outside | Room with 45 °C water | with 35 °C | heating off |
|---|---|---|---|
| -10 °C | 15 | 10 | 0 °C inside after about 17 h to 5 days |
| 0 °C | 20 | 15 | slowly towards 0 |
| +10 °C | 25 | 19 | no danger |

With 60 °C water the room reaches about 33 °C at +10 °C outside. Floor heating with 45 °C water gives 26 to 32 °C.

**Against it.** With a high setting the house is overheated in mild weather for as long as nobody looks. That costs money and comfort; a limit that ends in "off" could burst pipes in an empty house, which is what the option is there to prevent.

**What the user sees.** No change.

## 5. Schedule: one rule
**Evidence.** The vendor's release notes promise the current slot after a restart, a power cut and a change of the time zone (V04); 3.0.0 does not do it [E]. 3.0.1.alpha has new code that takes over the slot in force after a start and after a new schedule text [C, read, not run].
The page says that the schedule goes before the dial while it is on [W].

**Decision.** The thermostat remembers the last point it applied. After a start, a new text or a new time zone it applies the point in force, unless that is the remembered one. Switching the schedule on always applies the point in force.

**Reason.** After a short power cut at 23:30 the night setpoint simply stays. After a power cut from 21:00 to 23:00 the night setpoint of 22:00 is applied, not missed until the morning.
Somebody who turned the dial to 23 °C at 20:00 keeps it over a restart at 20:30. Somebody who switches the schedule on expects it to act now.

**Against it.** 3.0.1.alpha has no memory for the last point as far as I read it, so ours is more than the vendor did: it needs one small write per point (a few a day).
On the first start with our firmware nothing is remembered, so the point in force is applied once over a setpoint chosen by hand.

## 6. Pushed temperatures: 16 minutes
**Evidence.** Three texts on the page ask for a value at least every 15 minutes [W, also in 3.0.1.alpha]. The firmware drops the room value after 2 minutes [E]. Whoever follows the page has a sensor failure most of the time.

**In one sentence for the user:** "Send a value at least every 15 minutes; the thermostat waits one more minute, so that a value that is a few seconds late does not count as a failed sensor."
The page's text stays as it is. The extra minute never has to be known to use it. The original does the same with its weather services: asked every 15 min, too old after 20; asked every 10, too old after 15 [C].

**Reason against exactly 15.** With a cycle of 15 minutes every value would arrive at the very moment the old one expires. A second of delay would switch the heating off and on again.

**Against it.** A sender that dies is noticed 14 minutes later than today. In that time the last value counts; a room changes by some tenths of a degree. Automations that rely on `SensorError` after 2 minutes see it later.

## 7. Jumps of pushed values
The original compares in per cent, which makes no sense for temperatures: at 2 °C a change of 1.1 K is refused, at 20 °C one of 10 K is not. 10 K is the same as today for a room of 20 °C.
A dropped value now shows that the sender is alive. Otherwise one wrong value in a 15-minute cycle would be a sensor failure (15 + 15 minutes without an accepted value).
**Against it:** a sender that alternates between wild values keeps the last good one alive. Two wild values in a row that agree are believed, as today.

## 8. Open window
**Evidence.** The vendor writes that a single faulty reading cannot trigger it (V12). With 0.1 K a single step of 0.19 K does [E, M].

| Threshold | Smallest single step that triggers | Found at a fall of 5 K/h | A step of 0.5 K | Value every 15 min, room falls 2 K/h |
|---|---|---|---|---|
| 0.1 K | 0.19 K | after 196 s | false alarm | false alarm |
| 0.3 K | 0.39 K | after 361 s | false alarm | false alarm |
| 0.5 K | 0.59 K | after 511 s | none | none |

**Reason.** A false alarm takes 30 minutes of heat; a late one costs about 5 minutes of heating with the window open. Many thermometers move in steps of 0.5 K. The 5 minutes after a change of the sensor are needed for F01, because two sensors never agree exactly.
**Against it:** a window that is only tilted, or opened in mild weather, is no longer noticed.

## 9 and 10. Wired sensors
**Fault settings.** The page: largest plausible change "between two consecutive readings"; the vendor (V01#62): the raw value always advances. So a report is compared with the one before it. Spec 01 had compared it with the last accepted value, and then a real change of 2 K would end in a short false failure.
A single wrong report does nothing; more than 3 bad ones in a row are a failure.
**Against it:** after one jump to a wrong value that then stays, the wrong value is believed with the second report. The page describes exactly that.

**Silence.** 2 minutes for both wired sensors, one rule instead of two. The external one reports every 5 or 20 s [?], the built-in one is read every 5 s. The original already uses 2 minutes for pushed values.
**Against it:** the built-in sensor could be declared dead after 1 minute; the extra minute does no harm.

**Range of "readings to tolerate".** The page offers 0 to 100, the firmware takes 0 to 10. Ours offers 0 to 10: the setting now works, and 100 bad reports could hide a broken sensor for half an hour.

## 11. Hybrid
- **Lock:** the vendor names the missing maximum as the fault (V01#83). 3 x `minOffSec` (15 min by default) leaves the normal lock untouched. *Against it:* a boiler that burns too briefly starts more often than with an endless lock.
- **Start of a rise:** the trim is no longer set ahead, because that cancels the slow rise it belongs to.
- **Trim while idle:** does not fall while heating is off, because it has no effect then and is missing later.

## 12 and 13. Login and Bluetooth address
Both were clear faults with one sensible end. A lock-out that needs a USB cable is worse than a page without a password, which is also the state of a new thermostat; the answer to the restore says it.
*Against it:* somebody who does not read the answer has an open page in the home network. This can also happen to a thermostat that had a password, if the restored file holds an empty one; the original takes that over too, and then locks everybody out.

## 14. "Outside compensation" bit (K24)
3.0.0 tells the boiler in curve mode that the outside temperature is already taken into account. That is what the bit means. One owner of a heat pump saw odd switching; the vendor suspected the bit, and 3.0.1.alpha does not send it with the curve (with Hybrid it still does).
**Looked at again,** because a repair made on purpose shows what the vendor wants. This one is not a repair but a trial [W V01#72]:
- The vendor on 2026-11-15: 3.0.1.alpha "temporary disables that bit", it is "informational only", "should not start or stop heating because of it", and is "our main suspect". The bit was added to 3.0.0 on purpose.
- The reporter wrote on the same day, **still with 3.0.0 and the bit on**, that the heat pump behaved normally again, and after the change to 3.0.1.alpha that nobody can say what cured it: the source of the outside temperature had been changed at the same time (V01#91).
- So the bit was on in the good and in the bad days. A lost outside value (K06: the curve switches heating off) could be the cause just as well [?], and that is corrected here (B10, B11).

Not an oversight, so it stays. Not used in PID mode.
**Against it:** without the bit nothing would be lost for a boiler that only reads the setpoint, and 2.2.3 never sent it. **Look again** if the final 3.0.1 leaves it out, or a second report comes: it is one condition in the status word.

## 15 and 16. Names and permission header
The names describe the device, which is the vendor's, and Home Assistant builds entity names from them. The header lets the vendor's web site talk to the thermostat for functions that we leave out (decision 0008).

## 20. Setpoints from elsewhere and the screen (B86)
**Evidence.** The refresh of the heating page rounds a foreign setpoint and stores it [E]. It depends on the page on show: on the menu page 21.3 stays 21.3, on the start page it becomes 21.5 [E]. The page's help calls the step
the "increment used by the dial" [W], and MQTT values are rounded to 0.01 on purpose [C]. A hold of 16.3 is ended by it as if a person had turned the ring [E]. No purpose can be named, so it is an oversight.

**Options.** (a) The screen never stores by itself, values stay as sent. (b) Every source rounds to the step. (c) As (a), but without limits.

**Decision: (a), with the limits of the dial applied where a value arrives** (MQTT, WebSocket, schedule, hold) and when the limits themselves are changed.
A touch behaves as before: ring and buttons end on a multiple of the step, so "+" from 21.3 gives 22.0. The web dial does the same.

**Reason.** Safety: the ring was the only place that kept a schedule entry of 45 °C at 30, so (c) would open a hole. Intent: the step belongs to the dial. Users: Home Assistant shows what it sent, also with °F, where 70 °F is 21.1 °C.
**Against it:** after 21.3 the "+" jumps by 0.7 K, which looks odd once.

## 21. Home page while the connection is lost (B91)
**Evidence.** Two "+" and "manual" while offline were sent 5 s after the connection came back, without a word [P: original page in a browser]. The dial has a grey `locked` state that nothing sets, and the hold buttons on the same page
are blocked while offline [C, P]. So the vendor treats offline as "no control" elsewhere: an oversight.

**Options.** (a) Lock the dial, keep nothing. (b) Keep only the last value and send it. (c) As (b), but only for some seconds.

**Decision: (a)**, from the moment a connection is lost until it is back. Not during loading: there the dial does nothing before the first message anyway.
**Reason.** Safety: a phone that wakes up hours later must not switch to manual. Intent: the locked state exists. Users: a grey dial says at once that nothing will happen.
**Against it:** with a short gap in the Wi-Fi one has to tap again.

## 22. Heating curve with a handle at a limit (B104)
**Evidence.** Offset 54, slope -1.2, CH max 65; one key press each [P]: "up" on the warm handle gives 47.5 / -0.7, "up" on the cold handle 47.3 / -0.75, "down" on it 46.5 / -0.7. The first handle shows a wrong other end, the second a jump of its own.
The vendor changed it in 3.0.1.alpha: an oversight.

**Options.** (a) Handles stay at 15 and -25 °C, and the line is computed with the unlimited value of the other handle. (b) As 3.0.1.alpha: a handle stands where the line meets the limit, and moves sideways too.

**Decision: (b).** The same key presses give 54.4 / -1.16, no change, and 53.4 / -1.16 [P, the vendor's 3.0.1.alpha file].
**Reason.** (a) cures only the first case: the cold handle is drawn at 65 while its line stands at 84, so its own first step still jumps, or nothing visible happens for 19 steps. Also the vendor's intent.
**Against it:** a larger change; sideways moves are new to users of 3.0.0. Spec 03e, 9.2 (W19) and its section on the curve describe (a) and must follow.

## 23. Screen wake and the link to the STM32 (B112)
**Evidence.** A wake during an update leaves the STM32 without a program [E]. No purpose can be named: an oversight.

**Options.** (a) No wake until the update has ended. (b) Wake the screen before the update and keep it on. (c) The update repeats a lost step.

**Decision: (a).** **Reason.** Safety: nothing else touches the pins while there is no valid program in the STM32. (b) needs a wait between two tasks and fails if the update starts in the middle of a wake. (c) changes the protocol and
cannot tell a lost byte from a slow chip. **Against it:** the screen does not react for up to half a minute; the person doing the update is at the web page.
An update that is requested while a wake is running must wait for its end (about 121 ms).

**Normal operation** loses one request or answer per unlucky wake [E]. There the wake waits for an open answer, at most 1 s (OpenTherm allows a boiler 800 ms [W]); if the request before stayed without an answer it does not wait, there is nothing to save.
A request that falls into a wake waits for its end. The light usually comes less than 0.3 s later than now, with a slow boiler up to 0.8 s. A message the STM32 sends on its own at that moment can still be lost; the next one follows.

**One lock for the two lines (also B120).** Accepted: the proposal "one owner for GPIO 11 and 12", with these changes. It covers the start (B120), the wake in normal operation and the update.
1. The UART set-up waits for the panel's commands **without a limit**. They hold the lines for 120 ms plus their running time (measured: 192 to 311 ms after the start of the display task [E]), so a limit of 120 ms can end just too early and bring B120 back.
   Only the display task can hold the lock then; if that crashes the unit restarts, and `main` has its watchdog of 30 s.
2. The lock exists before the display task is started.
3. The wake takes the lock first and looks **then** whether an answer is due; if so it gives the lock back. The other way round, the `OT` task on the other core can send in between. Limit of the waiting: as above, not 210 ms.
4. A wake that waits for an answer is remembered. A wake refused by an update is forgotten. Until the picture is there a touch does nothing else.
5. The update takes and gives the lock in the same task, on every way out. The functions it uses to set up the UART again do not take it (it would wait for itself). The UART driver is removed only after a running `receive()` has ended. If the update runs
   in `main`, it reports to the watchdog (28 s for 64 KiB, limit 30 s).
6. **No restart during the update:** `/restart`, the restart of the Bluetooth part and the end of an ESP32 update wait for its end. An ESP32 update does not start during an STM32 update, and the other way round. The original checks neither [C 0x4202d224];
   a restart after the erase has the same result as B112.
7. A word that did not get the lock is **not sent** (the original sends after 50 ms without the lock). The link does not repeat it: it waits 2 s and goes on with the next ID, as after every silence of the STM32. This can only happen during an update.
8. An update that is refused says so in the web answer.

**Times.** A word is at most about 121 ms late: 1.12 s between two words against 1.15 s. `main` never waits for the lock after the start. **Dead end:** none found: one lock, nobody waits for anything of another task while holding it, no task is ended from outside.
**Left over [?]:** if the STM32 sends while the panel's commands run, both drive GPIO 11; a lock on our side cannot prevent that. For the bench: picture after 50 wakes.

## 24. Hot-water page of the screen says "Heating" also while off (B114)
**Evidence.** The label stands where the heating page has its status line, in the same size. Its variable is only written when the page is built, never by the refresh, while the one of the heating page is [C 0x420186a7]. With the "off" button
lit it still says "Heating" [E]. The web page has "Off", "Heating", "Idle" in this place, from `w_mode` and `w_action`. As a title it would be wrong: the menu calls the page "Hot Water". So: a status line that was never connected.

**Options.** (a) The three words of the web page. (b) No text. (c) As the original.

**Decision: (a),** same rule as the web page, place and colour as now. **Reason.** Intent and consistency; "Heating" looks as before when it is true. **Against it:** it could have been meant as a caption, "heating to 55 °C".

## 25. Extra step after a held "+" or "-" (B115)
**Evidence.** "+" held for 1 s from 20.0: 22.0, and 22.5 after the finger is lifted; held for 0.45 s: 20.0, then 20.5 [E]. The handlers take `LONG_PRESSED_REPEAT` and `CLICKED` [C]; LVGL sends `CLICKED` after a long press too, and its own examples use `SHORT_CLICKED`.
Nobody wants a value other than the one on which they let go: an oversight.

**Options.** (a) `SHORT_CLICKED` instead of `CLICKED`. (b) `CLICKED` counts only if there was no repeat since the press. (c) As the original.

**Decision: (b).** **Reason.** With (a) a press of 0.4 to 0.5 s would do nothing: too long for a short click, too short for the first repeat. (b) changes only the case after a repeat. **Against it:** people used to the extra step stop one step too early at first.

## 26. Long status lines on the screen (B116)
**Evidence.** The code puts all texts of the fault flags into one line [C]; with five it is 1,062 px wide on a 480 px screen, and the visible part shows neither the number nor the last fault [E]. A wrong MQTT password gives a line of 63 characters [C].
The texts were written to be read: an oversight.

**Options.** (a) Scroll texts wider than 400 px. (b) Cut at the end with dots. (c) Two lines. (d) As the original.

**Decision: (a).** **Reason.** Everything can be read, nothing moves on the page, and all texts up to 400 px look as before. (b) hides the second fault, (c) is not enough for the longest texts and pushes into the number below.
**Against it:** a moving line needs steady drawing; only while such an error lasts and the screen is on.

## 27. Calibration, boiler that ignores ID 14 (B107)
**Evidence.** 36 runs of the original's control pass with a simulated boiler and house, 12 variants [M]: with no stored value 64 to 135 burner starts a day, with the stored setpoint 24 to 52, with the right value 28 to 61. Price of the stored setpoint against no value:
-1 to +8 % fuel, room 0 to 0.56 K warmer. With CH max 56, 56.4 is stored against a true 55: no difference. 3.0.1.alpha has the same step [C].
**Options.** (a) Store nothing. (b) Lower the 70 %. (c) Copy. (d) Estimate from the modulation: needs ID 15, and the original's own formula gives about 42 instead of 56. (e) Tell the user: the result looks like an honest 62 to 68, so the message would often be wrong.
**Decision: (c).** Safety is equal, because CH max and `emitterCap` limit both. The page offers the calibration to improve low-load pulsing, and (a) and (b) give the opposite. Smallest change.
**Against it.** The page and the log say that such a boiler gets no result, and it costs gas. Would change it: a real log without short cycling when no value is stored, or the simulated house showing under 1.5 times the starts, or an owner who prefers gas over starts.

## 28. Lowest power above 5 %
**Evidence.** By OpenTherm ID 17 = 0 is the lowest power, so the check follows the standard. The burn tracker (04, 4.9) reads the same number as per cent of full power, so the firmware disagrees with itself. No report of such a boiler.
**Decision: copy.** A sensible purpose exists, heating is not affected, and "reset" clears the mark. **Against it.** Such a boiler loses calibration and "maximum modulation 0" without cause. Would change it: one log with ID 15 = n, ID 17 steady near n, a lower limit, and the water below the setpoint.

## 29. Long web password (B111)
**Evidence** [E]. 153 bytes: login works, Bearer gets 401. 50 "ä" written as `\u00e4`: login 400. The page says that automations send this password as a Bearer token, so the limit of 152 there contradicts it.
**Options.** (a) Refuse above a limit. (b) Longer `/login` only: every limit leaves the same gap. (c) Both, with one limit.
**Decision: (c).** 241 bytes of UTF-8 after the escapes, so all that works today can be set again. Body of `/login` up to 1,536 bytes, Bearer up to 241. **Against it.** An odd number, and three places change.

## 30. Wrong passwords at the login page and by Bearer
**Rule.** One counter and one lock for both ways, with the times of the original. A wrong password that equals one of the last 4 different wrong ones is refused, but does not count: a script that still has an old password must not lock the page, and whoever guesses never tries the same one twice.
**Options.** (a) A lock of its own for Bearer: doubles the guesses. (b) A correct login always works: the lock would no longer limit anything. (c) Per address: more state, and it fails behind a proxy. (d) A repeated wrong password does not count.
**Decision: (d).** The number of possible guesses stays the same. Microsoft Entra does it with three hashes [W].

## 31. Switch for the open window detection
**Evidence.** The vendor describes the function without a switch [W], so it is a missing function, not a fault. The three requests are about 3.0.0, where 0.1 K was enough; our 0.5 K does not cure Home Assistant changing rooms (17 to 15 °C).
**Decision.** Not added by this procedure, because it is an added function. Recommended: a false alarm costs 30 min of heat, and nothing changes for others. **Added on 2026-12-29: `features/F06-open-window-switch.md`.**
**Ready form.** Key `openWindowEn`, bool, default on, missing = on, in the backup. Hybrid page, "Comfort & heating curve", below "Quick setback": "Open window detection", help "Heating pauses for up to 30 minutes when the room cools down suddenly. Switch it off if the value comes from changing rooms or a place
near an air conditioner. Default: on." Off: 4.8 is skipped, `winUntil`, `winRoom` and `winCount` are cleared. **Against it.** One more setting; forgotten, it heats with the window open.

## 32. Broken JSON (B42)
**Evidence** [E]. `/api/set` today: `{"roomTemp":21.5,}` gives 21.5; `{"roomTemp":21,5}` 21.0; cut `{"roomTemp":2` **2.0**; `21.5 °C` 21.5 and `71.6 °F` 71.6. MQTT `schedule` already refuses all broken JSON and logs it; only `config` applies the part.
**Options.** (a) Refuse all. (b) Take what is complete and has one meaning. (c) Take what is read, as now.
**Evidence, added** [E]. Home Assistant writes `unavailable`, `unknown`, `None`, `nan` or nothing where a sensor is down. The original uses what stands before it and loses what stands after it. `null` means "not given" for every key.
**Decision: (b), in two groups** (revised the same day; the first version refused Home Assistant's words, which would have stopped the heating although the room sensor was fine).
(1) Everywhere: one comma directly before `}` or `]`; `True` `False` `None` as `true` `false` `null`.
(2) Only in `/api/set`, `/pid-ierr`, `/save-config` and MQTT `config`, and only directly in the outer object: `unavailable`, `unknown`, `none`, `nan` in any case as the complete value, or no value between the colon and `,` or `}`, count as `null`. The key is skipped, never 0, and is no sign of life for the sensor.
In these messages each key stands alone; in `/hold` and in a schedule a missing value changes the meaning (a hold without end, a lost point), so there it is broken JSON.
Refused everywhere: a missing end, doubled or leading commas, comments, units or letters after a number, `inf`, other words (`on`, `boost`), unknown escapes, 11 levels, a UTF-8 mark.
**Reason.** Safety both ways: a refused room value ends in "heating off", a cut one in 2 °C. The reader already takes single quotes, so the rest of a printed Python dictionary belongs to it. Units can be °F.
**Visible.** A refused body gives 400 "The body is not complete JSON (byte 17); nothing was changed" and a log line; Home Assistant's `rest_command` logs a warning from 400 on [its source, 2025.12.0]. MQTT: the log line that the original writes for `schedule`.
If `/api/set` was refused and no room value has been accepted since, `sensorState` is `WARNING`: the original has this word, and Home already shows "MQTT · WARNING" in the fault colour. After 16 min it is `FAILED` and "Sensor error", as before.
**Against it.** A template that is always wrong gets 200, as today. An unknown word beside a good room value still costs the room value.

## 33. Dial on the web page: end of a drag (B126, B127)
**Evidence** [P: original page in a browser, simulated thermostat]. Right mouse button at 26: `c_target=26`. Touch taken away by the system at 24: `c_target=24`. Mode set to `off` by a message, lifted at 26: `c_target=26`. Mode set to `manual` (45.0) by a message, lifted at 23: **`c_target=60`**.
Held still for 2.8 s, message with 18: knob at 18, `c_target=18`. "+" then "Manual" within 2.5 s: 60.0 shown instead of 50.0, "+" sends 60.5.

**Options** for each: (a) as the original; (b) send only what was chosen in this mode and let go of.
**Decision: (b) for all five.** A target from a message is ignored while a drag is on, and for 2.5 s after an own change **in the same mode**. A change of mode, a lost connection or a cancelled touch ends the drag: nothing is sent, the thermostat's value is shown.
After a change of mode the dial shows "–" and takes no input until a target for that mode has come (normally within 0.1 s).
**Reason.** Safety: nobody chose 60 °C. Consistency: a target belongs to the mode it was set in (03c 4.7). Users: the right button opens the browser's menu everywhere.
**Cancelled touch, less clear.** The original asks for `pointercancel` and treats it like letting go, perhaps on purpose. But the finger was on its way, and somebody who has just got a call does not see what was sent. **Against it:** a value that was already right is lost and must be set again; the page shows that.

## 34. Thermostat gone without closing the connection (B129)
**Evidence** [P]. 16 s without a message: still "Online", and "+" shows 21.5 as if accepted. The thermostat sends every 5 s and after each change.
**Options.** (a) As the original. (b) Lost after a time without a message. (c) The page asks regularly. **Decision: (b), 12 s:** two messages missing and 2 s for a slow Wi-Fi. (c) needs an answer in the firmware that the original does not have.
**How.** Open the new connection at once and drop the old one without waiting for its `onclose`, which can take long for a partner that is gone. Then as after every loss: no. 21, a new try every 5 s. A page that comes back into view with a last message older than 12 s does this at once.
**Against it:** a gap of more than 12 s in a bad Wi-Fi locks the dial for a moment.

## 35. After "Save schedule" (B128)
**Options.** (a) As the original. (b) Load again and show the message afterwards. (c) No loading: read the values again and draw them. **Decision: (c).** The user stays on the day they work on and sees what the thermostat stored. The page is locked until the answer is there, so nothing typed meanwhile is lost.
If saving worked but reading fails, the message stays "Schedule saved" and the page keeps what was sent. **Against it:** something else on the page that changed meanwhile is not renewed; nothing there needs it.

## 36. Sensor list on the screen (B132, B134)
**Nothing stored, page left without choosing.** Options: (a) as the original, the first address found is stored; (b) store only a tapped one; (c) as (a) if exactly one was found.
**Decision: (b)** [C 0x42016c04, E]. Safety: the order of the list says nothing about whose thermometer it is, and a wrong one controls the heating without a message. (c) has the same flaw. Until something is chosen the field shows "Choose a sensor".
A tapped address is stored at once (B67), and the field shows the stored address. In the original a new scan keeps the line number, not the address: second line tapped, list found again in another order, and the menu button stores a third thermometer [E].
**Against it:** with one thermometer in the house the original's way saves a tap; now somebody who overlooks the text has source Bluetooth without a sensor. That is not silent: "Sensor error", and the rules for a failed sensor.

**Address found while the list is open.** Options: (a) as the original, freed memory is shown; (b) close the list (ours until now); (c) let it grow; (d) leave it as it is and add the new ones when it is closed.
**Decision: (d).** The list opens upwards: if it grows, every line moves up under the finger; if it closes, the tap lands on the tiles behind it, and with five lines or more that can change the source. (d) is also the smallest change: skip the adding while the list is open; the next pass after closing does it.
**Against it:** who opens the list at the start of a scan sees the new ones only after opening it again; the arrow keeps turning meanwhile. The same rule for the list of Wi-Fi networks.

**Tap on the lower edge** (y = 380 with three lines): the last line, as ours. LVGL itself means it that way; the original counts one line too many.

## 37. Field changed while a save is running (B136)
**Evidence** [P]. CH min 41, Save, Kp 12 before the answer: only `chMin` was sent, then no save bar, and Kp 12 stands on the page. No purpose can be named.
**Options.** (a) As the original. (b) Only what was sent counts as saved. (c) Lock the page until the answer is there. **Decision: (b).** Safety: the page must not show a control value that the thermostat does not have. (c) takes the focus out of the field somebody is typing in.
The schedule page locks (no. 35), because there everything is drawn again after the save. **Against it:** the save bar stays after "Saved", which may look like a failure; it is true, though.

## 38. Warning "No outside temperature" (B137)
**Evidence.** Message 27 given up, or exactly 0.0 °C: `outsideOtTemp` 8.0 or 0.0, `outsideTemp` `null` [E]; the page shows no warning, "Source status" a value [P]. WeatherAPI picked but not saved while the curve runs well: the warning appears [P].
**Options.** (a) As the original. (b) Judge what the control has. (c) (b), and a warning for a choice that is not saved too. **Decision: (b)**: stored `heatingAlgorithm` is the curve and `outsideTemp` is `null`; asked again directly after a save.
**Reason.** Safety and intent: the text says "heating stays off", so it must be there when that is so, and only then. For a choice that is not saved, "Source status: No data" beside the field says enough. For the sources that go on heating see no. 2.
**Against it:** somebody who picks the curve without a source is warned only after saving.

## 39. Tab bar with the keyboard (B138)
**Evidence** [P]. Heating page: one stop, "Menu"; Enter and Space open nothing; arrow right opens Home, and a change that was not saved is gone.
**Options.** (a) As the original. (b) One stop, arrows move the mark, Enter opens. (c) Each tab a stop, Enter and Space open, arrows open nothing. **Decision: (c).** The three lead to pages and a menu, they are links and no tabs of one page; Tab and Enter is what everybody tries first. The pages behind the menu cannot be reached by keyboard otherwise.
**Against it:** two more stops on the way through a page; whoever used the arrows must use Tab. Leaving a page with unsaved changes asks nothing, with the mouse neither: as the original.

## 40. When is 10 or less "off" (K05)
**Changed by F10 (2026-12-30):** CH min is no longer the PID's floor. The PID's lower bound is 10, or the setting `pidFloor`; the switch is now called `idle_is_off`. Everything else below stays.
**Rule.** "Off" is a decision, not a number. With `idle_is_off` on, 10 = off only for: PID at or below its lower bound (10 or the PID floor), Hybrid with its result 10 (ch off), link lost, `ch_enable` 0. NaN (band off, no room value) stays off.
Every other wanted flow is a request and goes through limits(w) of the original unchanged, also at 10 or less: curve, constant flow, manual setpoint, `sensorFailSp`.
**Evidence** [E], room 18, 22 or 26, target 20, CH min 40, CH bit / ID 1 of the original: curve 4 at room 18: 1 / 40, at room 22: 0 / 10; constant 5: 1 / 40; manual 5 or 0: 1 / 40; sensor failed, `sensorFailSp` 5: 1 / 40; PID, room 26: 1 / 40 (= K05); Hybrid, room 26: 1 / 40.
Simulated house, one week, curve 40/-2.5, CH min 40: with every 10 taken as "off" 14.7 burner starts a day and a room 2 K below the target; lifted 11.3 and 19.8 to 20.7 as in the original. Hybrid, warm start: lifted it never goes off (61 starts a day, 25.6 °C), off 7.7 starts and 20.7.
**Reason.** The page says "never asked for less than this while heating is active": that is what the original does for curve, constant flow, manual and fail-safe, so no oversight. Hybrid computes "off" itself and the common path undoes it.
Many stored manual setpoints are 0 (editing CH min while CH max is 0, 03a 3a-1): manual mode has to heat with them as in the original.
**Against it.** Who writes manual setpoint 0 or 10 to mean "off" gets CH min and no room limit, as in the original; there is mode off for that. The PID floor patch leaves Hybrid alone, so that half goes beyond "like the PID floor patch".

## 41. Reach assist of Hybrid (B139)
**Rule:** 04, 4.13 "Ours". **Oversight:** the page says "Learns automatically ±1 K/day" and "Once per night ... by up to ±1 K", and calls the assist "Catch-up boost". The original has the fault without our fixes too (windows open 90 min every morning: learned flow 85 after 5 days); B72 and B73 make it an everyday case.
**Evidence:** simulated houses, 14 to 28 days, one rough house model. Learned flow at the end / hours a day more than 1 K too cold / fuel in kWh a day:

| House | Original | Fixes, assist as original | Assist waits until warm once | Temporary |
|---|---|---|---|---|
| setback, cold, light | 48 / 16.0 / 66 | 85 / 3.5 / 91 | 70 / 5.0 / 86 | **70 / 4.7 / 86** |
| setback, cold, heavy | 48 / 16.0 / 65 | 85 / 7.3 / 85 | 55 / 15.8 / 79 | **55 / 7.6 / 81** |
| setback, mild, light | 53 / 16.0 / 31 | 78 / 3.2 / 50 | 55 / 6.1 / 41 | **55 / 5.2 / 43** |
| setback, small radiators | 85 / 9.0 / 96 | 85 / 6.5 / 97 | 82 / 11.9 / 92 | **82 / 9.6 / 95** |
| steady 21, small radiators | 85 / 4.8 / 98 | 85 / 5.6 / 99 | 85 / 5.6 / 99 | **73 / 5.3 / 98** |
| 5 days away at 15, heavy | 75 / 0.4 / 79 | 75 / 0.3 / 80 | 51 / 10.4 / 68 | **54 / 0.3 / 77** |
| window open 90 min daily | 85 / 2.3 / 100 | 85 / 2.0 / 103 | 85 / 2.0 / 103 | **58 / 3.0 / 98** |

**Not chosen:** waiting (in a heavy house the assist then never runs); ending at once below 0.8 K (74 instead of 34 burner starts a day); an own limit for the addition (hardly any effect).
**Against it.** With too small radiators and a night setback the first weeks are a little colder than in the original (9.6 against 9.0 h a day over 28 days, better after 60). Only together with B72 and B73: alone it makes that house colder.
**Not modelled:** heat pump, a restart during the boost.

## 42. WiFi page of the screen: a new scan (B140)
**Evidence** [E]. "Garage" chosen in the third line, `abc` typed, new scan: the field shows "Neighbour", OK stores `Neighbour` with `abc`. The same names in the same order also go back to the first line. The reason is known: LVGL's `lv_dropdown_set_options()` sets the choice to 0. A side effect of the call, no intent.

**Options.** (a) As the original. (b) Keep the choice only if names and order are the same. (c) Keep the name if it is still found, else the first line. (d) As (c), else nothing chosen and OK does nothing. (e) The name in the field stays always; if it was not found, it stays in the list as its first line.
**Decision: (e).** One rule: a scan never changes what the field says, whether it was tapped or not. Only while the field still says `SSID` the first line is chosen.
**Reason.** Safety: OK restarts the unit; with the wrong network it is off the network, and pushed room values stop. (b) fails as soon as two networks change places. (c) stores a network nobody chose. (d) is a dead button without a reason on the screen.
A network missing in one scan is often still there, and the sensor list treats the stored address the same way (no. 36).
**Password:** stays, in the scan and also when the user picks another name, as in the original. It belongs to a name that no longer changes by itself, and some type it first.
**Against it:** the list can show a network that is out of reach; OK then stores it, as it stores an empty name today.

## 43. Console: `wifi set <name>` without a password (B143)
**Evidence** [E, 0x42027938]:

| Typed | Original | Ours |
|---|---|---|
| `wifi set MyNet pw`, `wifi MyNet pw`, `j MyNet pw` | stores MyNet / pw, restart | same |
| `wifi set MyNet` | stores "set" / "MyNet", restart | usage text |
| `wifi reset now`, `wifi scan now` | stores "reset" or "scan" / "now", restart | usage text |
| `wifi`, `wifi set`, `wifi set My Net pw` | usage text | same |
| `wifi scan`, `wifi reset` | scan; reset into set-up mode | same |

**Reason.** The vendor's own texts ask for a password (`wifi set <ssid> <pass>`). A forgotten word must not take the unit off the network. Storing "MyNet" as an open network would do that too.
**Against it:** a network without a password still cannot be set by console, as in the original; set-up page and screen can. A network really called "set": `wifi set set <password>`.

## 44. Settings that cannot be opened (B144)
**Oversight:** the original is made for going on. It logs the error, loads the defaults, its write functions return at once, and `/system-status` has `nvsStatus` `FAILED`. Only the display task waits for the wrong flag. [E `failed-start nvs-open`, run twice; C]
**Rule** (05e, 3.1):
1. One more try after 100 ms, then never again until the next start. No restart because of it: if the fault passes, the next start finds everything.
2. All settings have their defaults. **The mode is then `off`**: no heating until somebody switches it on, at the screen or by the page; hot water stays allowed. What is set works until the next restart.
3. The program never erases by itself. While the storage is closed, every action that resets settings or Wi-Fi (screen, page, console) erases the whole partition `nvs` and restarts. A button that only restarts erases nothing, here too: 1.0.0 did (corrected on 2026-12-31).
4. The screen says `Storage error` in the status line, after `Sensor error`; page and API say `nvsStatus` `FAILED`; the page shows it in red (the original without a colour) and has a notice on Home that says what to do.
5. Without Wi-Fi data the unit is in set-up mode, like a new one. No error of the network part may stop the start or the control.

**Reason.** *Mode off:* with unknown settings 21 °C and PID mean water of up to 80 °C, because CH max is not known either, and that can damage floor heating. It may also be summer, or the mode was off. *No erasing:* "written by a newer version" and a read error leave the data intact;
the usual ESP-IDF example erases, but there nobody loses a learned curve and a schedule. *Reset buttons:* they exist, and they are what a user tries anyway.
**Against it:** a family away in frost gets no heat, as in the original. Heating to a low temperature on its own would help, but is a new function with its own risks, for a fault nobody has reported.
**How sure:** very for going on and for not erasing; 80 % for mode off.

## 45. "Send the modulation limit 3 times" (B145)
**Why three times** [W V02#12, K66]: a Lemax boiler jumps to the limit power at each word. The vendor: the command is to go out "once after startup, and then if user changes" the value; 2.2.2 made it three. So it is the cure of a real problem and stays; three instead of one can only be meant against lost words.
**Evidence** [E], option "3 times", limit 60 %:

| Boiler | ID 14 at |
|---|---|
| healthy | 14, 79, 144 s, then never |
| silent from the start | turns at 29 min, 2 h 42 min, 4 h 55 min. Back after 6 h: **never gets the limit** |
| STM32 silent from the start | 59, 332, 605 s. Back after 30 min: **never** |
| answers everything except ID 14 | three turns of 60 s, then never. With "repeat" one every 126 s for ever, and each turn counts as a lost boiler for about 2 s |

**Decision.** A word counts when the boiler has answered it in any way (WRITE-ACK, UNKNOWN, INVALID), or has ignored it while it answered the words before and after: the same rule as for IDs 56 and 57 (D4, `IgnoredWords`). Still at most three, so nothing is sent constantly to a boiler that hears.
The last line of the table is why ignored words must count.
**Everyday cases:** repetition on, the default: no change. Healthy boiler: the same words at the same times.
**Not changed:** a boiler that forgets the limit in its own power cut after it has heard it. That is what the option "repeat" is for ("for boilers that reset it on their own").
**Against it:** a boiler that hears, but whose answers do not arrive, gets more than three words; at most one turn a minute, and only until the link is good again.

## 46. Hot-water setpoint and the boiler's range (B146)
**Oversight:** the release notes of 3.0.0 say "DHW setpoint is now limited to the range reported by the boiler"; its code does not do it, 3.0.1.alpha does [C 0x42021490, 0x42020804].
**Taken over:** a range counts if 0 <= lower < upper <= 100 (signed bytes). Otherwise it is not stored, and 30 to 70 stay, as before the first answer. ID 56, own setpoint or boost, is limited to it; the stored setting is not touched. `w_min`, `w_max` for the page's dial.
**Two more checks, ours:** upper > 30 and lower <= 60. A wrong range that looks right could otherwise make hot water cold (0 to 10) or hotter than the user wants (70 to 80). No boiler with such a range is known; for a wrong range between them the user sees the dial's ends and loses a few degrees, as in 3.0.1.alpha.
**The dial** stays inside 30 to 80: from max(30, lower) to min(80, upper). Screen and Home Assistant keep 30 to 80, as in 3.0.1.alpha; the word is limited anyway.
**Side effects:** boiler that reports 0/0: the weekly run starts now, it was refused before. "Run the boost now" with an upper bound of 55 sends 55 instead of 60, which the boiler would have to refuse. A boost that never lowers (B82) comes first, the limit after it.
**Against it:** a setpoint below the lower bound is raised. The other way the boiler refuses it and keeps its own value, which can be higher still.

## 47. Weekly hot-water run while the boiler is away (B147)
**Oversight:** the run checks what the boiler can do, but with values from before the loss. If the boiler has never answered since the start, the same code waits for it. The page promises the run "once a week".
**Options.** (a) As the original. (b) Start only while the boiler is not lost (02, 4.12), asked every minute between 02:00 and 02:59. (c) Done only after the boiler has acknowledged the 60 °C word. (d) As (b), and if the boiler was away for the whole hour, 02:00 of the following nights until it has run.
**Decision: (d).** The typical case is a boiler switched off during a holiday: the tank has been lukewarm for days, and just then the original waits up to a week more. The debt is one flag in memory, not stored; it ends with the run, with a refusal, and when the setting or the day is changed.
**Not (c):** from the start of the boost to its first word it takes at most about 85 s, so (c) would only add the case of a loss within these seconds; and a boiler that refuses the word refuses it every night.
**Everyday case:** boiler there at 02:00: exactly as the original.
**Against it:** the run can come on another day than the chosen one. A link lost in the middle of the 60 min shortens the run, as in the original.
**Seen in passing, not changed:** on the Sunday in March on which 02:00 does not exist, the run is left out, and Sunday is the default day [C].

## 48. Longitude beyond 180 (L06)
3.0.1.alpha brings the longitude into -180 to 180, on the page and in the firmware (0x4202d6f4), and turns impossible numbers into 0. It came together with the new map on that page, which counts on when it is scrolled round the world. 3.0.0 and ours have no map: the user types or copies two numbers.
**As the original:** a wrong number is refused by the weather service, the source is not connected, and rules exist for that (B06). Repairing it hides a typing error: 2610 instead of 26.10 would become 90, a place in Asia, and 0 lies off the coast of Africa at 27 °C, so a heating curve would switch the heating off in winter.
**Against it:** who copies 386 from a scrolled map has to correct it by hand. If ours ever gets a map, the map must do the counting.

## 49. Set-up portal after a failed try (B149)
**Oversight:** the page asks for a new try after a failure, and ESP-IDF has a function for exactly this case, which is never called [E: with it the second try works].
**Decision.** After a failure the data are deleted, the portal stays open and takes the next try. Data are kept only after an address was received. The reason comes from the driver's event: 201 is "Network not found", all others "Incorrect password", as the page's texts are.
**Not taken over:** the original goes on trying with the refused data in the background, so a router that starts a minute later is found. With ours the user presses "Connect" once more; otherwise an old attempt would disturb the new one.
**Against it:** right data entered while the router is off are not kept. The original keeps them, but wrong ones as well, and nobody can tell them apart.

## 50. Retry for the Wi-Fi (B151)
**Oversight:** the code for it, with its log text "Retrying WiFi connect...", is there, but its condition cannot be met [E].
**Decision.** Attempts at each event as in the original. In addition: a network is stored, no set-up mode, no scan, no address, and 30 s since the last event or attempt: one more attempt. No restart because of the Wi-Fi, ever: heating does not need it.
**The start as well:** the driver has not said "started" within 30 s of `esp_wifi_start`: one more start, and after an error one every 30 s. Not in the original [E, 50 s in the emulator without a radio]. Once "started" has come, never again, so nobody at the set-up network is disturbed; if only that one message is lost, one second start comes about 30 s after the start [C, not tried with a phone].
**Side effects:** none while events arrive, which is the normal case. A router that gives no address for a long time: the attempt would break a link that is only waiting for DHCP, so with a link but no address the limit is 60 s [?].
**Against it:** if the driver refuses because the memory is used up, trying again does not help; that is what B150 is for.

## 51. State messages to the browsers
**Options.** (a) As the original, from the main loop. (b) In the web server's task, waiting for each browser. (c) As (b), and close the connection at the first failure. (d) No waiting at all: what does not fit into the buffer at once counts as a failure.
**Decision:** the web server's task sends, and only to browsers that have room; it never waits for one. A browser without room for 5 s is closed. Messages do not queue up: a new state replaces one that was not sent yet.
**Not (d):** a slow but living phone would be thrown out for a short gap in the radio.
**Side effect:** a living browser that is closed by mistake connects again after a moment and gets the full state (03e).

## 52. Stored integral after a restart without network (B155)
**Oversight:** the code sets an end to the start, 10 s, and refuses a retained message after it. The copy in RTC memory needs no network at all; it only sits in the same function, which the MQTT task calls.
**Evidence** [E, 0x42022018]: RTC 52, running integral 24, first network after 82 min: 52, whatever the message says (44, or none with RTC 0: stays 24). 5 h without network, value falls from 52 to 21: the copy is still 52.
**Options.** (a) As the original. (b) Give the copy up if the network comes late: every restart without network then starts at 30, although a good value is there. (c) Restore and save the copy without a network. **Decision: (c).**
**Everyday case:** network there within 10 s: no difference. Network after 15 s: the same value 5 s earlier.
**Against it:** after a power cut with a slow router the retained message still comes too late, and the PID starts at 30, as in the original.

## 53. "OK" for what was left out (B157)
**Rule: a bare `OK` means that nothing was left out.** (1) A value that cannot be taken is an error of the request: 400, the text names the field, everything else in the request is done. (2) A good value that is not needed now is no error: 200, and the text says so. (3) Nothing given is no error: `null` and the words of no. 32, unknown fields, an empty password: 200 `OK`, as the original.

| Request | Answer |
|---|---|
| `/api/set`: `roomTemp` or `outsideTemp` outside -40..85, whatever source is chosen | 400 `roomTemp is outside -40 to 85 °C` |
| `/api/set`: another source is chosen | 200 `OK, but not used: roomTemp (another source is chosen)` |
| `/api/set`: dropped as a jump | 200 `OK, but not used: roomTemp (more than 10 K from the last value; the next one counts)` |
| `/save-config`: wrong type, outside the limits, a 0 that is not taken, `webAuthEn` on without a password. The same for `skd_en`, `tz_id`, `tz` in `/save-schedule` | 400 `Not taken: chMin, webAuthEn. Everything else in the request is saved` (at most 5 names, then `and 3 more`) |
| `/save-sensor-config`: `mode` unknown or missing | 400 `mode should be BuiltIn, MQTT, Bluetooth or External`; nothing changes |
| `/api/set`, `/pid-ierr`: no known field, or `null` | 200 `OK` |

**Several fields:** each is judged by itself, in every order. One of kind (1) makes it 400, and the text names it; else 200, and the text names all of kind (2). A good room value is used in every case.
**Oversight:** [E] the original answers every line of the table with 200 `OK`. Yes for (1): [C] the receiver returns whether it took the value, and nobody reads it; [E] four other requests of the original refuse with a text. No for (2): that values of a source that is not chosen are ignored is intended, so the status stays, and only the text is new.
**Why 400 and not 200 with the names, for `/save-config`:** the page and Home Assistant's `rest_command` look at the status only. With 200 the page would say "Saved" (B92). A restore stays at 200 with the names (03a, 3a-7): nobody typed that file, and the rest is what the user wants.
**Does a client compare the text with "OK"?** None found (2026-12-30). Looked at: the original's pages (3.0.0, 3.0.1.alpha: only the status counts), the vendor's open projects, its configuration overview (V13), the issues of its tracker that mention `/api/set`, and a web search; the only examples there are the names of the requests.
**Why 200 and not 400, with another source:** the request is right, the user has chosen otherwise. A script that sends room and outside, with only the room by MQTT, would get an error every minute although its room value is used; one that stops at an error (`curl -f`) would then send no room value, which ends in "heating off". `ierr` that "cannot be set now" stays 400: it is an order, not a reading.
**Everyday cases.** Room value pushed every minute, source MQTT: no difference. Sensor of the sender down (`null`, `unavailable`): no difference. Its sensor says -127: 400 and a warning in Home Assistant, which is right. Built-in sensor chosen for a week, the pushes go on: the same status. Page: it checks first, so 400 only comes if both disagree, and then it shows the text.
**Also.** MQTT `config`: one log line with the same text. `sensorState` becomes `WARNING` (no. 32) only if `roomTemp` itself or the whole body was refused while its source is chosen, not for `outsideTemp` and not by (2).
**Against it.** Whoever forgets to choose the source sees no error in Home Assistant, only the text in the answer and the source on Home. A script with a field that never worked gets 400 from now on. A misspelt field name still gets `OK`.

## 54. Numbers in `/hold` (B158)
**Rule:** `temp` and `minutes` are read like the numbers of `/api/set`: a number, or a text with a number. What cannot be read refuses the whole request, because a hold without its end or its temperature is another hold.

| `minutes` | Original [E] | Ours |
|---|---|---|
| 30 | 30 min | the same |
| missing, `null`, 0 | default: boost 60 min, away and vacation without an end | the same (boost: F07) |
| `"30"`, `30.0`, `"30.0"` | default | 30 min |
| 22.5 | default | 23 min: a fraction counts as a full minute, so 0.4 never becomes 0 = "no end" |
| above 129,600 | 129,600; from 4,294,967,296 on the default | 129,600 |
| -5 | default | 400 `minutes should be 0 or more; nothing was changed` |
| `""`, `"x"`, `"unavailable"`, `true`, `[]` | default | 400 `minutes is not a valid number; nothing was changed` |

`temp`: `"24"` is 24 (original: default); missing or `null` = default; no number: 400 `temp is not a valid number; nothing was changed`. Rounding and limits as before (03b, 4.5). `temp` is checked first.
With `off` both are not looked at: ending a hold always works. A refused request leaves a running hold as it is. The MQTT command `hold` (F09) follows the same rule, with a log line in place of the answer.
**Oversight:** yes. "Away" for `"120"` minutes gives 16 °C without an end, and the answer is "OK" [E]; `/api/set` of the same firmware reads such texts [E]. 3.0.1.alpha: the same [C].
**Options.** (a) As the original. (b) Refuse every text: a script that runs today would then get no boost at all, which is worse than the wrong length. (c) Read what has one meaning, refuse the rest. **Decision: (c).**
**Everyday cases.** Page: sends plain numbers, no difference. Home Assistant with a number field for the length: sends `30.0` [its source, `input_number`, 2025.12.0], today always 60 min, then 30. A calculated length that falls below 0: today 60 min of boost, then none.
**Why not in `/save-config` too (no. 53):** a setting that is left out stays as it was, and the 400 names it; here something else happened.
**Against it.** Somebody who got used to the 60 minutes gets the length that stands in the script. An empty text is refused, although it could mean "not given".

## 55. Orders just after a schedule point (B159)
**Rule: a point counts from its time on.** Whatever comes after it finds it applied: a hold goes back to its value, a boost adds to it, a setpoint replaces it until the next point.
**Evidence** [E], points 06:00 = 21 and 22:00 = 16, checks at :00, :20, :40:

| Order | Original | Ours |
|---|---|---|
| none | 21 at 06:00:20 | 21 at 06:00:00 |
| away for 10 min at 05:59:59 | then 21 | the same |
| away for 10 min at 06:00:00, :03 or :19 | then **16 until 22:00** | then 21 |
| boost for 5 min at 06:00:03 | 18, then 16 until 22:00 | 23, then 21 |
| setpoint 18 at 06:00:00 or :03 | 21 at 06:00:20 | 18 stays |
| early start running (21 since 05:55), away at 06:00:03 | then 21 | the same |

**Oversight:** yes. A hold is made to come back to the schedule (0x420270dc looks for the points it missed), and 1 s before the point it does. An automation at the full hour starts in the second of the point, so it hits this every day.
**Options.** (a) As the original. (b) Only look back at the end of a hold for the point of just before its start: the boost would still add to the old value. (c) Apply what is due before an order. (d) (c), and a waiting point is applied in the first pass after its time instead of at the 20 s check.
**Decision: (d).** With (c) alone somebody who stands at the thermostat at 06:00:05 still sees 16, presses "+" and gets 16.5 until 22:00; in the original the point would have corrected that. With (d) they see 21. It is one more comparison of two times in each pass.
**Checked against the other fixes.** B30, B32, B35: what they wait for (restart, switched on, new text or zone) is due as well, so a setpoint sent right after saving a schedule is not overwritten any more. B31: needed, or the point comes a second time. B33: the early start is not touched; a setpoint after the point ends it, as before. B34, B36, B148: same functions, no change. B37: without a clock nothing is due.
**Tried** [M]: a copy of our schedule and hold code with this rule, 400 runs of 4 h with a point every hour and 11,414 random orders, most of them within 45 s of a point, against "as if the point had been applied at its time": today 214 wrong setpoints, with the rule 0; the same with early start (170 and 0).
**Against it.** Schedule and Home Assistant both set something at 06:00: until now the schedule won, now Home Assistant does, because it comes a moment later. If its clock is ahead, the schedule wins.

## 56. Three follow-ups of the Hybrid fixes (B71, B72, B139)
All numbers [M]: our own code in the simulated house of the tests, 50 days, the last 7 counted. "Too warm" is more than 0.5 K, "too cold" more than 1 K, in hours a day between 6 and 22.

**A. The trim while idle feeds the night learning (B72).** After a setback the room is too warm for hours, nothing is requested, and the original's trim falls to -8.7 K; the next morning gets 29.3 instead of 37.9 °C (spec 04, H3). If it does not fall at all, the rest of the morning is still there at night and is taken for a curve that is too low: +1 K a night, up to 85.
The first decision was "falls while idle, but only to 0". Changed on 2026-12-30: a second reviewer showed that the learned flow then stays too high in mild weather and in light houses with sun, because there the original lowers it exactly by what the trim loses while the room is too warm.

| Learned flow at the end / hours a day too warm / too cold; simulated houses | Original | B72 off | first rule | **new rule** |
|---|---|---|---|---|
| 5 light houses with sun, 200 days | 58 / 3.0 / 2.4 | 58 / 4.0 / 1.6 | 65 / 6.2 / 1.1 | **58 / 4.0 / 1.6** |
| 8 °C outside, 21/19, setting 80, large radiators, 60 days | 40 / 0.3 / 2.8 | 40 / 0.1 / 1.8 | 80 / 6.2 / 0.4 | **48 / 0.3 / 1.5** |
| 54 cases at 4, 8 and 12 °C, 80 days | 51 / 0.9 / 6.0 | 52 / 1.2 / 2.1 | 53 / 1.4 / 2.0 | **53 / 1.2 / 2.0** |
| 24 cases at -6 and -1 °C, 21/19, 80 days | 54 / 0.5 / 9.5 | 49 / 0.3 / 6.5 | 52 / 0.4 / 4.1 | **51 / 0.3 / 4.2** |
| 48 random houses, 100 days | 55 / 1.3 / 7.4 | 52 / 1.7 / 5.5 | 53 / 1.9 / 5.3 | **53 / 1.7 / 5.4** |

**Decision.** While nothing is requested the integral moves as in the original. It falls to 0 at the lowest, and one below 0 stays, only
1. after the target was lowered by more than 0.5 K, until the room has once come down to the new target or the target is raised; also from every start until the room has once been at its target or below;
2. while an open window or the heating limit holds the demand back.

With heating off it stands still. B72 stays on by default.
Also tried: a night value counts only after 3 h of requested heat, or learning from a second integral. With both the house in the second row stays at 80.
**Reasons.** H3 is about cooling down after a setback, so the repair belongs there and nowhere else. The gain in the cold stays (4.2 instead of 9.5 h), and in mild weather the curve is learned down again as in the original. What is still warmer than the original in the table is the same with B72 off: it comes from the other repairs, which reach the target more often.
**Point 1, start:** the note "after a setback" is not stored, so a power cut at night would otherwise bring H3 back. The sequence of H3 itself begins without a change of the target.
**Against it.** One more state to explain. The learned flow can still end above the original's, up to 11 K in the mild cases and 13 K in the cold ones, but with B72 off it is the same 10 and 13 K. After 10 warm days the first cold ones begin with a lowered trim, as in the original: at a steady 21 up to 0.7 K below the target instead of 0.6 K; with 21/19 and 21/17 3.0 h a day too cold, as with the first rule (B72 off 4.0, original 9.1; average of 8 cases, 4 days). Not simulated: a long summer with the heating limit, a restart in the middle of a run. In the rows with 54 and 24 cases point 2 was missing; where both were run it changed next to nothing.

**B. A window pause and a change of the sensor (B71).** Our 5 minutes without detection also skip the rise that ends a pause, so with a warmer sensor heating stays off for up to 30 min; the original goes on after 1 s.
**Decision:** a change of the sensor ends the pause. It was found by a sensor that is no longer used.
**Against it.** If a window is open, up to 5 minutes and another drop of 0.5 K are heated. F01 changes back only after 5 min of good values, so it cannot flap.

**C. `emitterCap` below the learned flow (B139).** The nightly step cuts it to the limit at once, against our rule "1 K a day".
**Decision: as the original.** The user has set the limit, and the water is limited from the first second anyway. With floor heating, limit 40 and the setting left at 55, the curve fits after one night; at 1 K a day it takes two weeks.
**With it:** when a low limit is removed again, the learned flow stays low. The original gets out of it by its permanent boost (0.4 h too cold a day over 20 days). Ours did not: at such a low curve the boiler pulses (states 4 and 5), and there neither the boost nor the learning works, so the room stayed at 18 °C (15.6 h). The same happens with `flowAtDesign` 35 in a house that needs 58. So the boost may also rise in states 4 and 5: 0.8 h. In the 54 runs with a setting of 40, 55 or 80 that changes next to nothing (learned flow by 1 K at most).
**Against it.** The learned flow itself then stays low, with more starts (95 a day), until the user sets the curve or resets the learned values.
**Known limit, left as it is:** with `flowAtDesign` 35 two of 30 simulated houses stay at 18.2 and 18.7 °C at a steady 21, because above 1.5 K of error the integral stops and the boost never starts (original: 8 of 30). Starting the boost there as well cured both, but brought nothing in 27 random houses and made one clearly colder.

## 57. Building the pages and the boiler link at the start
**Question.** While `Display Setup` computes on core 1, `OT` gets no time there. Should it be tied to core 0, or get a lower priority?
**Oversight?** Not shown, so as the original. The weak spot is in the original's machine code (0x42010ad8), but the original itself could not be started in QEMU. By ESP-IDF's source a task without a core wakes on core 0, and on core 1 only if core 0 is busy with priority 20 or more at that moment.
**Evidence** [M]: our firmware in QEMU, no debugger, boiler answers after 100 ms, 12 starts each; ms from the first console line, lowest / median / highest:

| | Priority 20 (today) | Priority 1 |
|---|---|---|
| first word | 1196 / 1296 / 1470 | 1061 / 1203 / 1474 |
| main loop starts | 1474 / 1599 / 1988 | 1370 / 1548 / 1954 |
| longest gap between two words | 651 / 661 / 900 | 642 / 659 / 991 |

No difference beyond the scatter; the normal limit between two words is 1.15 s. Building the pages takes about 0.3 s there.
**If the building never ended:** 8 of 8 starts still sent a word about every 2 s; tied to core 1, none (1 run). Either way there is no heating, because `main` reads the answers and waits for the display, and the watchdog is to restart after 30 s (not seen: it is switched off in the emulator). No known fault of panel or touch makes the task hang (05e, 3.1).
**Options.** (a) As the original. (b) Tied to core 0: makes the usual case the only one, but then nothing can move away when Wi-Fi keeps core 0 busy. (c) Priority 1: `OT` always goes first, one number. (d) `main` goes on without the display: the only one that keeps the heating alive when the display hangs, but a new way through the start for a fault nobody has seen.
**Decision: (a).** The vendor has tuned this order, and nothing measured is better with a change.
**When it changes:** if B42 on the chip shows a gap above 1.15 s while the pages are built, or a first word later than 1.5 s after power-up because of them, then (c). It is measured above and needs no further decision.
**Against it.** The emulator's speed is not the chip's. If the chip needs seconds for the pages and they land on core 1, the boiler hears its first word late, which K53 shows can matter.

## 58. Which tiles on Home are pale (B105)
**Rule: pale means "this value is no longer renewed".** Nothing else makes a tile pale.

| `otStatus` | Flow, Flame, Pressure | Outside, source boiler (1, 6) or not yet known | Outside, any other source |
|---|---|---|---|
| "OK", "Fault" | normal | normal | normal |
| "No connection" | pale | pale | normal |

**Oversight:** yes, in 3.0.1.alpha.
- "Fault" is only shown while answers arrive (02, 4.12), so these values are current. The vendor's own name for the look is `stale`, and MQTT too leaves the boiler's values empty only without a connection.
- 3.0.1.alpha shows the boiler's outside value in the tile, so there pale was right. Ours shows the value in use (B44), which may come from MQTT, a weather service or the wired sensor; these have their own time limits and then show "–".

**Options.** (a) As 3.0.1.alpha. (b) The rule above. (c) "Outside" never pale: then the boiler's old value looks current again, with the default source.
**Decision: (b).** The page claims neither "old" nor "current" without knowing it, and B105 acts only in its own case, the lost boiler; otherwise Home stays as in 3.0.0. The source is in `/config-state`, which Home reads anyway. Not read yet, or failed: pale, because the default source is the boiler.
**Against it.** Somebody who knows 3.0.1.alpha misses the pale tiles at a fault. The row "OpenTherm" shows "Fault" in red, there as here.

## 59. Values in the storage that make no sense
**Rule: a value is replaced only if it has no meaning, does not fit into its place, turns the control around or takes away its end.** Then the default counts, a log line names the key, and the entry stays until that setting is saved. Being outside the limits of the page is no reason: somebody may have set it on purpose, and it works. A learned value has no such purpose: outside what the learning can give, it is replaced.

| Setting | Stored value | Ours | Log line |
|---|---|---|---|
| `dhwMode` | unknown text, also empty | **off**, not the default `water` | yes |
| flags | not 0 or 1 | default | yes |
| `HeatingAlgo` | above 3 | default, which is PID | yes |
| `OutTempSrc` | above 6 (3: see no. 65) | default, "Auto" | yes |
| `applType` | above 3 | default | yes |
| `OtMqttOut` | above 4 | default, no log | yes |
| `legionellaDay` | outside 0..6 | default, Sunday | yes |
| `minBurnSec`, `minOffSec` | outside 0..65535 | default | yes |
| `maxCyclesH` | outside 1..255 | default | yes |
| `maxPreheatMin` | negative | default | yes |
| `pidKp`, `pidKi`, `trimAuth`, `rampLimit` | negative | default | yes |
| `frostTemp` | above 30 | default | yes |
| `dhwSp` | outside 0..100 | default | yes |
| `mqttPort` | outside 0..65535 | default | yes |
| `tempSource` | outside 0..3 | default, built-in | yes |
| `modLevel` | outside 0..100 | default, 100 = no limit | yes |
| `memberId` | outside 0..255 | default | yes |
| `intSensOffs`, `extSensOffs` | beyond 126 steps, 6.3 K (127 to 129 in the storage) | default, 0: the same | yes |
| `RoomSpStep` | below 0.01, also negative | default: with 0 the ring jumps to the lowest setpoint, with a negative step "+" and "-" are exchanged [C, our screen] | yes |
| `RoomSpMin` | above 30 | default: no. 20 keeps the setpoint within the limits all the time, so the house would be heated to it | yes |
| `RoomSpMax` | below 5 | default, for the same reason: no heating | yes |
| `RoomSpMax` | above 30 | default, 30: it is the end of every target (see below) | yes |
| `learnM0` | outside 10..120, which is all that the learning gives (03b, 4.6), or no number | default, 30 | yes |
| `learnFad` | above 1 and outside 28..85, which is all that the learning gives with an `emitterCap` of 0 or 28 to 85 (04, 4.13), or no number | default, nothing learned: `flowAtDesign` counts | yes |
| `OwFaultCntIgn` | outside 0..10 | default: in ours the setting works (01, H16), and 255 jumps in a row, one every 5 or 20 s, would hide a broken sensor for up to 85 min | yes |
| `tz` | no valid rule | UTC | yes |
| `chMode` | no mode, also empty | **off** | yes |
| `bleSensorAddr` | no address | none | yes |
| any number | another type, or too long (8 bytes) | the same | yes |
| any number | too short (2 of 4 bytes) | default | yes |
| any number with a fraction | infinite or no number | default | yes |
| `roomSp` | above 30, for example 45 or 1000. No page can store that, a schedule point of the original can (03b, 4.1; B60) | default, 21, kept within the user's limits; the start writes nothing | yes |
| `roomSp` | otherwise outside `RoomSpMin` to `RoomSpMax`, for example -3, or 28 with `RoomSpMax` 25 (B60, B86) | in use the **nearer limit**, not the default; the start writes nothing, and the entry stays until somebody or the schedule sets a target or somebody changes the limits (03a) | yes |
| `schedule` | empty | no points | no |
| `schedule` | broken, for example `?` or cut off | default, no points; the entry stays | yes |
| every other number (hysteresis, curve, `chMin`, `chMax`, `manualSetpoint`, location, rest of the Hybrid group, `HaStatePeriod` 0, `RoomSpMin` below 5, `RoomSpStep` above 1, `OwFaultThrsh`) | outside the limits of the page | used | no |
| `sensorFailSp` | 0 | the same | no |

**"Heating without a limit" for the rest:** the flow never exceeds CH max and the limits of the boiler, whatever stands in `chMin`, `chMax`, `manualSetpoint` or the curve (`flow_limits.cpp`). `chMax` 300 acts as 44, as in the original; the default, no limit, would be hotter, so it stays. A very large hysteresis means "curve without the room"; the mode manual has no room limit either.
**`dhwMode`:** the exception to "the default counts", because this default switches something on, and the original leaves it off. A flag is different: the original only ever stores 0 or 1 (03a, 4.1), so another number comes from elsewhere, and for `frostProt` the default is the safe side.
**`mqttPort` 0** stays: the MQTT library then takes the usual port, 1883 or 8883 with TLS [C, our library].
**Requests.** `/save-config`, MQTT `config`, WebSocket, console and a restore refuse exactly the values that the start would replace, with the same function; so nothing is accepted and gone after the restart. What the original's own `/save-config` refuses beyond that (03a, 4.5: `mqttHaStatePeriod` 0, `sensorFailureSp` 0) stays refused there; a restore takes it, as in the original, because the start keeps it too. `roomSp` comes only with a restore or from the console: above 30 it is refused and the target stays. MQTT, WebSocket, screen and schedule limit a target before they store it, so none of them can store such a value. The answer is that of no. 53: 400 `Not taken: ...`; a restore stays at 200 and names them. `tz` is taken as it is. The page cannot send any of these values. One switch of its own for the requests (0005), so that the parity tests still see the original.
**`roomSp` too high.** Nobody can say of a number found in the storage that somebody asked for that heat, and the nearer limit would be the most heat that can be asked for. So it is treated like `frostTemp` above 30. Too low is different: the nearer limit is what the original does, it heats least, and 0 or -3 may have meant "off"; the default could heat. What a stored hold puts back at its end (`revert`) follows the same rule. 
**A schedule point above 30** counts as damaged in the same way: 21 is used, kept within the user's limits (no. 23; until then `RoomSpMax`, so 1000 gave 30, the most heat that can be asked for). Up to 30 a point is only limited to `RoomSpMin` to `RoomSpMax`, a low one too. The stored schedule stays as it is, and the page Schedule shows it so. One function, `target_of_point()`, gives the target to the control, to the early start, to "next point" on page and screen and to the end of a hold; Hybrid and Home Assistant take the target in use. So 45 gives 21, also at the end of a hold, with a restart and without.
**`RoomSpMax` above 30.** Every target, schedule point and hold ends at it, so a damaged one takes that end away: with 255 in the storage a target of 200 was used as it is, and a schedule point of 1000 gave 255 [our core, before this rule and the one for schedule points]. No normal way accepts more than 30: not the page, `/save-config` or MQTT. First 35 was kept, as something that somebody may have set on purpose; but then every number up to 255 has to be kept, because none between them is a border. 30 is the default and the nearest allowed value too, so nobody gets a limit that they do not know.
**Storage without a free place** (B190, B191). The web login is stored so that nobody is locked out at any moment, also not by the original after the way back: the password before "on", "off" before a password goes, and "on" not at all as long as no usable password is stored. What waits is in use and is named like every refused setting. A default that is refused is stored by erasing its entry, which needs no place; a missing entry means the default in the original too. While there is room, defaults are written as in the original. "Off" for the mode is stored before everything else, so that a power cut in a reset cannot leave a heating mode without the CH max that was set.
Not erased: `mqttIdTopics`, because the start chooses the topics if it is missing, and our own settings, which have a storage of their own.
Not chosen: a reset that always erases. The result is the same, but another version of the original could have another default, and the usual reset would differ from the original's without need.
Not chosen: the lower limit for too high a number, which would be a cold house without a visible reason. A fixed range of 5 to 30: -3 would heat to 21.
**Options.** (a) As the original. (b) The limits of the page for everything: simplest, but a working value set through the API would be lost; one user of the original runs `trimAuth` 20. (c) The nearest allowed value: no better for a value that was cut to size. (d) The rule above.
**Decision: (d).**
**Against it.** Two kinds of bad value, "strange but used" and "replaced", are harder to explain than one limit. Whoever goes back to the original gets the old behaviour back, because the entry stays. `pidKp` and `pidKi` both 0 still hold the flow where it is, whatever the room does; the page allows that, so it stays as in the original. Whoever comes from the original with a schedule point of 45 gets 21 instead of 45; the log names only a stored `roomSp`, not the point. Whoever has brought a `RoomSpMax` of 35 into the original with a restore, and uses a target of 33, gets 30 and 21; the log names both.

## 60. Restart pulse for the STM32 (F13, part 2)
**What F13 had overlooked.** "No frame of any kind" can miss a chip that has stopped working:
- The STM32 sends frame 3 (sensor, light) unasked every 5 to 20 s [W V22, V06#12]. If only its OpenTherm part hangs, frame 3 goes on and no pulse would ever come.
- The only report of a permanent loss with numbers (V02#58) shows 99 to 100 % time-outs. These are counted from frames 5 with status 3 (02, 4.12), so that STM32 was alive and talking. There not even a power cut helped, so it may be a broken part.
  Another report (V02#58, comment of 2026-12-23, cured by a power cut) says that no words of the boiler were sent by MQTT any more, which fits a silent chip. Which kind K61 is stays **open**.

**1. Times**

| Case with a healthy STM32 | Longest time without a frame 5 |
|---|---|
| boiler off or slow | about 1 s: every lost answer is reported, `B0000` in a user's log [W V02#32] |
| "not initialised" | none, that is a frame 5 with status 0 |
| its own start | about 1 s [W, the open component waits that long] |
| screen wake | 0.8 s (no. 23) |
| update of the STM32 | 28 s; does not count, and the count starts again afterwards |
| our main loop held up | as long as that takes. So each pass counts at most 1 s, and the check comes after the reading |

**Rule**

| | Chip silent | Boiler not heard |
|---|---|---|
| Condition | no frame 5 for 90 s, and at least 20 words sent in that time | no accepted answer for 10 min, although the chip reports |
| Again | always after 10 min | 10 min after the first and after the second pulse, then every hour |
| Switch | **on** | off |

- **90 s, not 60:** 60 s would be long enough to be sure. But the first word "heating off" after a loss goes out after 61 to 70 s (chip silent) or 61 to 308 s (boiler silent) [E]. Both limits lie behind it, so no pulse falls on a boiler that was last told to heat.
- **Chip silent: every 10 minutes, without an end.** A silent chip has nothing to lose. In the simulation a chip that stops again 30 min after each start is silent for 4.8 % of the time with this rule; with the hourly one it would be about half. With 60 min it is 2.4 %, with 2 min 80 %.
- **Boiler not heard: every hour, not every day:** in some reports the boiler heats at full power during the loss (K01; V02#32, 2026-09-05), in others the house gets cold. A day without heat at -5 °C outside costs about 9 K, an hour 0.5 K [own sum, time constant 50 h]. On a dead link a pulse costs nothing.
- **The count goes back** only when the boiler has answered and the last pulse is an hour ago. Otherwise a link that returns for a minute each time (V02#58, 2026-11-26) gets a pulse every few minutes.
- **The 10 min run only while the chip reports** (last report at most 5 s old), and that pulse comes only in a pass with a report. Otherwise a standstill of our own sending would count (added when it was built).
- **The gaps count from the pulse before,** also if that one was late or had the other trigger: never two pulses within 10 min.
- **State: 36 bytes,** not 16 as planned; it does not matter.

**2. No program, or only the boot loader.** The pulse starts what is there. In the boot loader by mistake: the program comes back, which is the purpose. Program missing or half: it stays silent, nothing gets worse, nothing is written.
Our words cannot become commands there: each needs a code with its complement (AN3155), and we only send `00` to `0f`, `60` and `a0`; the original does the same today.
The first installation changes only the ESP32. An update is safe if the pulse takes both locks of no. 23 and gives up if it does not get them; the update can be repeated at any time, because it selects the boot loader itself.
**New for the update page [W, ST's forum; the chip type is unknown]:** many STM32 notice an empty flash only at power-on and then stay in the boot loader until the next power cut, also after a good second upload and also after a reset. After an update that was cut off the page should therefore add: "If the boiler chip still does not answer, unplug the thermostat for 10 seconds."

**3. Effect on the boiler.** While the STM32 is in reset nobody drives the line, so it is not at the idle level; by the published circuit of a similar adapter it is then like an open on/off contact, which asks for nothing. The idle level, as after the start of the chip, is the same as a closed contact. A boiler may take that as a request for heat after 5 s at the earliest [W P01, P02, 3.5].
The pulse needs 0.1 s, the start about 1 s, the next word at most 2.1 s: **about 3 s in all** [sum; not measured].
Without need: "chip silent" never in a healthy unit, since 90 s stand against about 1 s. "Boiler not heard" only while the boiler is off or unplugged: 24 a day, without a boiler that could hear it.

**4. What is shown**

| Where | Chip silent | Boiler not heard |
|---|---|---|
| Page System, card OpenTherm, row "Link" | "No connection" as before | the same |
| The same card, row "Co-processor", only while it is silent or after a restart | "It does not answer. Restarted 3 times, last 5 min ago." From the third restart on also: "Unplug the thermostat for 10 seconds." When it answers again: "Restarted 3 times, last 5 min ago." | only the sentence about restarts |
| `/system-status`, `/system-data` | `chipSilent` (`true`), `chipRestarts` since our start, `chipRestartedAgo` in seconds, `null` without one | `chipSilent` `false`, the other two the same |
| Screen | "OT conn loss", as the original | the same |
| MQTT, Home Assistant | nothing new; the fields for the connection unchanged, because automations use them | the same |
| Log | one line per pulse with reason and number; one at the end of the loss with length and number | the same |

"5 min ago" and not the time of day, because the unit may have no clock.

**How:** exactly the calls at the end of an update (05e, 6: start mode low, 50 ms, reset 100 ms, 500 ms, UART set up again). They are recorded from the original and tested, and the new UART also ends a fault on our side (K62: a restart of the ESP32 alone helped).

**Options.** (a) F13 as it was. (b) Only "chip silent", with frame 5. (c) Both triggers. (d) No pulse, only the message.
**Decision: (c),** each with its own switch. **"Chip silent" is on since 1.1.1,** also without the bench tests B21 and B22: the second chip can stop answering until its power is cut, and then it has nothing to lose. The same calls end every update of that chip. "Boiler not heard" stays off: it would also restart a healthy chip whenever the boiler is off.
**Against it.** The pulse for a silent chip has not run on a real thermostat yet. If it did not help, nothing would be lost: the line would be as silent as before. Nobody has shown that a reset helps a chip that still reports time-outs; in one report restarting only the boiler was enough (V02#53).

## 61. WiFi page on the screen: cause and "updated"
**(a) The cause**
**Oversight:** yes, fairly sure. The set-up page takes the same two entries and names the cause of a failure ("Incorrect password", "Network not found") [E]. The screen takes them with a small keyboard and hidden letters, restarts, and then says "connecting..." without end.
The original has the cause at hand and writes it only to the console, "Disconnected (reason %d)" [C]. No purpose of the silence can be named. 3.0.1.alpha has no such text either, so the vendor has not changed it.

| Condition | Line |
|---|---|
| connected, no network stored, set-up network open, or cause not certain | none: the page is as in the original |
| the last two attempts both ended with reason 201 | `Network not found: Home` |
| the last two attempts both ended with reason 15 or 204 | `Check the password: Home` |

- **Certain** means: Espressif names 15 and 204 for a wrong password, and 201 when the scan does not find the network [W, ESP-IDF 5.5, Wi-Fi guide]. 202 also comes from a router that locks the unit out, 210 and 211 from another kind of encryption, 205 from anything: no line.
- **"Check the password", not "Incorrect password":** bad reception can end with 15 or 204 too. The advice is right in both cases, the claim would not be. Two attempts in a row, so that a single disturbance shows nothing.
- **With the name of the stored network,** because the field below shows the first network found, not the stored one. The cause comes first, so that a long name is cut at its end and not the cause.
- **Place:** in the free band between title and list (y 98 to 136), one line, the panel's width, centred, normal text colour, outside of the flex layout: nothing else moves by a pixel. It goes as soon as there is an address.
- The menu tile ("disconnected") and the bar ("WiFi: connecting...") stay. With no. 50 the bar is true.

**Left out of the proposal:** "for 12 min" (the user cannot do anything with it), "Connected to Home" (the tile and the bar show it), "but not saved" (see b).

**(b) "WiFi settings updated."**
**Oversight:** yes. The original stores first, writes the result only to the console, and shows the message and restarts in every case [C 0x42015554, 0x42033fe4].
**Decision.** Store, then look at the result. Good: message and restart as in the original. Not good: no message over the whole screen, no restart, but `Not saved, please try again` in the line of (a), until the next OK or until the page is left. Name and password stay in the fields.

**Options for (a).** 1. As the original. 2. The line above. 3. The whole proposal, with a line also when all is well: the page would then differ from the original every day.
**Decision: 2,** with one switch for (a) and one for (b).
**Against it.** One can call (a) a missing function and not a fault; the vendor never promised it for the screen. What decides is that the same firmware does it for the same entry elsewhere, and that this page is the only way out without a computer.
**Tests:** each reason once, twice, and mixed; address in between; reason after a good connection; name of 32 characters, also with letters of two bytes; list open; storing fails, then works; page left and opened again; picture of the page without the line equal to the original.

## 62. WiFi page on the screen: OK before a network was found (B170)
**Oversight:** yes.
- The set-up page takes the same two entries and refuses an empty name twice: the field is `required`, and the server answers "missing ssid" [C 0x42034fb4]. The screen stores the empty name without a check [E; C 0x42015554].
- The message says "updated" when the network was deleted.
- **On purpose?** Hardly. Deleting has its own button with its own name ("WiFi reset"), a button on the web page with a question first, and a console command. OK deletes only until the first names are found, normally a few seconds, so nobody can rely on it.

**What it costs:** the router is restarting, somebody opens the page, sees `Network not found: Home` (no. 61) and taps OK. The unit forgets a network that would have been back in two minutes, and opens a set-up network without a password. Heating goes on, but web page, MQTT and pushed room values are gone until somebody enters everything again.

**Options.** (a) As the original. (b) Change nothing and close the page. (c) Change nothing, stay on the page and say why. (d) No reaction at all.
**Decision: (c).** The field for the name is empty: nothing is stored, no message over the whole screen, no restart. In the line of no. 61 stands **`No network chosen, nothing changed`** until a name is in the field, the next OK, or the page is left; then the line of no. 61 comes back. Password and keyboard stay as they are.
- **Not (b):** a page that closes looks like success, and a typed password would seem lost while the search may end a second later.
- **"Nothing changed"** is what the user wants to know at that moment; "choose a network" would be impossible while none is in the list.

**Side effects.** B151: the attempts go on, as nothing restarts. B149: the set-up network stays open with its visitors when no network is stored; the original restarts it for nothing. B111: not touched, that is the password of the web page. B140: a chosen name that the last search did not find is still a chosen name and is stored.
**Against it.** Whoever has used OK on the empty page as a quick way to forget the network has to go to "WiFi reset" now.
**Tests:** OK before, during and after a search without a result, with and without a stored network, with a typed password; names arrive afterwards and OK stores the first; "WiFi reset" still deletes; switch off: the empty name is stored, as in the original.

## 63. WiFi page on the screen: OK without a password (B171)
**Facts.**
- The original's set-up page does **not** refuse it: the field for the password is not `required`, and the server checks only the name [C 0x42034fb4]. But there the unit tries at once and says "Incorrect password"; the screen stores without a try and replaces what was stored.
- The set-up page gets the kind of encryption with each network (`auth`) and never uses it [C 0x42035258, page of 3.0.0]. The screen shows no lock either.
- The first network found is chosen by itself, so one tap on OK is enough. With `Check the password: Home` (no. 61) that is often Home itself: its stored password is then replaced by none.

**Oversight:** yes, fairly sure. A network with a common password (WEP, WPA, WPA2, WPA3) can never be joined without one, so no purpose can be named for storing it. Against it stands that the set-up page lets it through as well.
**Reasons to let it through** were looked for:

| Case | Rule |
|---|---|
| open network, also "enhanced open" (OWE) | needs no password: stored as now |
| company network (user name and password) | cannot be joined from this page anyway: as the original |
| hidden network | not in the list |
| mark missing, or the chosen name is not in the last search | not certain: as the original |
| several routers with one name, one of them open | counts as open |

**Options.** (a) As the original. (b) Nothing is stored, the page stays, one line. (c) For the stored network an empty field means "keep the password".
**Decision: (b)**, like no. 62: no message over the whole screen, no restart; line **`Password missing, nothing changed`** until a letter is typed, another network is chosen, the next OK, or the page is left. Without a name no. 62 comes first. (c) would do nothing but a restart and is one more rule.
**Too short a password** (1 to 7 letters): as the original. Its set-up page has only an upper limit (63), WPA3 and WEP allow shorter ones, and whoever types something wants to change something. After the restart no. 61 may give the hint.
**The set-up page** stays as it is: it tries and tells the result, and since no. 49 it keeps only what works.
**Needed:** one mark for each network in the list, "needs a password", from the search.
**Side effects.** None on B111, B149 and B151; B140 stays: the chosen name does not change.
**Against it.** If a router reports a wrong encryption, its open network cannot be entered on the screen with an empty field any more; no such case is known, and the set-up page (after "WiFi reset") still takes it.
**Tests:** each kind of encryption with an empty password; open network; two routers with one name, open and closed; name no longer in the last search; password of 1, 7 and 8 letters; switch off: stored, as in the original.

## 64. Weather services: HTTP or HTTPS
**Facts.**
- The four versions looked at (2.2.0, 2.3.0.beta, 3.0.0, 3.0.1.alpha) ask by `http://`. The same firmware uses `https://` and `wss://` for the vendor's own account, update and broker [C, texts in the images].
- Both services still answer by HTTP and do not send the caller on to HTTPS (tried without a key on 2026-12-30: 401).
- With TLS 1.2 and an ordinary client the certificates of OpenWeatherMap are one message of 6,690 bytes. The original's TLS takes 6,144 at most, so HTTPS to this service would fail every time. WeatherAPI: 5,477 bytes, just fits, and its certificate is renewed every three months (all measured on 2026-12-30 from a PC, not with our firmware).
- The expiry of a certificate is not checked in our build (`MBEDTLS_HAVE_TIME_DATE` off, the default), so neither the clock nor an expired certificate is the problem. A new root certificate that our list does not know is.

**Oversight:** no. The vendor knows TLS and uses it where a login is at stake. Both services allow HTTP, and there is a purpose: no second TLS connection beside MQTT every 10 minutes.
**What is at stake.** Whoever sits between the house and the service can read the position and a key that costs nothing and can be replaced, and could send a wrong temperature. A wrong one from -50 to 85 °C changes the flow temperature within the user's limits; the room band still switches heating off when the room is warm.
**If HTTPS fails and HTTP would have worked:** after 15 min the value is too old. The curve goes on with the last value for 4 h and then with 0 °C, Hybrid for 4 h and then without an outside value (spec 01, 8.4). Heating goes on, but worse, for as long as nobody updates the firmware.

| Option | For | Against |
|---|---|---|
| **(a) as the original** | works today with both, no memory, no new way to fail | position and key are readable |
| (b) HTTPS, after a failure HTTP | nobody who only listens can read them, as long as HTTPS works | whoever can block HTTPS gets the HTTP request; with the original's buffer OpenWeatherMap would use HTTP every time; both ways have to be tested |
| (c) HTTPS only | nothing readable | needs a larger receive buffer (more than 6,690 bytes, in PSRAM) and the memory for a handshake every 10 min; a new root certificate ends the outside value |

**Decision: (a).**
**With it:** `http://` and the host stand in one place each, so that a change is one line if a service ends HTTP; then (c) with a receive buffer of 16,384 bytes. Key and position do not appear in the log. The documentation says that this request is not encrypted and what helps: a position rounded to two decimals (about 1 km) should be enough for the weather [?], or source 2 with values from Home Assistant.
**Against it.** A key and the position of a home in clear text are not what one expects of new firmware in 2026, and a reviewer will say so. If the measured handshake shows that there is memory to spare, (c) could become a switch, off by default.
**Tests:** both requests exactly as the original's; 401, no answer, a redirect and an answer without numbers count as a failure and are repeated after 6 or 60 s; the log holds neither key nor position.

## 65. Outside source 3, the vendor's own weather service
Decided on 2026-12-30; the boiler's value (point 2) was added the same day. Until then 3 became 6 (Auto) at every start and on every way in.

**Facts.**
- The original's page offers 3 as "DIYLESS cloud weather" [page of 3.0.0]. It is the only weather service without a key, so units with a stored 3 have to be expected.
- Our firmware does not ask the vendor's servers (0008). This one gets the position and the device ID by plain HTTP (spec 05b, 8).
- "3 becomes 6" had two faults. With the heating curve and a boiler without an outside sensor, 6 means "off until a value comes" (no. 1): no heating after moving in. And the 3 was gone when somebody went back to the original (F11, B).

**Decision.**
1. 3 stays stored, on every way in: start, restore, `/save-config`, MQTT `config`, console. Nothing converts it, and the vendor's server is never asked.
2. While 3 is stored, the outside temperature is the boiler's value if it is valid by the same rule as for source 6: message 27 in use, inside the limits, and 0.0 only from a boiler that has sent another value before (spec 01, 8.4). Otherwise it is unknown, and reported as unknown, never as 0.
3. **Heating curve without a value:** the bridge of no. 2. A value that was there stays in use for 4 h, then 0 °C. With none since the start: 0 °C at once, without the waiting time of other sources, until the first valid value comes. A valid value ends all this at once.
4. "Heating as at 0 °C" is told on Home and in Home Assistant only while the heating curve is chosen **and** `curveOutsideState` is `assumed`. That field does not depend on the algorithm, and for the others the sentence would be wrong.
5. The page does not offer 3. While it is stored, the page must not show another source in its place.

| Moving in with 3 | Boiler without an outside value | Boiler with one |
|---|---|---|
| Heating curve | as at 0 °C: with the standard curve 54 °C, held back by the room band | works with it, as with source 6 |
| Hybrid | works from the room alone at once (`fb-pi`, spec 04), without the heating limit; its page says so already | works with it; when it is lost, for 4 h with the last one (spec 04) |
| PID, constant temperature | no difference, they do not use the value | no difference |

**No jumping:** a missing answer of the boiler changes nothing, because the last value stays in use for 4 h.
**Sources 1 and 6** differ in one point: without a value since the start the curve is off (no. 1).
**Compared with the original while its service does not answer,** boiler without a value: the same for the curve. After a start it takes 0.0 at once and asks for 54 °C [E `01-scenarios.json`, "curve after a restart, outside source 3, no value yet"]. If the service fails later, it keeps the last value for ever.
**Compared with the original while its service works,** boiler without a value: the standard curve gives 66 °C at -10 °C outside and 42 °C at 10 °C. Ours stays at 54 °C until another source is chosen: in frost the house can stay too cold, in mild weather the water is hotter than needed. That is why point 4 matters.
**Back to the original:** it finds its 3 unchanged and asks the vendor's server again.
**Values above 6** are not touched by this: the default counts, the entry stays (no. 59). In the original the curve stays off with them.
**Against it.** The value of a boiler's sensor that the user may have avoided on purpose, for example one in the sun, is used without a question; "3 becomes 6" did the same.
**Tests:** 3 through each way in, saved and read again, still 3; curve without a value: `assumed` and 54 °C in the first pass that heats, `outsideTemp` unknown; first valid message 27: `live` at once; one missing answer: `last` with the same flow; missing for 4 h: `assumed`; 0.0 from a boiler that never sent anything else, and -40 or 50: no value; source 6 in all these cases as before; Hybrid without a value: `fb-pi`; no request to the vendor's server; the original started afterwards on the same storage reads 3.

## 66. The schedule at a start without a remembered point (F11, B30)
**Facts.** Since B30 a point that was missed while the power was off is made up for at the start, if it is not the remembered one (03b, 8.1). "Nothing remembered" counted as "missed". So at the very first start of ours the point in force replaced a setpoint that somebody had set by hand since then, and wrote it into the original's `roomSp`. The original keeps the setpoint in use at every restart (3b-1) [E].

**Options.** (a) As it was. (b) Nothing remembered: remember the point in force, do not apply it. (c) As (b), but only when moving in is certain, and (a) otherwise.
**Decision: (b), for the start only.** We cannot know then whether a point was missed, so ours does what the original does. From the next point on, B30 works as intended.

| Case | Result |
|---|---|
| A point passes during the installation | missed until the next one, as in the original; somebody is there and sees the setpoint |
| Second storage erased once | the same as moving in, once |
| Second storage closed for good | at every restart as the original: a point missed during a power cut stays missed, a setpoint set by hand stays. With (a) the setpoint set by hand would be lost at every restart. The page says anyway that our extras cannot be saved |
| Coming back to ours after the original has run | the old `pointAt` says nothing any more. At the start for which F11, B.2.4 already knows this, `pointAt`, `pointValue` and `holdLeft` are erased **before** schedule and hold are read. If the return is not noticed: the point in force is applied once, as in (a) |
| A hold of the original runs over the change | its setpoint for the end stays as stored. If a point came after the start of the hold, 03b, 4.5 takes that one at the end, as in the original |
| Schedule off, switched on later | unchanged: switching on always applies the point in force |
| New schedule text, or another time zone, with nothing remembered | unchanged: applied, because the user has just changed something |
| No clock yet | waits for it, then the same |

(c) would need a second mark for the closed storage, for a case in which (a) is not better.
**Against it.** Whoever moves in just after a missed point, for example in the morning, keeps the night setpoint until the next point, although ours could know better. And two reasons for the same check, start and new text, now act differently when nothing is remembered.
**Tests:** the original's storage with schedule on, setpoint set by hand after the last point: kept, `roomSp` not written, next point applied; then a power cut over a point: made up for. The same with a hold that started before and after the last point. `pointAt` of weeks ago with the mark for coming back, and without it. Second storage closed: two restarts, setpoint kept both times. First text ever entered with the schedule on: applied. The existing test "if the last point cannot be stored, the one in force is applied once more after a restart" turns round.

## 67. Receive buffer for TLS
**Facts.**
- TLS may send up to 16,384 bytes in one piece. The original's buffer holds 6,144; a longer piece is refused and the connection ends [C 0x420c65a0, 0x420c52fc]. The same build puts MQTT messages of up to 16,384 bytes together (03d, 4.1) [C 0x4201a13c].
- Our client with the original's option, in the emulator against Mosquitto 2.0.22: a command of 7 KB that the broker keeps comes at every login and ends it: 3 logins in 35 s and no state sent. The same command sent once is lost, and the connection is back after 13 s. A certificate chain of 6.9 KB never connects. Without TLS all of it works. Not tried with the original itself.
- With 16,384: commands of 7 and 16 KB are taken, the kept one does no harm, the chain connects.
- Cost: about 10 KB of PSRAM while MQTT over TLS is connected, of 5.9 MB free; ours has no other TLS connection. Internal memory is the same, because the buffer lies in PSRAM with either size (above 4,096 bytes).

**Oversight:** yes, in what follows from it. The small value was chosen on purpose, but it contradicts the 16,384 bytes of the message assembly, and it saves nothing where memory is short. The small buffer for **sending** (2,048) does save internal memory and stays: longer messages are sent in several pieces.

**Options.** (a) 6,144, as the original. (b) 16,384. (c) 8,192: moves the limit, does not remove it. (d) 6,144, and after several breaks connect without subscribing to commands: new states, no commands, long chains still fail. (e) 6,144 and a line on the page: the user has to find the message at the broker. (f) Ask the broker for smaller pieces: it may ignore that, and a long chain still does not fit.
**Decision: (b).** Safety is the same for all. (b) does what the message assembly was made for, needs no explanation and no code.
**No switch in `Deviations`** (0005): an option of the build cannot have one. It stands in `firmware/options_report.py` as a wanted difference with this number, like the 8 event blocks of NimBLE, and in the PSRAM row of `docs/resource-budget.md` as the second exception.
**No. 64 stays.** The weather services go on by HTTP; the size of the buffer was only one of the reasons.
**Against it.** One more difference from a list that is otherwise the original's, for a case that needs TLS and a long message or chain. The emulator does the encryption in software, the chip in hardware. By ESP-IDF's source pieces above 2,000 bytes already take the same way through the hardware as pieces of 16 KB [C], but nobody has seen it run.
**Tests:** with TLS a kept command of 7 KB, one of 16 KB, one above 16,384 (dropped, connection stays), a chain above 6,144 bytes. On the chip in B37 of `docs/bench-tests.md`: the kept command of 7 KB, and the free internal memory while connected.

## 68. Crash after crash, and no other version to go to
Confirmed on 2026-12-30 in this small form; the proposal had two more steps ("Later" below). The second step (without the network) was added the same day, because there is a case for it.

**What the original does.**
- It restarts at once after every crash, without a counter, a pause or an end. The reason of the restart is used in one place only, for the integral of the PID: it starts anew after a panic, but is kept after a wanted restart and after a hang that the task watchdog ends [C 0x42022321]. The same in 3.0.1.alpha (B177). The return to the version before exists only in the first 60 s after an update [C].
- This happens: settings that cannot be opened restart it every 30 s for good (B144) [E for the standstill, C for the restart]; a user reports 0.65 crashes an hour with 3.0.0, near restarts of Bluetooth (K44) [W].
- At the boiler: the STM32 keeps running and is told nothing. The first word goes out when the link starts, the first ID 0 as the tenth word, about 5 s later, with heating requested only if a control pass already knew the room temperature (02, 4.12) [E]. So crashes minutes apart hardly disturb the heating. Crashes in the first seconds mean no heating, and what the boiler makes of the line then is not known (S6).

**Oversight:** yes. Nobody wants a thermostat that restarts for ever, and the vendor has a protection against it for the minute after an update.

**Decision.** `EarlyCrashes` counts as now: crash or watchdog within 10 min of the start, in a row. A start that hangs until the watchdog ends it, as in B144, counts too. At the fifth `VersionGuard` decides first, as now. If it stays with this version, the start is **reduced**: Bluetooth, MQTT and weather are left out. Everything else runs: heating, all wired sensors, schedule and hold, screen, Wi-Fi, page, update, console.

| This start comes after | It is |
|---|---|
| power cut, brown-out, wanted restart (page, screen, update, console), return to another version | full; everything is forgotten |
| the first to fourth early crash | full |
| the fifth, and no other version | reduced |
| an early crash in a reduced start | **second step: reduced and without the network too** (Wi-Fi, page), at once and without a pause; the minutes already waited count on |
| a later crash in a reduced start, any crash in the second step | the same step again; the minutes already waited count on. There is no third step |
| our own restart at the end of the wait: after 1 h the first time, then after 6 h | full, as a try |
| an early crash in a try | reduced, 6 h, straight in the step that worked before the try. `VersionGuard` is not asked again |
| 10 min without a crash in a full start | everything is forgotten: a crash after that is a new first one, not the sixth |

**Why like this**
- **These three parts:** they take data from outside, and the only report of crashes with numbers names Bluetooth (K44). Screen and page stay, so the owner sees what is wrong and can install another version without USB.
- **The second step:** Wi-Fi and Bluetooth share one radio. If the radio is the cause, the first step changes nothing: the start of the network crashes or hangs again, the watchdog ends it after 30 s, and nobody reads the room sensor, so the room stays cold (read in the code, never seen on a unit). Without the network the room is heated by the built-in sensor and the screen works. It is the same switch and the same code with one part more left out.
- **Order in both reduced steps:** the STM32 is released and the link started before the network, so that the boiler has its words even if the network's start hangs. The normal start keeps the original's order.
- **The minutes count on across a crash**: if every crash began the wait anew, a unit that crashes once an hour for another reason would never get Bluetooth, MQTT and weather back. They stand in the same `RTC_NOINIT` record, written once a minute.
- **Burner protection (F05) is off in a reduced start,** whatever its setting says and from the first control pass on: it runs in every start, so if it were what crashes, nothing else would take it out. In doubt it steps aside; the burner then starts as often as without it, for as long as the reduced start lasts.
- **It ends by itself:** a bad night costs Home Assistant at most 6 h more. If the fault stays, there is one crash every 6 h, which the heating does not notice. The try is a restart and not a late start of the missing parts, so that everything always starts in its one tested order.
- **Room value:** if the chosen sensor is Bluetooth or MQTT/REST, it counts as failed from the first second, and the **built-in sensor stands in as in F01, whatever `sensorFallback` says**. The setting answers what happens when the chosen sensor fails; here we have switched it off ourselves. The heating stays limited by a measured room temperature and by S2, which the fixed temperature of `heatOnSensorFail` would not give. Values sent by HTTP take over after 5 min, as in F01. If the built-in sensor fails too, the configured fail-safe applies (S1). External and built-in sensor: nothing changes.
- **Outside value from MQTT/REST or a weather service (sources 2, 4, 5):** the curve takes 0 °C from the first pass, without the waiting time of 960 or 900 s for a first value, because none can come in this start (as no. 65 for source 3 and no. 71 without a key). With the wait, a part that crashes every 9 min would mean no heating at all: 0 of 54 min, against 52 in a full start [measured in the review of the core part]; the original takes 0 °C at once. A value that comes by HTTP takes over at once. The room band switches off as always. Otherwise the rules of 01, 8.4.
- **Cause in a part that keeps running** (heating, screen, page): it restarts again and again as the original does, not less often and not more often. Other settings than the user's could overheat or freeze the house, and a pause before the start would only make the line silent (S6).
- **No flash is written for it.** Condition: nothing is written at each start except ESP-IDF's crash report, as in the original. The record is in `RTC_NOINIT` memory, as now, with a new layout number: count, whether this start is reduced or a try, and whether a try has failed already. It is lost in a power cut, and that is wanted.

**What the owner sees**
- `/system-status`: `reducedStart` (`true`) and `reducedMin` (whole minutes left), only in a reduced start, so that all other answers stay as they are.
- Page, warning on Home, System and Room sensor (there the user asks why the sensor is silent): "The thermostat has crashed several times. Bluetooth, MQTT and weather are off for up to 42 min; then it tries again." With a sensor that was left out also: "The built-in sensor measures the room."; the notice of F01 is not shown then.
- Screen, status line: `Reduced after crashes`, just before "Built-in sensor in use"; in the second step one sentence that says that Wi-Fi is off because of crashes (wording by the text guide). Home Assistant shows the thermostat as offline.
- Log: count and reason at every such start.

No setting, no menu. One switch, `reduced_start`, on; off = as before.

**Options.** (a) As it is. (b) The same without an end by itself: nobody may look for weeks. (c) The rule above. (d) The rule with more steps. (e) After the fifth crash only the heating, for an hour: it takes screen and page from the owner although Bluetooth is the likeliest cause. (f) A pause before each restart: no heating meanwhile.
**Decision: (c).**
**Limit that remains:** a crash in the control, the screen or the storage. These run in every step, so the thermostat then restarts again and again, as the original does.
**Later, not now (d):** a further early crash leaves out the screen too. Reason: ways that nobody ever walks hide faults, and each step doubles the states to be tested.
**Against it.** It is a new way through the start, which nobody will see for years and which therefore is never tried by use. A faulty screen or page still means endless restarts. Whoever has switched F01 off because the built-in sensor hangs in a cold corridor gets a room that is too warm for up to 6 h at a time, up to CH max. Each crash writes a crash report, as in the original: one every 10 s is about 8,600 a day. Calculated with an assumed 100,000 erasures (the flash chip's type is not known, so no data sheet was looked up), its area is worn out after about 12 days without a pause. The area is separate, 64 KB for nothing but this report: wear there cannot touch the settings, the program or the start information.
**Not decided here:** how the reason of a crash is kept readable.
**Condition for going in:** built after F08, one switch, reviewed by somebody else, and these tests passed.
- *Second step, on the device program:* a network start that never returns (the room is heated; written down: time until the first word to the boiler and until heating); a network start that crashes; a radio that is in order again (everything back after the next full try); a failed try goes straight back to the step that worked. Each also with the built-in sensor failed: then the user's setting for a sensor failure counts. The case also runs in the cold night of the simulated house.
- *Unit:* every row of the table; a crash every 50 min in a reduced start: the full try comes after 1 h in total; the memory with random content; five wanted restarts or five power cuts in a row are no crashes; a crash an hour after the return to the full start counts as the first.
- *Emulator, a crash on purpose in each part.* Bluetooth, MQTT, weather: the reduced start holds, heating is requested, the try comes after the (shortened) wait.
- *Heating, screen, page:* not worse than the original's endless restart. Measured: time until the next word to the boiler, and restarts an hour, both with the switch on and off. For the heating, with a crash 30 s after each start, the same is counted in the original and in ours over at least ten starts: seconds with "heating on" sent, seconds of silence, the first word after the start.
- *Five crashes while an update is on trial:* the way back to the old version comes first, never a reduced start; the count begins anew after it.
- *Bluetooth as the source with F01 off:* heating by the built-in sensor as soon as it has a value. Built-in sensor broken as well: fail-safe.
- *Curve with the sources 2, 4 and 5:* heating in the first pass of a reduced start that knows the room, with 0 °C outside; a crash every 9 min heats about as long as in full starts; a value by HTTP: used at once.
- *Full start:* the same calls in the same order as before. Update from the page in a reduced start.

## 69. What counts as a schedule point, and which ones the screen lists
**Facts** [E, 3.0.0]. Run with the schedule service, Monday 07:00 and 08:00:

| Stored | Acts |
|---|---|
| day as a text in quotes; day that is one object | no |
| point as a text in quotes, or as a list; value in quotes; time as a number | no; the real point behind it does |

The same on the original's screen, page Schedule: every entry gets a row, also one that is a number, a list or a text. "25:00" with 18 is `25:00` `18 °C`; without a time the row says `Text`, without a value `null °C` (B178). A quoted day gives no rows. The delete button looks for the time of its row: of several points with one time it removes the first, whichever was tapped, and a row without a time cannot be deleted at all (B180). The original's web page shows and counts them too (03e, 6.3). Such points can come from the page itself: a time that is emptied there is stored as `""`.
Ours used the days and points in quotes, and its new schedule page left out all points that cannot act.

**Quoted days and points:** no choice to make, ours was wrong. A day counts only as a list, an entry only as an object, everywhere: plan, screen, page, editing. A correction without a switch and without a B number.

**Options for the list of the screen.** (a) Only points that act: a list never names a point that does nothing. (b) Every object of the list, as the original's screen, the original's page and ours.
**Decision: (b).** The list shows what is stored and is there to change it; only what is seen can be deleted, and page and screen give the same number of rows. What the thermostat *will do* is a different question: the next point (Home, info page, Home Assistant) is never one that cannot act (B176).

- Time as stored; without one, or if it is no text: `--:--`, as on the info page without a clock. Value as stored; missing or no number: `-- °C`. A quoted "19" shown as 19 °C would look as if it acted.
- By time; those without a usable time last, in the order of the text. Delete removes the entry that was tapped, also one without a time. No switch for this, unless a comparison with the original sees it.
- An entry that is no object has no row, as on our page, and stays in the text. Here ours differs from the original's screen: such a row would be empty, and no page can make one.

**Oversight:** yes for the two texts: `Text` is the text that LVGL gives a new label, `null` a word of the program. One switch for both. Yes for deleting: nobody wants to lose another point than the one tapped.
**Against it.** "25:00" stands in the list like a real point. Only somebody who sent it by HTTP or MQTT has one, and can delete it there.
**Tests:** the table above in core/, as unit tests; rows for each of these entries; delete the first, the middle and the last one with odd ones between them; the number of rows is that of `readWeek()` for the same text.

## 70. Next point on the info page during a hold
**Facts** [E]. The service of the schedule looks for the next point only every 20 s and not at all during a hold or in the mode `cool`. Until then the info page says `Undefined` (05d, 14). The original's web page shows the hold instead of the next point, and in `cool` nothing [C, `app.js`].

**Oversight:** yes. "Undefined" is the inner state of the service. The point is known and will act: it counts from its time on, also under a hold (no. 55).

**Options.** (a) As the original. (b) The next point whenever the schedule is on. (c) As (b), but not in `cool`.
**Decision: (c).** Page and screen take it from one function, `RoomSchedule::next_point()`, so they cannot differ.

| Case | `Setpoint:` |
|---|---|
| hold; first 20 s after a start or after a point | next point, with the value within the room limits, as it will be applied |
| mode `cool`: no point acts there | `Undefined`, as the original |
| no clock yet | `Undefined`, as the original |
| no usable point | `Not Set`, as the original, but at once |

**Against it.** During a hold the line names a point whose value the room only gets when the hold ends. The hold itself stands on the heating page.
**Tests:** each row of the table; a point that is above the room limits; a hold that ends before and after the point.

## 71. Weather service without a key or a position
**Facts.**
- The original looks at neither (B181; the same in 3.0.1.alpha) [C 0x42038154, 0x420384f0 and the two functions that build the address].
- **Position 0/0,** the default of both settings, with a valid key: a good answer for a place in the Atlantic at the equator, roughly 25 to 30 °C all year [?]. At 27 °C the standard curve asks for 22 °C water, which is no heating. In Hybrid the heating limit (`heatLimitD` 3) keeps the heating off as soon as the outside mean is above setpoint minus 3 K. Page and Home Assistant show a healthy source.
- **No key:** the service refuses (401), and the original asks again every 6 s, for as long as the source is chosen. The curve uses 0.0, so it heats.

**Oversight:** yes, both. The page asks for key and position in the same place; nobody chooses the service to hear about the Atlantic.
**Options.** (a) As the original. (b) No request without key or position; the source counts as one that has not answered yet. (c) As (b), but the curve does not wait for a first value that cannot come. (d) Only the 0/0.
**Decision: (c).** 0/0 is a cold house in winter without a word. Without a key nothing is lost but useless requests.

- *No position* = both numbers are exactly 0. One 0 alone is a real place (Greenwich, the equator) and is asked for.
- **No waiting:** the curve takes 0 °C at once, as with source 3 (no. 65, point 3), not after 15 min. That is what the original does without a key, and a restart does not cost 15 min of heating. Entering the missing part starts the requests at once; until the first answer the 0 °C stay.
- A value from before, for example when the key is deleted, stays in use for 4 h, as in no. 2.
- Key wrong or refused: nothing new, as a service that does not answer (no. 2).
- **A new key is tried at once.** The original does so for a new source or position, but uses a new key only at the next regular request, up to 60 s after a failure, up to 10 min after a good answer [C 0x42038154]. No purpose can be seen in the difference, and whoever corrects a key wants to know whether it works. It costs one request per change. The same switch.
- What the owner sees: "No data" beside the source, the fields directly below it, and with the curve the sentence that it heats as at 0 °C. One log line when the state begins, naming what is missing, without the key or the position itself. No new text on the page.

**One switch and one bug number** for both: it is one missing check before one request.
**Against it.** Whoever moves in with 0/0 gets warmer water than before, and in real frost too little for the house, because 0 °C is assumed; until now it was almost none. Nobody can ask for exactly 0/0, which is open sea.
**Tests:** both services: 0/0, one coordinate 0, no key; no request goes out; curve `assumed` in the first pass, Hybrid `fb-pi`; key or position entered later: request at once, `live` with the answer; key deleted: `last` for 4 h; switch off: the original's requests.

## 72. Messages that the broker has kept ("retained")
**Facts.**
- A broker keeps the last message of a topic if its sender asked for that, without a time limit, and gives it to everybody who subscribes. Only then does it carry the mark "retained"; the same message sent while we are connected comes without it [W, MQTT 3.1.1, 3.3.1.3]. So the mark means exactly: old, age unknown.
- The original never looks at the mark [C 0x4201a13c]. Every login, also after a short loss of Wi-Fi, carries a kept message out again, also after months.
- Nothing of the vendor asks a sender to keep messages: its discovery messages do not set `retain`, and Home Assistant's default for the climate entity and for the action `mqtt.publish` is off [looked up in the source of 2026.12.4]. So only an own automation or a test by hand leaves one. No user report is known.
- The vendor's own integral comes back the same way, but on purpose, with its time and a limit of 12 h.

### Commands and settings (B183)
| | House heated that nobody wants heated | Cold house |
|---|---|---|
| as the original | kept target 25: after every login, until the next schedule point or somebody's hand; without a schedule for good | kept `mode` `off`, or a low `chmax`: after every login, for good; only frost protection is left |
| ignored | "target 16" sent with "retain" while we were offline is lost: until the next command or point | "target 21" the same |

What is lost by ignoring is what every command without "retain" loses today, so also every one from Home Assistant's own card, and the state message shows the true value. What the original does overrides the dial, the page, the schedule and a running boost, at moments nobody can foresee.
**The use of keeping a target** "so that the thermostat finds it after a restart" is none here: the thermostat stores its settings itself.

**Oversight:** yes. **Options.** (a) As the original. (b) Ignore. (c) Take them only at the first login after a start: an old `off` then comes back with every power cut. (d) Remember per topic what was done and take only something new: one more value to store per topic, and a kept message that was overtaken by one without "retain" still acts once.
**Decision: (b),** for every command topic except the two temperatures and `iterm`: `mode`, both targets, hot water, `chmax`, `max_modulation`, `tempSource`, `schedule`, `config`, the display buttons; preset, boost and `hold` as before (F09). One log line with the name of the command and that the broker had kept it, never with its content. Sent while we are connected, a message with "retain" acts as always.

### Measured values: `temperature`, `outside_temperature` (B184)
Keeping measured values is normal practice, and right after a start the kept one is the best there is. But its age is unknown, and B47 makes it count for 16 min instead of 2. With a dead room sensor and a login every quarter of an hour the heating would follow one old number for ever (S1).

| Kept room value | Sensor dead, old value low: heats too much | Healthy sender, every 15 min, after a start |
|---|---|---|
| as now: at every login, 16 min | 16 min per login, without end if the Wi-Fi is bad | works at once |
| at every login, 2 min | 2 min per login | failure and an alarm after 2 min, until the next value |
| never | never | no heating for up to 15 min |
| **only while there is no value since the start, 16 min** | 16 min per start, then the sensor has failed | works at once |

**Oversight:** yes. The original lets a room value die after 2 min, so an old one is not meant to count; the mark that says "old" is overlooked.
**Decision: the last row, for both temperatures.** As soon as any value has come since the start, by MQTT or HTTP, a kept one is ignored, also when the last one has expired. The limits stay those of 01, 8.4. The first live value after a kept one is taken without the jump filter (B62); otherwise an old 5 °C would make it drop the true 21 °C and live on.
**Outside:** the same rule. A kept value that nobody follows up is used for 16 min, then 4 h as the last one, then 0 °C (no. 2); in the original for ever, and anew at every login.
**Why not two different limits:** 16 min on an old number is what we accept already when a sensor dies (B47).

**Switches:** one each, `kept_commands_ignored` and `kept_values_only_at_start`, both on; off = every message counts, as in the original. No setting on the page.
**Against it.** Whoever sends commands with "retain" on purpose, to reach a thermostat that is offline, loses them, and only the log says so; the MQTT documentation has to say it in one sentence. A sender of outside values that only sends on a change: after a loss of Wi-Fi of more than 4 h the curve works with 0 °C until its next message, although the broker had a newer value. After a start the heating may follow an old room value for up to 16 min.
A room sensor that sends every 15 min with "retain", one message of which falls into a loss of Wi-Fi: the newer value waits at the broker, but is ignored at the next login, and the sensor counts as failed until its next message, at most 14 min.
Taking a kept value that differs from the last one would help only if the room has changed meanwhile, because an equal one cannot be told from the old message; and with a sender that no longer uses "retain" it would bring back an old number at every login. In the original this sensor fails 2 min after every message anyway (B47). So the rule stays.
**Tests,** with a real broker: every command topic kept, two logins: nothing changes, a boost goes on; the same message sent with "retain" while connected: acts. Room and outside: kept value after a start is used at once and expires after 16 min; second login: ignored, age goes on; expired, then a login: stays failed; kept 5, then live 21: 21 at once; value by HTTP first, then a login: ignored; another source chosen: dropped as before. `iterm` as before. Both switches off: as the original.

## 73. An old open page Schedule undoes other changes
Decided on 2026-12-30.

**Facts** (B188). The page Schedule sends the switch, the time zone and the whole week with every save, also if only one of them was changed [C `schedule.js`; 03e, 6.3]. Points that somebody has set on the screen or by MQTT since the page was loaded are gone then, and a schedule that Home Assistant has switched off is on again. A page that stays open on a phone for days is ordinary. The thermostat accepts each part alone and leaves the others (03a, 4.7).
**Oversight:** yes. The original's other settings pages send only what was changed (03e, 5.3), and a lost week heats by the wrong plan until somebody notices.

**Decision.**
1. **Switch (`skd_en`) and week (`skd`)** are sent only if they were changed on this page. So entries of an untouched week that the page does not show stay as they are, too (no. 69). The switch needs no question: whoever turned it here meant the value they see.
2. **Time zone (`tz_id` with `tz`)** goes along with every save, as in the original. It is set on this page only, and in this way a corrected rule of our table reaches the thermostat (B99).
3. **Week changed here:** "Save schedule" first reads `/schedule-state` and compares the stored week with the one that the page has loaded, both through `readWeek()`, so that another spelling is no change. The same, or already equal to the week on this page: it is sent without a question. Only then, not when the tab comes back: a page on which nothing was changed can do no harm.
4. **Different: a question,** in the dialog of 03e, 5.3:

| Part | Words, result |
|---|---|
| Title | "Which schedule counts?" |
| Text | "The setpoints were changed somewhere else after this page was loaded, for example on the thermostat's screen. Only one of the two weeks can stay." |
| Second button, at the left | "Use the stored one": the week that was just read takes the place of the one on the page. If the switch or the zone was changed here, they are saved; otherwise nothing is sent and no message appears |
| Danger button, at the right | "Save this page's": everything changed here is sent, with the week. No second comparison |
| x, Esc, click beside it | nothing is sent, the page keeps its changes and the save bar |

5. After the saving the page shows what the thermostat has, as before (B128).
6. **Connection lost.** While reading for the comparison: "Save failed — ...", nothing is sent, all changes stay. While the question is open: it stays open, it needs no connection. "Save this page's" then fails with the same message and the changes stay; the next "Save schedule" compares and asks again. "Use the stored one" works without a connection if nothing else was changed, because the week has been read already.

One switch in `fixes.js`; off = the original's request, without the reading before it.
**Against it.** One more request and one more dialog that hardly anybody will see. Between the comparison and the saving a change can still get lost, but only within that second or while the question is open. Two pages open at once with different zones: the last one wins.
**Tests,** in the browser with the simulated thermostat: only the switch, only the zone, only a point changed: neither week nor switch goes along untouched. Schedule switched off elsewhere, a point changed here: it stays off. Week changed at the thermostat meanwhile and only the switch here: no question, the other week stays and is shown. Week changed in both places: the question; each of the three ways out, with and without a changed switch. Both changed in the same way, or only spelled differently: no question. Connection gone before the comparison, and while the question is open, for both buttons; then back and saved. Dialog with the keyboard, at 320 px and in the dark theme, like the others. Switch off: the original's request.

## Which cases were thought through

| Household | Result |
|---|---|
| Sensor battery empty, family away for 2 weeks, frost, option on | water at the temperature the user set, until the sensor is back: no frost inside. Option off: no heating, as today. With F01 on the built-in sensor takes over first |
| Power cut of a minute at night | night setpoint stays; the curve waits for its first outside value, at most 16 min |
| Home Assistant down for an hour | pushed room value: failure after 16 min (2 today), then the built-in sensor if F01 is on. Pushed outside value: no change for 4 h |
| Never reads a manual | pushes every 15 min work as the page says; schedule acts when it is switched on |
| Automations of today | senders with a cycle under 2 min notice nothing. Changed: `SensorError` comes later; after a restart the setpoint may be the slot's |

## Left open
The reset pulse for the STM32 stays out unless the bench test gives a reason.

## 74. A temperature that is not known, on the screen
Decided on 2026-12-30, a consequence of B80 and B03, which make "no value" of values that the original shows as 0.0 or keeps.

**Facts.** The original's text for such a number would be "nan°C"; by reading it never gets there by itself [C], the recorded pictures with it were given the number by hand [E]. Ours can get there.
**Decision.** `--°C`, as the screen writes unknown times (`--:--`) and values (`-- °C`, no. 69). Since 2026-12-31 also before the first answer of the boiler (no. 83); 1.0.0 showed `0.0°C` there, as the original. Switch `unknown_as_dashes` in `corrections.h` of the screen; off = "nan°C".

## 75. The Bluetooth radio no longer answers
From the review of the Bluetooth part on 2026-12-30 (by reading; not seen in a run or on hardware).

**Facts.** NimBLE stays "connecting" until the radio reports the end of an attempt, and refuses every scan and every connection meanwhile. If the report never comes, Bluetooth is dead until the next start; the room value fails, and without F01 nothing is heated.
The original (specs/05b, 7.5) [C, partly E]: its 68 s count only for a read that is under way and hangs; refused connections are not counted, so after an attempt that never ends it is as dead as ours. The missing end of a connection does not hurt it, because it takes Bluetooth down after every good read. Ours keeps it on (B124), so there ours would be worse. A read that hangs: Bluetooth is stopped and started, and if the same read still hangs 68 s later and a fresh packet has come, the unit restarts.

**Decision** (lead, 2026-12-30): reset of the radio, no restart of the unit in the first version.
1. 68 s without the report that is due reset the radio through NimBLE's own function; one rule for connection, end of a connection, scan and search of the user. Nothing is stopped or taken down (B124).
2. If it stays silent, the reset is tried again with growing pauses (doubled each time, at most one hour), without end.
3. Only the radio's silence counts, never a missing value: an empty battery or a thermometer out of reach leads to no reset, however long it lasts.
4. The last room value keeps its real age across a reset, so its limit does not start anew. Nothing is left behind: no memory, no lock, no search that never ends on the page.
5. The log counts the resets and says whether the radio came back.

**Known difference.** If a read still hangs 68 s after its Bluetooth was restarted, the original restarts the unit. Ours does not: page, screen and MQTT say "Sensor error", and somebody has to restart it.
**Why not.** Nobody has seen the case; a restart of the unit needs many conditions, and a new fault there would cost more than it brings. If bench test B48 shows a reset that does not bring the radio back, the restart is built with these limits: after three resets without success, only if the thermometer is the chosen sensor and its value has failed, not in the first hour after a start, not in the first 24 hours while heating goes on without the thermometer, never during an update, a trial or a search.

## 76. A Bluetooth thermometer reports an impossible temperature
**Decision.** A temperature outside -40 to 85 °C is no value, in packets (also BTHome, F12) and in values read over a connection.

| Way | Limit, °C | Why |
|---|---|---|
| Built-in sensor | -40 to 125 | as in the original |
| External sensor | -55 to 125 | as in the original; it can also be the outside sensor. 85.0 has its own rule (B63) |
| Pushed by MQTT or HTTP, room and outside | -40 to 85 | 01, H12 |
| Weather service | -50 to 85 | 05b, section 8 |
| Bluetooth | -40 to 85 | the same thermometer reported through a hub has these limits, and the radio chip in it is made for them [W, a distributor's list] |

1. **All limits stand in one place** (`sensor_rules.h`). -40 and 85 °C themselves are good. They catch the ends of the usual chips. Not 125 at the top: a CHT8305 reaches it with all bits set, and no room has it. Not the maker's 0 to 50 or 60 °C: a thermometer in a cold garage must go on working.
2. **The whole packet does not count,** as with 0.00 °C and 0 % (B162): temperature, humidity, battery and signal stay those of the last good one, also its time and its counter. It counts as lost, so the loss in percent says how many measurements were of no use.
   Over a connection it is a failed read, as a value that is too short: lost + 1, next try after 5 s and the closing of the connection.
3. **If every packet is like that:** "Sensor error" after 180 s if there never was a good one (B118), otherwise when the last good one is older than its limit: 90 to 480 s, with a connection 240 s. After that as with every failed sensor.
   The page shows the last good value with its age. The log has one line with the value at the first bad one, and the next line only after a good one in between; otherwise the loss would look like bad reception.
4. A check for jumps would also drop true values (01, K08) and needs a number that nobody has measured.

Switch: `ble_range_checked` in `sensor_deviations.h`, separate from B162's.
**Against it.** A room above 85 °C (a sauna) becomes "Sensor error" instead of "too warm"; the heating is off in both cases unless "keep heating on sensor failure" is on. A thermometer that is read over a connection and always gives nonsense is asked every 5.5 s instead of every 2 min, which empties its battery.

## 77. Frost protection and a low `emitterCap` (B77d)
2026-12-30.

**Facts.** The page says of frost protection that it asks for at least 35 °C, also in mode Off, against burst pipes; and of the cap that it is a hard limit after everything else, for the screed of underfloor heating, range 35 to 60 °C, 0 = off [W, 3.0.0 and 3.0.1.alpha].
So inside the range the two never contradict each other. But the field takes 1 to 34 as well. The firmware then asks for 35 °C in frost [E]; in normal heating the water never gets warmer than the cap, and up to 10 there is no heat at all [04, 4.10].
B77d takes the lower of both, except for a cap of 1 to 10. It changes nothing inside the range, and below it this is the room temperature that is left if the water stays at the cap [M: Hybrid's own curve, steady state, water = mean of the emitter]:

| Water, °C | Radiators made for 60: -10 / -20 °C outside | Underfloor made for 40: -10 / -20 |
|---|---|---|
| 11 | -2 / -8 | 3 / -1 |
| 20 | 2 / -4 | 8 / 5 |
| 25 | 4 / -1 | 11 / 8 |
| 28 | 5 / 0 | 13 / 10 |
| 35, the original | 9 / 3.5 | 18 / 14 |

**Oversight: no.** The vendor's own range begins where the frost flow is. Only below it the two texts contradict each other, and there burst pipes are worse than water of 35 °C.
**Options.** (a) the lower of both, as now; (b) the same, but at least 28 °C, the lowest flow that Hybrid learns with a cap: still colder than the original in a hard frost; (c) always 35, as the original.
**Decision: (c).** B77d goes out with its switch and its exception for 1 to 10. CH max and the limits of the boiler stay the last word, as in the original. B109 stays: the calibration asks for 65 °C, and that can harm a screed.
**Reasons.** Whatever the cap, the house is never less protected than with the original. 35 °C harms no underfloor heating: it is the lowest cap that the vendor offers, 50 is the one for a screed, and the room is below 7 °C at that moment (11 at most with the page's thresholds). Less code.
**Against it.** Whoever sets 25 on purpose, for example to warm up a new screed slowly, gets 35 °C in frost, against the words "hard limit"; the same with the original. A low CH max prevents it, or frost protection off.
**Tests.** Room 5 °C, mode off and heat, cap 0, 5, 11, 20, 30, 35, 50: always 35; with CH max 30: 30; calibration and "maximum modulation 0" still not above the cap. In the runs for side effects the rule "not above `emitterCap`" does not count for state 6, nor after it until the ramp has reached the cap; in that time the setpoint has to fall in every pass. The page stays as it is. After the tenth.
**After the frost,** also as the original: if heating goes on, the ramp starts at the 35 °C (04, 4.10, step 11), so with a cap below 35 the setpoint stays above it for a while: in the first 48 h of heating it falls by at most 3 K/min, from 35 to 11 in about 8 min, with `rampLimit` 0.3 in up to 27 min. After these 48 h there is no ramp while the room is more than 2 K too cold. No harm, for the same reason as the 35 °C themselves.

## 78. A restored backup with another heating curve (rest of B185)
2026-12-30.

**Facts.** The backup holds the learned values too, and the page promises that all settings are replaced by those of the file [W]. A known `learnFad` takes the place of `flowAtDesign` in the curve (04, 4.3).
When `flowAtDesign` changes by more than 0.01, the next pass clears `learnFad` and forgets it in memory (04b, 4.1) [E]. The original does not ask where the change came from. So on a new unit, after a reset or after an edit of the curve the learned value of the file is written and lost at once. The same file a second time keeps it, because `flowAtDesign` no longer changes [C].
**Oversight:** yes, fairly sure. The clearing has a good reason: a learned value belongs to the curve that it was learned with. But in a file the two belong together, because every edit clears the old one. So here it hits the only value that fits. B185 already says that a restored learned value counts.
**Options.** (a) As the original. (b) The value of the file counts. (c) Never clear at a restore: then a file without `learnFad` would leave the value of the old curve in force.
**Decision: (b).**
1. A new `flowAtDesign` and a `learnFad` in the same restore: the `learnFad` of the file counts at once and stays; 0 means "nothing learned".
2. A new `flowAtDesign` without `learnFad` (page, `/save-config`, MQTT, a file with a part of the settings): cleared, as in the original.
3. Our own hourly save of `learnFad` is not "from the file": an edit of the curve in the same pass still clears it.

It is a part of B185 and has the same switch, `learned_values_follow_settings`. After the tenth; until then as the original.
**What it brings:** little. Without it the nightly step learns the curve again, up to 1 K a night, and until then the room trim evens out up to `trimAuth` (8 K).
**Against it.** Whoever changes `flowAtDesign` in the file by hand and leaves `learnFad` in it sees no effect, because the learned value goes first; with the original the change works. Remedy: `learnFad` 0 in the file, or the curve on the page.
**Tests.** Unit at 55 without a learned value, file with 60 and 63: 63 in the curve at once, after the hourly save and after a restart. File with 60 and 0, and with 60 alone, on a unit that has learned 58: nothing learned. Edit of the curve in the very pass of the hourly save: cleared. `demandHours` stays (B77b). Switch off: as the original.

## 81. The first word about heating after a start (B03)
2026-12-30. **Not built yet.**

**Facts.** At the first contact, about 0.5 s after the start, a measurement is started; the next poll reads it 5 s later. The first ID 0 is the tenth word, 5.0 s after the start [E, `05e-heat-cold-room.json`]. The original takes 0.0 °C for the room until then and says "on", also in a warm room.
Ours waits for the real value (B03), so in a room that is too cold it says "off" first and "on" 2.6 s later [E, 11 of 11 starts with exact times]. If the boiler answers so slowly that ten words take more than 5.5 s, the first word is right by chance.
With the external sensor and Bluetooth the original has no value at that time either and says "off" as well (01, 5; 02, 4.12).
**What it costs** [recordings of a real boiler of this kind]: the flame goes out at once and comes back soon after the "on". The boiler does not begin its waiting time; that one follows only when it has switched off by itself. All the pauses seen were longer than 2.6 s, so for one this short it is a conclusion [?]. So it is one more burner start at a restart with the burner on, and no danger.
**Oversight:** ours. The correction of B03 brings a wrong word that the original does not send.
**Options.** (a) Leave it. (b) No ID 0 until there is a room value: the boiler would hear nothing about hot water, and we nothing about flame and faults, for up to 20 s with the external sensor and longer with Bluetooth; it needs a limit of its own and changes the order of the first words. (c) Read the first measurement as soon as it is ready. (d) Remember the last word over a restart: heating without a measured room.
**Decision: (c).** After the first contact the first measurement is read 200 ms after it was started, once. Then the rhythm of 5 s goes on from there. If the sensor is still busy at that moment or does not answer, it goes on as without the correction. No new switch: it belongs to `builtin_needs_reading`; off, everything is as in the original.
**Reasons.** The same number of measurements, and the first value is the one that the original reads too, only 4.8 s earlier. The chip needs 80 ms; 200 is more than the 177 ms that the original itself waits at most for a measurement (05b, 4). There are 4 s to spare before the first ID 0. The first control pass comes at about 0.8 s, nearer to the original's 0.5 s than now. The screen shows the room almost at once.
**External sensor, Bluetooth, MQTT:** as the original.
**Against it.** One more time constant that has not run on hardware. And the case is rare: a restart while the burner is on.
**Tests.** First ID 0 with the built-in sensor, 19 °C, target 21: "on" (without the change "off"). 24 °C, target 20.5: "off". Sensor missing, busy for ever, or a bus that hangs: "off", one more try to read at most, one time-out at most, then the rhythm as before. Contact only at a later poll: read 200 ms after that one. Wrap of the counter between start and read. Switch off: read after 5 s.

## 88. The fallback to the built-in sensor is off by default (F01)
2026-12-31. "On by default" was decided, built and reversed on the same day, before any release.

**Why it was to be on:** an empty battery in the Bluetooth thermometer means a cold house, although a second thermometer sits in the device. Whoever had never touched the switch would have got "on" with the update.
**Why it was reversed.** The last review calculated a thermostat that hangs where the heating does not reach: built-in sensor constant at 8 or 14 °C, room sensor lost for 24 hours. It asks for heat without end: room 34 °C, water 80 °C; with CH max 57 °C the room gets 27.6 °C. The learned difference does not help, it counts for 3 K at most. An update must not switch that on for people who have not asked for it. The proof before had only looked at sensors up to 5 K cooler that follow the room.
**Decision.** Off until somebody switches it on, as the original heats and as in 1.0.0. A stored or restored "on" stays on. The help recommends it for a thermostat in a heated room and warns of the other case.
**What stays of it:** the difference between the two sensors is learned also while the fallback is off, so that it is known when somebody switches it on.
**What it does without a loss of the sensor:** nothing. With the built-in sensor as the source: nothing.
**Heating proof** in simulated houses, also of the case above: `tests/system/lost_values.h`, program `system_lost_values`; the figures are in `features/F01-sensor-fallback.md`.
**Known limits when it is on.** The built-in sensor may be in another room, and reads too high in its warm case. The learned difference corrects that, once both have worked for 6 hours; before that the room can stay 1 to 2 °C too cool. In a cooler place than the chosen sensor the room gets too warm: by the whole difference before anything is learned, and later by what is above 3 K. Home, the screen and Home Assistant tell the failure. Burner protection waits while the built-in sensor stands in.
**Home Assistant:** the entity "Room Sensor Fallback" is there while the fallback is on. With the built-in sensor as the source it stays "off" and does not disappear: an entity that comes and goes with a choice of the source would leave automations without it.
**On by default later:** only with a guard that stops a stand-in whose sensor does not follow the heating, and with a review of its own.

## 89. Start values of the PID for a thermostat that has never heated
2026-12-31.

**Before:** Kp 30, Ki 0.01 and no floor, "as the original". Without a floor the PID starts at 10 °C after a pause and asks for water that no boiler makes; users of the original ask for a start at 20 to 35 °C (vendor's issues 6, 22 and 45).
**Evidence:** 270 simulated homes with our control code, 220 settings compared; simple rooms, nothing measured in a real home. Radiators: time more than 0.3 K too cold 4.2 → 1.7 %, swing of the room 0.50 → 0.39 K, burner starts a day 22.8 → 23.3. Underfloor heating: 2.6 → 0.3 %, 0.87 → 0.79 K, 11.5 → 14.2. Gas the same.
So the room is steadier, and the burner does not start less often: for that there is burner protection.
**Decision.** Kp 20, Ki 0.005, PID floor 25 °C for a thermostat that has never heated and for one that is reset. The PID stays the default algorithm and is the recommended one on the page, because it needs no outside temperature and suits most homes.
**Nobody's present heating changes by an update.** The table of defaults stays 30 / 0.01 / 0, because a missing entry has to go on meaning that. The new values are written as entries, once.
**"Never heated":** none of the entries `chMode`, `HeatingAlgo`, `pidKp`, `pidKi`, `chMin`, `chLimit`, `pidFloor` and `schedule` is there. The mode is off by default and stored on a change, so whoever has heated has `chMode`. One exception makes `schedule` the eighth: in a full storage "off" is stored by erasing the entry (B191), and only a long schedule fills it.
**A read fault is not "never heated".** ESP-IDF answers "not found" for an entry on a page that it cannot read (nvs_storage.cpp, `Storage::findItem`). Only its statistics fail then. So `Storage::look_for()` says "missing" only when both agree, and nothing is written unless all eight are missing in areas that are open. What it cannot tell: an entry that ESP-IDF itself has thrown away, because its checksum was wrong.
**Settings file without `pidFloor`:** means no floor, not the floor that this thermostat has. The file is recognised by Kp and Ki, because the console sends single settings the same way.
**A floor of exactly 25 counts as never chosen.** "Go back" then does not ask for a CH min, the notice after a visit to the original does not name the floor, and the page lowers it by itself when CH max is set below 30 °C, and says so. Whoever has chosen 25 loses nothing by it. An entry of its own would be one more that can go wrong.
**Known limits.** A power cut between the entries leaves a mix of old and new values for good; each mix is safe. If our own storage area does not open, a reset keeps 30 / 0.01 / 0, because the floor could not be stored.
**Way back:** the original uses the stored Kp and Ki and does not know the floor.
**How to undo it:** `kStart...` in `core/include/ot3/settings.h`; on the page `startValuesOfPid` in `fixes.js`.
