# 04b Hybrid: everything around the algorithm

Belongs to `04-hybrid.md` (the core; its notation 2.1 is used here). Target P1 for optimum start, calibration, learned values and "maximum modulation 0"; P2 for texts.
Covered elsewhere and not repeated: capability map and hourly health check (spec 02, 4.7), choice of the outside source (spec 01, 4.4), keeping the trim integral over a restart
(spec 01, 4.12), cooling and request bits (spec 01), web server (spec 03).

Evidence tags as usual. [E] here: original functions run in the emulator and compared with models written from this description; vectors in `vectors/04-services.json`.

## 1 Purpose

Feed the core with inputs, hand its result on, store what it learned, and offer: optimum start, calibration of the lowest boiler power, hot-water boost with weekly
legionella run, "maximum modulation 0" while pulsing, and the diagnostic page.

## 2 Settings

Core settings are in 04, 2.2. The server checks only that a number is a number and finite [C 0x420314c8, 0x4200ee68]; one user runs trimAuth 20 although the page allows 15 [W V01#78]. Whole numbers are cut to 16 bit
(minBurnSec, minOffSec) or 8 bit (maxCyclesH) when passed to the core.

| Setting | Default | Page range | Meaning |
|---|---|---|---|
| `optStart` | on | | optimum start (4.3) |
| `maxPreheatMin` | 180 | 30-360 | min, longest lead |
| `pwmId14Zero` | off | | "maximum modulation 0" while pulsing (4.5) |
| `legionellaEn`, `legionellaDay` | off, 0 | 0-6 | weekly hot-water boost, 0 = Sunday |

Not shown on the page, written by the firmware: `learnFad` 0, `learnM0` 30, `learnTflow` 0, `learnOpv` 0, `learnDemandH` 0, `capUnsup` `capQuar` `capKey` 0.

## 3 State

`preheatMinPerK` (30; min per K, "M" below), calibration variables (4.4), saved limits (4.5), boost end time and temperature (4.6), optimum start: pending, end time, deficit, start time (4.3).

## 4 Behaviour

### 4.1 Learned values: storage [E for the functions, C 0x4202be6c, 0x4202c34c for the calls]

| Value | Setting | At boot |
|---|---|---|
| learnedFlow | `learnFad` | <= 1 means none (NaN) |
| M | `learnM0` | < 10: 30 |
| steadyFlow | `learnTflow` | <= 1: NaN |
| opv | `learnOpv` | <= 1: NaN |
| demandHours | `learnDemandH` | negative: 0 |

**Restore** (0x42037604) takes six values (learnedFlow, I, M, steadyFlow, opv, demandHours): learnedFlow is always taken, also NaN; I clamped to +-trimAuth; M only from 10 to 120; steadyFlow only
if not NaN; opv only if 30 < x < 90; demandHours only if 0 < x < 1 000 000, and it is **added** to the present value. At boot I is 0 here; spec 01, 4.12 sets it later.

**Saving:** every 3 600 000 ms, first time one hour after boot, all five; a setting is written to flash only if its value changed. NaN values are not saved.
A reset or a restore while it runs changes only the setting: the value in memory goes on and is saved over it within the hour (B185) [`learnM0` E, the others C]. Ours: the value in memory follows the setting at once.

**Curve edited by hand:** when `flowAtDesign` differs by more than 0.01 from the comparison value, which is the stored setting at a start and afterwards the value at the last clearing (small steps add up: 55, 55.009, 55.018 clears at the third) [E]: `learnFad` = 0, then restore is called with the present values and learnedFlow = NaN. Ours: not if a restored file brings its own `learnFad` (B185, `../docs/design-decisions.md`, no. 78).
Because of the adding, demandHours doubles (S5).

**Reset** (action `reset`): restore with (NaN, 0, 30, NaN, NaN, 0), trim integral 0, id14Ignored and its counter cleared; the five settings are set to 0 and M to 30. steadyFlow, opv and demandHours stay in memory,
because NaN and 0 are not taken, so the next hourly save writes them back (S6). The capability map is not reset.

### 4.2 Calling the core [E "input sample", C 0x42020e28]

Input mapping: 04, 2.3. Result: `tset` if `ch`, else 10.0, goes to the common path (spec 01). With heating off the core is still called (only with algorithm 3 and not in manual mode); a result above 10 then
means frost protection and sets a flag that allows the CH request although heating is off. The flag also blocks cooling, and keeps doing so until the next such call [C 0x42021488].

### 4.3 Optimum start [E "optimum start", 0x42026214, 0x42037244, 0x420372d8]

Called by the schedule loop at least every 20 s when a next schedule point exists (spec 03). Input: time in seconds, time and target of the next point, room setting `setpoint`, **unfiltered** room temperature, outside.

Nothing if optStart is off. All floats.

Not pending:
1. If target <= setpoint + 0.2: nothing. deficit = target - room; if deficit <= 0.2: nothing.
2. lead = clamp((deficit * M) * k, 0, maxPreheatMin) minutes; k = 1 if outside is NaN, else max(((15 - outside) * 0.6)/25 + 1, 0.5). (deficit <= 0 gives 0.)
3. If next - now <= lead * 60: write target into the setting `setpoint` (as if set by hand), pending; end = next, remember deficit and now.

Pending: reached = target - 0.2 <= room; moved = |setpoint - target| > 0.3. Stop when now > end, reached, or moved.
At the stop, if reached and not moved and deficit > 0.3: v = (minutes since start) / deficit; if 1 < v < 400: M = clamp(fma(M, 0.8, v * 0.2), 10, 120).

A warm-up that is not finished in time teaches nothing, so M cannot grow when it is too small (S7).

### 4.4 Calibration of the lowest power [E "calibration", 0x420210c4, 0x42021148, 0x42020d18]

Finds `opv`, the flow temperature the boiler holds at its lowest power, if it follows ID 14. One that does not is held at the setpoint, about 65, and that is stored (B107). Kept (design decision 27): stored is the setpoint really sent, 65 °C or the lowest of `chMax`, IDs 49 and 57 and `emitterCap`.
It starts with every algorithm, in a warm room and with heating off. A run without a result keeps the earlier `opv`.

**Start:** refused if running, if id14Ignored (spec 02), or if the boiler link is lost for more than 60 000 ms. Ends a "maximum modulation 0" hold (4.5) first, saves maximum modulation and "always send ID 14",
sets them to 0 and on. start = now, reference = flow, stable = not set.

**Each control step**, after the health check of spec 02 and before the algorithm. While calibrating the core is not called; the flow setpoint is 65.0. It passes the limits of spec 01 (`chMax`, IDs 49 and 57), but not `emitterCap` (B109).
Steps 2 and 3 look at `flame` only, so hot water counts (B107); a modulation above 100 counts as above 70 (B108).
1. now - start > 1 200 000, or link lost: end.
2. If flame and now - start > 180 000 and modulation > 70: if `high` is not set, high = now; else if now - high > 60 000: id14Ignored = yes, end. Otherwise high = not set.
3. If now - start > 240 000 and flame: if |flow - reference| < 0.3: if stable is not set, stable = now; else if now - stable > 180 000: if 30 < flow < 90, opv = flow; end.
   Otherwise stable = not set, reference = flow.

**End** (also action `cancel`): the two saved values come back. A change of the settings during calibration writes the maximum modulation again and spoils the run (S8).

### 4.5 "Maximum modulation 0" while pulsing [E, 0x42020d54]

Wanted when pwmId14Zero, algorithm 3, not manual, not calibrating, link present, state 4, ID 14 status S, not id14Ignored. When it becomes wanted: save maximum modulation and "always send ID 14", then 0 and on.
While wanted: flow setpoint = effective CH maximum of spec 01; `emitterCap` is not applied (B109).
While wanted, every control step sets maximum modulation 0 and "always send ID 14" on again; a limit written in between is lost, at the end the values saved at the beginning come back [E]. When no longer wanted: restore.

### 4.6 Hot-water boost and legionella

- **Boost** [E "DHW boost", 0x42020c74]: end = now + minutes * 60 000, at least 1; temperature given. Active while end is set and (signed)(end - now) > 0. While active the hot-water setpoint (ID 56) is that temperature.
  Used with 60 min and 60 degC. The end time is never cleared (S3).
- **Legionella** [C 0x4202c34c]: checked every 60 s, only with a valid clock (year >= 2017): legionellaEn, the boiler has a storage tank (ID 3), weekday = legionellaDay, hour 2, and not yet done on this
  day of the year. Refused with a warning if the boiler does not let the hot-water setpoint be written, or if its upper bound is below 60 degC. The day is stored in either case, as a signed byte (S4).
  The action `legionella` starts the boost at once, without these checks.

### 4.7 Actions: POST `/algo-action` [C 0x42031c20]

`action` = `calibrate`, `cancel`, `reset`, `legionella`. Status 500 with a text (the handler stores 400, but the web server's wrapper sends 500, spec 03c 4.1) if the action is missing or unknown, or if the calibration cannot start. The serial console has the same as `algo calibrate` and `algo cancel`,
plus `algo`, `algo cap`, `algo kpi` for reading.

### 4.8 Diagnostics: `/algo-state` [C 0x4202eb24]

NaN appears as `null` [W V02#44]. Keys in this order:

| Key | Meaning |
|---|---|
| `active` | algorithm 3 selected and not in manual mode |
| `state` | state text, below |
| `roomTemp`, `roomSetpoint` | unfiltered room temperature; the setting |
| `tset` | flow setpoint of the core, degC; 10 = no heat |
| `tsetFF` | value of the curve; null without outside temperature |
| `trim` | room correction in K, P and I part together; 0 in fallback |
| `toutEff`, `toutAtt` | short and long filtered outside temperature |
| `dm` | degree-minutes, K min, -200..50; negative = water was too cold |
| `dutyPct` | pulsing: share of the on phase in %; else null |
| `ffAbsent` | running on the fallback |
| `heatLimited`, `coasting`, `condGuard`, `openWindow`, `reachAssist` | 04, 4.10-4.13, 4.8 |
| `pwmId14Hold` | 4.5 is active |
| `capacityKw`, `minModPct` | from ID 15 |
| `capMap` | `id:letter ` for the 18 IDs, letters P S U Q (spec 02) |
| `hpLikely` | the boiler looks like a heat pump (spec 02) |
| `id14Honored` | not id14Ignored |
| `calibrating`, `dhwBoost` | 4.4, 4.6 |
| `burnerStarts`, `burnerHours` | IDs 116, 120 as received. **Ours:** `null` until the boiler has sent them |
| `kpiStarts24h`, `kpiBurnMin24h`, `kpiMeanBurnSec`, `kpiRmsErrK`, `kpiTretBelowPct` | 04, 4.14: starts, burn minutes (since boot, not 24 h), mean burn, room error, share of burn time with return below 54 degC |
| settings | `optStart maxPreheatMin legionellaEn legionellaDay heatingAlgorithm applType flowAtDesign emitExp trimAuth kpBase minBurnSec minOffSec maxCyclesH dmRelease rampLimit condTarget heatLimitD quickSetback frostProt frostTemp outFilterH bldTimeConstH emitterCap boilerFloor pwmLowLoad adaptCurve` |

The learned values (learnedFlow, steadyFlow, opv, M) are not shown.

**State text**, also written to the log whenever `state` changes [C 0x42037b0c]:

    <source>[+win] | <state> | ff=<tsetFF %.1f> trim=<%.2f> tset=<%.1f> dm=<%.0f>[ HL][ coast][ cond][ reach]

`source` = `fb-pi` if ffAbsent, else `ff+trim`; `+win` = openWindow; `state` = the texts of 04, 2.4; the flags are heatLimited, coasting, condGuard, reachAssist.
Example: `ff+trim | idle | ff=nan trim=0.00 tset=10.0 dm=0` is the start value. It means the core has not run since boot, for example because another algorithm is selected. It does not mean that a curve exists: `ff=nan`.

## 5 Timing

Control step order: room filter, health check (spec 02), calibration step, then calibration / link lost / manual / algorithm, "maximum modulation 0", common path [C 0x420215d0].
Settings pass (every loop): outside source, legionella every 60 s, save every hour.

## 6 Test vectors

`vectors/04-services.json`, made by `tools/re/gen_vectors_04.py` from 3.0.0. Floats and step lists as in 04, section 8. `optimum start`: rows are listed only when something changed.
`preheat` in `04-stages.json` holds single values of lead and M.

Checks: a throwaway implementation from the text of this file reproduces all vectors of optimum start (30 runs, 14 938 calls), preheat, calibration, "maximum modulation 0", boost and learned values.
"input sample" was compared with a model for 3000 random cases. The K06, K07, K26 and capability tables were made for the defect lists and for specs 01 and 02.

## 7 Differences between versions

3.0.1.alpha: same code in all functions of this file except shifted variable positions [C, `funcmatch.py` and comparison of the disassembly]. 2.3.0.beta: none of it exists.

## 8 Defects in the original

| # | Report | What | Verdict | Instead |
|---|---|---|---|---|
| S1 | K06 | Outside value of the boiler quarantined for ever when it moves less than 0.1 K in an hour; exactly 0.0 counts as "no value". Hybrid then goes to the fallback after 4 h | **Proven** (spec 01 8.1, spec 02 D2; here "K06" runs with the source select behind the check). The public log fits: the value was lost in the only hour with a single distinct reading [W V01#91]. The same log shows it coming back by itself once; the code allows that only through a restart before the hourly save or a changed boiler identity, which of the two is unknown [?] | as in specs 01 and 02 |
| S2 | K07 | Sources 2 to 5 deliver 0.0 until their first value. The core takes it as a real value | **Proven** ("K07 outside before the first value"; effect in 04, section 10). A source that is offline at a restart stays at 0.0. An outage without restart keeps the last value for ever, so the report "drops to 0 when the server is offline" is **Refuted** for a running device | NaN until the first real value; NaN again when it expires (limits: spec 01, 8.4); the core then keeps the curve for its own 4 h and changes to the fallback |
| S3 | | Hot-water boost becomes active again 24.9 days after its end, for 24.9 days: 60 degC hot water. Weekly legionella runs hide it, because each sets a new end | **Proven** for the function [E], nothing clears the end time [C, all writers of the variable checked] | spec 01, H21 |
| S4 | | Legionella: the day of the year is kept as a signed byte. From day 128 (9 May) on it never matches, so the boost is started again every minute from 02:00 to 02:59 and ends about 03:59 | **Explained** [C 0x4202c848] | keep the day as a 16-bit number; one start per day |
| S5 | | Editing the curve by hand doubles demandHours. Effect: the gentle ramp of the first 48 h can end early | **Explained**; adding is proven in "learned values" | set instead of add |
| S6 | | `reset` leaves steadyFlow, opv and demandHours in memory, and they are saved again | **Proven** for the memory, **Explained** for the saving | clear all |
| S7 | | Optimum start learns only from warm-ups that finished in time, so a slow house keeps too short a lead | **Explained**, design weakness | copy: a weakness of the design, not a confirmed bug |
| S8 | | Saving any setting during calibration overwrites the maximum modulation 0 | **Explained** [C 0x4202c34c] | while a calibration or "maximum modulation 0" runs, a new limit goes into the saved value that is restored at the end; ID 14 stays 0 |

## 9 Open questions

- [?] S1: how the outside value came back in the public log.
- [?] Whether the control step really runs before the first network value after boot (S2). If a room value is there and the network is not, it does; the time was not measured.
- [?] The help says that a manual curve edit pauses learning. Not found in the code.
