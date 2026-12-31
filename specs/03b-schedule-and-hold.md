# 03b Weekly schedule, hold and optimum start

Firmware 3.0.0. Evidence tags as in `specs/README.md`. [E] = run in the emulator with the original code and the original time zone code: `specs/vectors/03-schedule.json`,
`03-hold.json`. [C] = machine code, with address. [W] = web page (V27). K and V numbers: `docs/research/known-bugs.md`, `docs/sources.md`.

## 1. Purpose

- **Schedule**: writes a value into the room setpoint `roomSp` at set times of the week.
- **Hold** (boost, away, vacation): replaces the room setpoint until an end time, then puts the right one back.
- **Optimum start**: starts a schedule point earlier, so that the room is warm in time.

All three only write `roomSp`. They do not switch the heating mode.

## 2. Inputs and outputs

| In | From |
|---|---|
| `schedule`, `scheduleEn`, `tz`, `optStart`, `maxPreheatMin`, `learnM0`, `frostTemp`, `roomSpMin`, `roomSpMax`, `chMode`, `roomSp` | settings (03a) |
| room temperature, selected outside temperature or "unknown" | thermostat manager (01) |
| Unix time | network time |
| hold requests | `/hold` (03c); the display, if it offers it (05) |

| Out | To |
|---|---|
| `roomSp` | settings, from there to control (01, 04) |
| hold mode, hold setpoint, end time | WebSocket (03c), Hybrid (04), display (05) |
| learned warm-up rate | `learnM0` |

## 3. State

| Part | State | Survives restart |
|---|---|---|
| Schedule | phase: *search*, *none*, *waiting*; next point (Unix time, value); time of the last check | no |
| Hold | mode 0 off, 1 boost, 2 away, 3 vacation; `temp`, `revert`, `until`, `start`, `pend` | yes, NVS namespace `ot-hold` |
| Optimum start | early start running, value, start time and deficit; learned rate | only the rate |

`ot-hold` [E, column `stored`]: `mode` u8, `temp` and `revert` 4-byte float blobs, `until` and `start` i64 (Unix s, 0 = none), `pend` u32 (s). Written at every start, change and end of a hold.

## 4. Behaviour

### 4.1 Schedule format

Setting `schedule`, JSON text. Default `{}`.

```
{"mo":[{"t":"07:00","v":21},{"t":"22:30","v":16.5}], "tu":[...], "we":[], ...}
```

- Days `su mo tu we th fr sa`. A day may be missing or empty.
- `t` is read as hour:minute, 0 to 23 and 0 to 59, leading zeros not needed, text after it is ignored (`"7:5"`, `"08:00x"` are valid). `v` must be a number.
- Entries that do not fit are skipped, the others still count [E]. A day counts only as a list, an entry only as an object, `v` only as a number: anything of this in quotes is skipped [E].
- `v` is not limited: 45 and -3 are written to `roomSp` as they are [E]. The page offers 5 to 30 in steps of 0.5 [W]. Ours (`design-decisions.md` no. 59): above 30 it counts as damaged and 21 is used; every other one goes to the nearer limit (B60). The text stays.
- **Entries must be in time order.** The original does not sort. It takes the first entry of the array that is not past, so an entry behind a later one never runs [E].
- Text that is not JSON acts like an empty schedule [E]. Size limit: 3a-8.

### 4.2 Evaluation

In every pass of the main loop the hold runs first (4.5), then the schedule in these steps; "end" = nothing more in this pass [E, C 42026bc4]:
1. `scheduleEn` off: end, nothing changes.
2. Hold active or mode `cool`: phase = *search*, end. In every pass, not only in a check.
3. Text of `schedule` changed since the last pass that got here: phase = *search*, go on. The same text sent again is no change.
4. Phase *none*: end.
5. T = time of the last check. First pass since the restart that gets here: T = now, end. Less than 20,000 ms since T: end. Else T = now and check:

| Phase | Check |
|---|---|
| search | Text is not JSON: *none*, even without a valid clock [C]. Local year before 2017: stay. Else today's entries with time >= current hour:minute, then all entries of the next 7 days; first match in the order of the text: store its time and value, *waiting*. No match: *none* |
| waiting | First optimum start (4.6) if `optStart` is on, also in the check in which the point is due. Then, if now is later than the stored time (not equal): `roomSp` = stored value, phase = *search* |

| Situation | Phase | Stored point | T | Running early start |
|---|---|---|---|---|
| hold, `cool` | *search* | searched anew afterwards | stays | kept, not looked at |
| schedule off | stays | stays, however old | stays | kept, not looked at |
| *none* | until new text, hold or `cool` | - | stays | kept, not looked at |
| new text | *search* in the next pass; sent while off: in the first pass after switching on | replaced in the next check | stays | goes on with its own target and end |
| `tz` changed | stays | keeps the time of the old zone until the next search | stays | goes on |
| restart | *search* | none | step 5 | gone; `roomSp` stays raised |

Examples [E], points 08:00 = 18 and 22:00 = 16, boost since 07:55. User sets 23 at 08:00:45: check at once, finds 08:00 again (current minute), 18 at 08:01:05. User sets 23 at 08:01:05: check at once, waits for 22:00, 23 stays. Schedule off at 07:55, on at 08:50:07: 18 at 08:50:07; with a new text (08:00 = 19, 12:00 = 17) sent while off: waits for 12:00, setpoint stays.

- In the modes `off` and `manual` the schedule keeps writing `roomSp` [E]. The value counts when the mode goes back to `heat`.
- A new text acts the same from HTTP and from MQTT [E].

Effects:

| Case [E] | Result |
|---|---|
| Point 08:00, thermostat running | applied at the first check after 08:00:00, so 0 to 20 s late |
| Same point, second time | the search accepts the current minute again. A point that was waited for is therefore always applied **a second time 40 s later** |
| User changes the setpoint within about 40 s after a point | overwritten once (3b-2) |
| Hold starts after the time of a point and before the check that applies it | the point is lost, the hold puts the value of before the point back (3b-10) |
| User changes it later | stays until the next point, on whatever day |
| Start or power-up in the minute of a point | point applied |
| Start in the middle of a slot | slot value **not** applied; `roomSp` as saved, until the next point (3b-1) |
| One entry a week | next match is the same weekday of the next week |
| 00:00 | belongs to the day that begins |

### 4.3 Clock and time zone

- Local time comes from the POSIX rule in `tz`. `tz_id` is only a number for the page.
- Point in the hour that does not exist (02:30 at the start of summer time): applied at 03:30 summer time [E].
- Point in the hour that comes twice (02:30 at the end of summer time): applied once, at the **second** 02:30 [E].
- Clock jumps forward over a point: applied at the next check. Clock jumps back: the stored next point stays; points in between are not repeated [E].
- No time after power-up: nothing is applied until network time arrives [E]. The board has no clock battery (V02#33).

### 4.4 Points missed

1. Local year before 2017 or text not JSON: none. This is the only clock test here; the hold's own limit (2025) does not count.
2. For i = 0 to 7, weekday today - i. i = 0: entries with hour:minute <= the clock's. i > 0: all. The last fitting entry in the order of the text counts; the first day that has one ends the search.
3. Its time = calendar day of (now - i × 86,400 s) in local time, with the entry's hour:minute, as Unix time (4.3).

The original uses it only at the end of a hold (4.5); it never looks back otherwise. For entries in time order it is the latest one.
Ours (switch B148): count the days on the calendar; an entry fits only if its Unix time is <= now.

| Example (CET, 2026, target 21) | Original | Ours |
|---|---|---|
| Sun 22:00 = 16, hold 29 Mar 12:00 to 30 Mar 00:30 | 21 | 16 |
| Fri 17:15 = 16, hold 24 Oct 12:00 to 25 Oct 23:30 | 16 | 21 |
| Sun 02:30 = 16, hold 29 Mar 01:00 to 03:10 | 16 at 03:10 already | 16 at 03:30 |

### 4.5 Hold

Request: mode, optional `temp`, optional `minutes` (03c).

| Mode | Default `temp` | Default time |
|---|---|---|
| boost | `roomSp` + 2.0; if a hold is active, its `revert` + 2.0 | 60 min |
| away | 16.0 | no end |
| vacation | setting `frostTemp`. **Ours, only for the MQTT command `hold`:** the higher of 10 °C and `frostTemp` (`design-decisions.md` no. 84) | no end |

- Missing `minutes` = default time.
- Limit L: below `roomSpMin` = `roomSpMin`; else above `roomSpMax` = `roomSpMax`; else unchanged [E, C 4201abe8, 4201a9e8].
- Sent `temp` (a JSON number, else missing; ours: also a text with a number, anything else except `null`: 400, nothing changes, B158): round to 0.1 (half away from zero), raise to `roomSpMin`, lower to `roomSpMax`, then L. 1e39 and 1e400 count as infinite: upper limit; -1e39: lower limit [E].
- Default values (`revert` + 2, 16.0, `frostTemp`) and the value put back: only L, **not rounded**. Boost on 20.55 = 22.55; `frostTemp` 7.25 = 7.25. `revert` is stored without limits [E].
- Limits the wrong way round (25 / 20): a sent `temp` always gives 25. Default and put-back values: below 25 gives 25, from 25 on gives 20 (boost on 21 = 25, on 24 = 20) [E]. Ours: they count as swapped, for the hold and for the value put back, as everywhere (B60).
- `minutes`: a whole number 0 to 4,294,967,295 without point or exponent. Anything else (-5, 60.0, 6e1, "60", 4294967296) = missing. 0 = missing. Above 129,600 = 129,600 [E]. Ours: a text with a number and a number with a point are read too, a fraction counts as a full minute; from 4,294,967,296 on also 129,600; below 0 or no number: 400, nothing changes (decision 54, B158).
- Schedule `v` that is not finite as a float: ours skips the entry.
- Page: boost 60 min, away 16 °C, **vacation 10 °C** (sends the value, so the firmware's default is not used) [W].

Start [C 4201abe8, E]:

1. In mode `cool`: refused. `/hold` still answers 200 "OK" (3b-6).
2. First hold: `revert` = `roomSp`, `start` = now (0 if the clock is not valid). Changing from one hold to another keeps both.
3. Clock valid (Unix time >= 1 735 689 600, i.e. 2025-01-01): `until` = now + time. Else `pend` = time in s.
4. `roomSp` = `temp`. Save.

Every 1000 ms while active, in this order [C 4201aadc, E]:

| Condition | Action |
|---|---|
| mode is `cool` | end, put back |
| `roomSp` differs from `temp` by more than 0.05 | the user or a program chose another setpoint: end, **do not** put back |
| `pend` > 0 and clock valid | `until` = now + `pend`, `pend` = 0 |
| `until` > 0, **clock valid** and now >= `until` | end, put back. Without a valid clock (before 2025) the hold goes on and ends in the first pass with one [E] |

Put back: if the schedule is on and the value that applies now (4.4) comes from a point later than `start` (or `start` is unknown), take that value; else `revert`. Limited to `roomSpMin`..`roomSpMax`.
Ours, a correction (`design-decisions.md` no. 59): a `revert` above 30 in the storage counts as damaged. 21 comes back instead, within the limits, not `roomSpMax` as by the rule above, and the log names it. A schedule point above 30 counts as damaged too and gives 21, everywhere (4.1), also when ours stores one from before the hold as `revert` (B30).
Request `off`: end, put back. A setpoint that somebody chose since the last pass is then lost [E, review of F11]. Ours: such a setpoint ends the hold at once, without putting back.
Storage: the hold is written at once, `roomSp` 5 s later with the settings (03a, 4.2). After a power cut in between a hold that has ended is gone, but its `temp` stays in `roomSp`; one that has begun ends in the first pass [C 4201a9e8, 4200ee68; E for the end: Away, "off", cut 2 s later: no hold, target 16; cut 10 s later: 20] (B173).
Ours: both are written directly one after the other, in an order that leaves both or none: at the end `roomSp` first, at the start `mode` after the other entries and then `roomSp`, for another `temp` first the end, then the start.
  If the storage refuses one of them, neither counts as stored; every 15 minutes both are tried again. Until then a restart finds the state from before.

Stored hold at the start [E, C 4201a858]. `mode` missing or not 1 to 3: no hold. Otherwise the hold goes on, values taken without limits; missing entries:

| `temp` | `revert` | `until` | `start` | `pend` |
|---|---|---|---|---|
| `roomSp` | the `temp` just found | 0 = no end | 0 = unknown: the value that applies now goes before `revert` | 0 |

A stored `temp` more than 0.05 away from `roomSp` ends the hold in the first pass, nothing put back. `temp` is compared as stored, never limited. `roomSp` is compared as the screen has left it: with heating on, the heating page has rounded it to `RoomSpStep` and limited it before (B86; 05d, S1), because the main loop waits until the screen is set up (05a, step 11); with heating off it is as stored [E, the complete original with its screen: page after 477 ms, first pass after 520 ms]. By the same rule a stored pair of 21.3 / 21.3 with step 0.5 ends there with 21.5, without any limit [R, not run]; ours goes on, because only a touch rounds.
Ours (F11): if the start has limited `roomSp` in use (03a, `roomSpMin`), the `temp` in use is limited too, so the hold goes on; the storage keeps both as they are, also when the time that is left is saved.
Ours, a correction (`design-decisions.md` no. 59): a stored `roomSp` above 30 is not limited but counts as damaged, so 21 is in use, within the limits. With 45 / 45 and limits 5 to 30 the `temp` in use is 30, so the hold does not go on: it ends in the first pass, and the target stays at 21. A stored `revert` above 30: see "Put back" above.
As soon as somebody sets a target or changes the limits, the value in use counts and both are stored with it. With 25 stored, `roomSpMax` 20 and then 30 again it stays at 20: that is what the page shows and the room has, and a higher limit must not heat the room by itself. A stored `temp` or `revert` that is not finite counts as missing.

| Stored `roomSp` / `temp`, limits; no schedule | Original [E], complete with its screen, 30 s after the start | Ours |
|---|---|---|
| 25 / 22, 5 to 22 | goes on, target 22 | the same |
| 21 / 19, 10 to 30 | ends, target 21 | the same |
| 25 / 25, 5 to 20 | ends, target 20 | **goes on**, target 20 |
| 25 / 27, 5 to 20 | ends, target 20 | **goes on**, target 20 |
| 8 / 6, 10 to 30 | ends, target 10 | **goes on**, target 10 |
| 25 / 22, 5 to 22, heating off | ends, target 25 | **goes on**, target 22; nothing heats |

Ours stays different (B60, B86, `design-decisions.md` no. 20): a target that only the limits or the page have moved was chosen by nobody, so it does not end a hold. That is the reason for 25 / 25, a hold with 25 and a lower limit set afterwards.
The three rows below it are accepted as rare: there the hold and the target did not belong together before. Ours goes on because it compares only what the limits leave. As far as known it takes a restart or a power cut in the 5 s before the original has stored the target of the hold, and limits that were moved as well.
With heating on the target after the start is the same in every row. Later it can differ: while the hold runs, the schedule waits, and its end puts `revert` back. 25 / 25 with `revert` 18 and limits 5 to 20 goes to 18 in ours at the end of the hold; the original stays at 20 until the next point or until somebody sets a target [E].

| Case [E `03-hold.json`] | Result |
|---|---|
| Boost at 07:50 for 20 min, schedule point 08:00 = 18 | 18 at 08:10 |
| Same with schedule off | old setpoint at 08:10 |
| Restart during a hold | goes on; end time unchanged |
| Restart after the end time | ends at the first pass with a valid clock |
| Clock unknown | hold runs; the full time starts when the clock arrives |
| Clock never arrives | hold **never ends** (3b-5) |
| Mode `off` | hold runs and ends normally, but nothing heats |

### 4.6 Optimum start

Runs in phase *waiting* at every check if `optStart` is on, **in every heating algorithm**, not only Hybrid [E with PID; C 42026214: the algorithm is not looked at]. Not during a hold.

1. deficit = value of the next point - room temperature. Needs deficit > 0.2 K and `roomSp` + 0.2 < value. It is **not** checked whether the room temperature is known (3b-9) [C 42026214].
2. minutes = rate × deficit × f, at most `maxPreheatMin`. f = 1 if the outside temperature is unknown, else max(0.5, 1 + (15 - outside) × 0.024) [E *optimum_start_minutes*].

Called only in a check in *waiting* with `optStart` on. One call does A or B, never both.
- **B, none running:** conditions of steps 1 and 2, and now >= stored time - minutes × 60 s: `roomSp` = stored value, phase = *search*. The early start keeps its **own** target (this value), end (time of the point), deficit and start time; no new point, text or zone changes them.
- The next check searches again (a new zone counts from here), the one after it is the first to do A.
- **A, one running:** reached = room >= own target - 0.2; passed = now > own end; changed = `roomSp` more than 0.3 away from the own target. None of them: goes on. Otherwise it ends; `roomSp` is not touched.
- **Learning**, only when it ends: reached, not changed, deficit > 0.3, even if the end has passed too. x = minutes since its start / deficit; used if 1 < x < 400. Rate = 0.8 × rate + 0.2 × x, limited to 10..120 min/K [E *optimum_start_learning*]. Start value 30. Saved as `learnM0` within the hour.
- After the end, B is possible again from the next check on, also for the same point: user sets 17 at 07:10:00, 21 again at 07:10:20 (3b-4).
- New text while one runs: no other begins until it ends. 08:00 = 21 replaced by 09:00 = 24 at 07:00, room 18.5: 21 until 08:00:20 (ends), 24 at 08:00:40.
- Point due and room colder: B runs just before the point is applied and ends 40 s later without learning. Not visible.
- `optStart` off or a hold: a running one is kept, and that time counts for x. Start 06:45, deficit 2.5, `optStart` off 07:30 to 08:30, room warm at 08:20: x = 42, rate 30 becomes 32.4.

## 5. Timing

| What | Value |
|---|---|
| schedule check | every 20 000 ms, first after 20 s |
| hold check | every 1000 ms |
| hold: longest | 129 600 min |
| boost default | 60 min |

## 6. Constants

Boost +2.0 K; away 16.0 °C; end of hold by change > 0.05 K; valid clock for hold 1 735 689 600; for the schedule year >= 2017; optimum start: 0.2 K, factor 0.6 per 25 K around 15 °C, floor 0.5, rate 10..120, new share 0.2.

## 7. Test vectors

`specs/vectors/03-schedule.json` (*cases*, *value_that_applies_now*, *optimum_start_minutes*, *optimum_start_learning*, *optimum_start_cases*) and `03-hold.json` (*cases*, *restarts*), from `tools/re/gen_vectors_03b.py`.
A test must run the passes at the same seconds as the vector (`pass_every_s`), because the 20 s grid decides the exact second. For our firmware compare the resulting setpoints and allow 20 s.

## 8. Defects in the original

| No. | What | Verdict | Ours |
|---|---|---|---|
| 3b-1 | K29: after a restart or power-up in the middle of a slot, points missed while off are not made up for. The vendor lists this as fixed in 3.0.0 (V04), but the code only accepts a point of the **current minute** | **Proven** on 3.0.0 | one rule for the whole schedule, 8.1: after a start the point in force is applied unless it was applied before. A setpoint the user chose in the same slot survives |
| 3b-2 | A point is applied twice, about 40 s apart. A user change in between is lost. A log of a 2.2 build shows the same (V22) | **Proven** | each point is applied once (8.1) |
| 3b-3 | Schedule off before a point and on again after it: the old point is applied at once, however long ago. Example: off at 07:51, on at 08:50, 08:00 value set at 08:50. This may be welcome, but switching on in mid-slot otherwise does **not** apply the slot, so the behaviour depends on the past. By page and `/save-schedule` only: `skd_en` by MQTT looks for the next point anew and applies nothing [E] | **Proven** | switching the schedule on always applies the point now in force; the waiting point is dropped when it is switched off (8.1). The page says that the schedule goes before the dial while it is on [W] |
| 3b-4 | User lowers the setpoint during an early start: at the next check it is raised again | **Proven** | a change by the user during an early start ends it, and this point gets no other early start; the point itself comes at its time |
| 3b-5 | Hold with a time but without a clock never ends; the time starts anew after a restart | **Proven** (no end in 2 h; not longer) | count seconds of uptime until the clock is known and store the remaining time every `HOLD_SAVE_PERIOD` (15 min), so that a restart does not start it anew. In seconds, because 90 days do not fit into 32 bit ms |
| 3b-6 | `/hold` answers "OK" in mode `cool` although nothing happens | **Proven** | 400 with the text of 3.0.1.alpha: `hold not available (cool mode or unusable setpoint)` |
| 3b-7 | Time zone changed: the stored next point keeps the old zone, so the next point comes at the wrong hour, once | **Proven** | search again; the point now in force is applied unless it was applied before (8.1), as the vendor's release notes promise for a change of the zone (V04) |
| 3b-8 | Entries out of time order are lost without a message | **Proven** | sort when reading; the stored text stays as it is |
| 3b-9 | Optimum start takes the room temperature 0.0 that stands there before the first sensor value: the point is started `maxPreheatMin` early after a restart | **Proven** (*optimum_start_cases*) | no early start before the first valid room value |
| 3b-10 | A point is applied only at its check, 0 to 20 s late. A hold that starts in between keeps the setpoint of before the point as `revert`, and its `start` is after the point: 06:00 = 21, before it 16, away for 10 min at 06:00:03: 16 until 22:00; boost at 06:00:03: 18, then 16. A setpoint sent in between is overwritten at the check | **Proven** (the second of the point itself included) | a point counts from its time on (8.1, "Orders") |
| - | K40, K41: page or thermostat dead with a large schedule, or crash when restoring one | **Unproven** on 3.0.0: up to 40 points a day are parsed and used in the emulator, which does not show lack of memory on the real chip | copy; test on hardware with 24 points a day |
| - | K105: clock not set, misspelled server | **Refuted** for the names: `pool.ntp.org`, `time.nist.gov`, `time.google.com` are right in 3.0.0 [C 4202cdb8] | copy |

### 8.1 Which point applies: one rule
**Remembered point** = the point applied last, as UTC time and value, in NVS; written when a point is applied.
**Point in force** = the last one not after now, within 7 days (4.4).

| Moment | What happens |
|---|---|
| schedule switched on (off before) | the point in force is applied, always |
| clock valid for the first time after a start | the point in force is applied if it is not the remembered one: other time or other value. **Nothing remembered** (first start of ours, coming back from the original, storage of our extras closed): it is remembered, not applied, as in the original (`design-decisions.md`, no. 66) |
| schedule text changed; time zone changed | the point in force is applied if it is not the remembered one: other time, other value, or nothing remembered |
| while running | wait for the next point after now; apply it once, in the first pass with now >= its time (whole seconds), not only at the 20 s check |

- **Orders (B159, decision 55):** before a hold is started and before a setpoint from the page, MQTT or the display is taken, everything that is due is applied at once, without waiting for the 20 s check: first what the three upper lines of the table still wait for; then, in phase *search*, the search; then a waiting point with time <= now.
  T, the learning and a running early start are not touched, and no early start begins. Nothing of this without a valid clock or with the schedule off; during a hold or in mode `cool` only the three upper lines, as in a pass. Not for restore and console.
- During a hold the first three do not touch `roomSp`: the value becomes the hold's `revert`, and the hold goes on.
- Points that pass during a hold or in mode `cool` count as done, as in the original; what applies after a hold is decided by 4.5. In mode `cool` nothing is applied.
- Schedule off: nothing is applied and nothing waits. A request that says "on" while it is on is no change; nor is the same text sent again.
- Clock set back: points already applied do not come again. Clock set forward over a point: it is applied at the next check, as in the original.
- Text changed: 3.0.0 waits for the next point; 3.0.1.alpha takes over the point in force [C, read in the image, 0x42027124 and 0x420272d7, not run].
  Because only the point in force is compared, a user's setpoint stays when another day is edited.

3b-1 to 3b-10 change behaviour a user can see. The parity test compares the vectors marked by these cases separately.

## 9. Open questions

1. [?] DHCP option 42 (time server from the router): the code asks for it [C 420a6718 seen as a call only]. The vendor says it is supported (V01#23). Not run.
2. How the display starts a hold and shows it: spec 05.
3. Learning was run once, with a room value set by hand (0.1 K below the target); the margin of 0.2 K was read, not run. The early start and the hold were only run with fixed room temperatures.

## 10. Differences between versions

Hold and optimum start are new in 3.0.0 (V04, V12). The double application (3b-2) is already in a 2.2 build (V22).
