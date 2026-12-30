# 04 Hybrid algorithm (core)

Target P1: bit-identical outputs. Original: firmware 3.0.0. Everything around the core (settings, storage, boot, boiler capability
map, calibration, optimum start, DHW boost, legionella, `/algo-state`, `/algo-action`) is in `04b-hybrid-services.md`. The common
setpoint path (clamping, CH enable, frames) is in spec 01 and 02.

Evidence: a section marked **[E]** was executed in the emulator and, in addition, an independent implementation written from this
description was compared with it, all state bytes after every step (see "Test vectors"). Addresses are for 3.0.0.

## 1 Purpose

Compute the boiler flow setpoint from the outside temperature (feed-forward curve), correct it slowly with the room error (trim) and
let a supervisor ("governor") decide when the burner may run: minimum burn and pause times, starts per hour, degree-minutes, ramp,
pulsing at low load, condensing limit, heating limit, frost protection. Slow learners adjust the curve. Without an outside temperature
a plain PI controller on the room error replaces curve and trim.

### Order of the stages in one call

| # | Stage | Section | Runs |
|---|---|---|---|
| 1 | time step | 4.1 | every call; a call without elapsed time returns the previous result |
| 2 | outside temperature filters | 4.2 | every call with a valid outside value |
| 3 | setpoint change: quick setback, bumpless trim | 4.6 | every call |
| 4 | curve + trim, or fallback PI: gives the **demand** | 4.3-4.5, 4.7 | first call, then when 10 s have passed |
| 5 | open-window detection | 4.8 | every call |
| 6 | governor: gives flow setpoint, CH on/off, state | 4.9-4.12 | every call |
| 7 | learners: nightly curve shift, reach assist | 4.13 | every call; nightly step when the hour becomes 3 |
| 8 | statistics | 4.14 | every call |

## 2 Inputs and outputs

### 2.1 Notation

- All reals are IEEE 754 single precision, rounded to nearest, unless "double" is stated. `NaN` means "not known". `ok(x)` = x is not NaN.
- Every comparison with NaN is false. Write the conditions exactly as given: `not (a <= b)` is not the same as `a > b`.
- `fma(a, b, c)` = a*b + c with **one** rounding. Where the text says `a*b + c` there are two roundings. Evaluation order follows the
  parentheses. Bit-identical results need this: compile with `-ffp-contract=off` and call `fmaf` where `fma` is written.
- `clamp(x, lo, hi)`: if x < lo then lo, else if hi < x then hi, else x.
- Times are unsigned 32-bit milliseconds (`now`), differences are modulo 2^32. A stored time of 0 means "not set"
  (if `now` is exactly 0 when a time is stored, it counts as not set).
- `pow(x, y)`: single-precision fdlibm `powf`: the FreeBSD file `lib/msun/src/e_powf.c` as published today with **one** change: near the end, where `t` is cut
  before the multiplication with `lg2_h`, the mask is 0xfffff000, not 0xffff8000. Compile **without** contraction (no fused operations). Identical to the original on
  300 000 random points in the range used here [E]. The unchanged file differs in the last bit on 4 % of them, glibc on 8 %. Section 8 has vectors.
- Division and square root are correctly rounded.

### 2.2 Configuration

Copied into the algorithm at boot and whenever a setting changes (4.15). "Setting" is the key in storage and in `/config-thermostat-state`.
Ranges are those of the web page [W]; **the server does not check them** [C 0x420314c8], see 04b.

| Name here | Setting | Default | Web range | Unit, meaning |
|---|---|---|---|---|
| `flowAtDesign` | flowAtDesign | 55 | 28-85 | degC, flow at the design outside temperature |
| `outDesign` | constant | -10 | | degC, design outside temperature |
| `emitExp` | emitExp | 1.25 | 1-1.4, step 0.05 | emitter exponent (radiators about 1.3, floor 1.1) |
| `outFilterH` | outFilterH | 2 | 0.5-6 | h, each stage of the short outside filter |
| `bldTimeConstH` | bldTimeConstH | 25 | 5-60 | h, long outside filter |
| `trimAuth` | trimAuth | 8 | 0-15 | K, limit of the trim |
| `kpBase` | kpBase | 2.5 | 1-5, step 0.5 | K flow per K room at gain 1 |
| `trimTi` | constant | 6000 | | s, integral time |
| `trimKd` | constant | 0 | | derivative gain, off |
| `deadband` | constant | 0.3 | | K |
| `fbKp` | pidKp | see 01 | | fallback proportional gain |
| `fbKi` | pidKi | see 01 | | fallback integral gain, 1/s |
| `minBurnSec` | minBurnSec | 180 | 60-900 | s |
| `minOffSec` | minOffSec | 300 | 60-900 | s |
| `maxCyclesH` | maxCyclesH | 6 | 2-12 | starts per hour (8 bit) |
| `dmRelease` | dmRelease | 30 | 0-120 | K min, degree-minutes needed before a restart |
| `rampLimit` | rampLimit | 1.5 | 0.3-3, step 0.1 | K/min |
| `condTarget` | condTarget | 52 | 0-58 | degC return temperature aimed at, 0 = off |
| `heatLimitD` | heatLimitD | 3 | 0-8 | K, no heating when the long outside mean is above setpoint minus this; 0 = off |
| `emitterCap` | emitterCap | 0 | 0-60 | degC, highest flow, 0 = none |
| `boilerFloor` | boilerFloor | 0 | 0-60 | degC, lowest flow while burning, 0 = none |
| `quickSetback` | quickSetback | on | | |
| `frostProt` | frostProt | on | | |
| `frostTemp` | frostTemp | 6 | 2-10 | degC room |
| `frostFlow` | constant | 35 | | degC flow during frost protection |
| `pwmLowLoad` | pwmLowLoad | on | | low-load pulsing |
| `adaptCurve` | adaptCurve | on | | learners |
| `emitBase` | derived | 27 | | 20 if 0 < emitterCap <= 55, else 27 [C 0x4202c34c] |
| `applType` | applType | 0 | 0-3 | 0 condensing gas, 1 non-condensing or oil, 2 heat pump, 3 hybrid heat pump |
| `chMax` | derived | | | effective CH maximum of spec 01 as float |

### 2.3 Input sample (one per call)

| Name | Type | Meaning, and when the caller passes NaN [C 0x42020e28] |
|---|---|---|
| `now` | u32 | milliseconds since boot |
| `room` | float | filtered room temperature of spec 01. The caller skips the whole control step when the raw value is NaN |
| `sp` | float | active room setpoint |
| `out` | float | outside temperature, NaN when there is none |
| `flow` | float | boiler flow temperature (ID 25), NaN unless 0.5 < x < 110 |
| `ret` | float | return temperature (ID 28), NaN unless its capability status is P or S (04b) and 5 < x < 95 |
| `mod` | float | modulation % (ID 17), NaN if above 100 |
| `minMod` | float | minimum modulation % (ID 15 low byte), NaN if the capacity byte is 0. The capacity in kW is passed too but not used |
| `hour` | i8 | local hour 0-23, -1 when the clock is not set |
| `flame`, `chActive`, `dhwActive` | bool | status bits of ID 0 |
| `sensorBad` | bool | always 0 in 3.0.0; behaviour described anyway |
| `enabled` | bool | heating is switched on |
| `hpLikely` | bool | the boiler looks like a heat pump (04b) |
| `lowLoadOk` | bool | the boiler allows on/off control: ID 3 HB bit 4 (master low-off and pump control) is 0 |

`burnCH` = flame and chActive and not dhwActive is used in several stages.

### 2.4 Result

`tset` (degC), `ch` (bool), `state`, plus the values shown in `/algo-state`: `tsetFF`, `trim`, `outEff`, `outAtt`, `dm`, `dutyPct`,
`ffAbsent`, `heatLimited`, `coasting`, `condGuard`, `openWindow`, `reachAssist`.
The caller hands `tset` to the common setpoint path if `ch` is set, otherwise 10.0, the "off" value of that path [C 0x42020e28].
It also writes a log line with the state text (04b) whenever `state` changes.

| `state` | Text | Meaning | Heat requested |
|---|---|---|---|
| 0 | idle | no heat needed | no |
| 1 | demand | normal heating | yes |
| 2 | burn-hold | burner has run less than the minimum burn time | yes |
| 3 | off-lock | pause after a burn that was too short | no |
| 4 | pwm-on | low-load pulsing, on phase | yes |
| 5 | pwm-off | low-load pulsing, off phase | no |
| 6 | frost | frost protection, also when heating is off | yes |
| 7 | defrost | heat pump defrosting: setpoint held | yes |

## 3 State

Initial values are those after construction and the first configuration [E]. Only four of them survive a reboot (04b).

| Group | Variables | Initial |
|---|---|---|
| step | `last` (time of the last call), `lastTrim` (time of the last trim stage) | 0, 0 |
| outside | `f1`, `f2`, `slow`, `outMs`, `outSeen` | NaN, NaN, NaN, 0, no |
| curve | `learnedFlow` (kept over reboots) | NaN = use flowAtDesign |
| trim | `I`, `gain`, `r1`, `r2` | 0, 2.0, 0, 0 |
| fallback | `J` | 30 |
| setpoint | `lastSp`, `spMs` | NaN, 0 |
| demand | `demand`, `wasFallback`, `curveHasRun`, `rateRoom`, `rateMs` | NaN, no, no, NaN, 0 |
| governor | `state`, `burning`, `burnStart`, `burnEnd`, `lastBurn`, `prevBurn` (whole seconds) | 0, no, 0, 0, 0, 0 |
| | `steadyFlow`, `opv` (both kept over reboots), `avgRet` | NaN |
| | `demandHours` (kept), `starts` (u8), `hourStart` | 0, 0, 0 |
| | `dm`, `offStart`, `overStart`, `coasting`, `heatLimited` | 0, 0, 0, no, no |
| | `guard`, `guardMs`, `lastTset` | NaN, 0, NaN |
| | `defrostRef`, `defrostRefMs`, `defrostUntil` | NaN, 0, 0 |
| | `phaseStart`, `ignition`, `ignDelay` (u16 s), `armSince`, `exitSince`, `freeze` | 0, 0, 0, 0, 0, no |
| learner | `sumTrim`, `sumTime` (double), `nightSp`, `nightSpMs`, `lastHour` | 0, 0, NaN, 0, -1 |
| | `winRoom`, `winMs`, `winUntil`, `winStart`, `winCount` (u8) | NaN, 0, 0, NaN, 0 |
| | `reachStart`, `reachRoom`, `reachMs`, `reachRate` | 0, NaN, 0, NaN |
| result | all fields of 2.4 | tset 10, numbers NaN except trim and dm = 0, flags 0, state 0 |

`preheatMinPerK` (30, kept) belongs to optimum start, 04b.

## 4 Behaviour

### 4.0 Exponential filter [E] (0x42035f98)

`ema(v, tau, x, dt)`: if x is NaN nothing happens. If v is NaN, v = x. Otherwise a = dt/tau, limited to at most 1, and
v = fma(a, x - v, v).

### 4.1 Time step [E] (0x420376b0)

1. If `last` = 0: dt = 1. Otherwise dt = float(now - last) / 1000. If dt <= 0: return the previous result, change nothing.
2. dt = min(dt, 10). last = now.

A gap longer than 10 s therefore counts as 10 s in all filters and sums, except in the trim stage (4.7).

### 4.2 Outside temperature [E] (0x42036040, 0x42036078)

Time constants: tauShort = max(outFilterH * 3600, 1), tauLong = max(bldTimeConstH * 3600, 1).

If `out` is not NaN: `ema(f1, tauShort, out, dt)`; then `ema(f2, tauShort, f1, dt)` with the new f1; `ema(slow, tauLong, out, dt)`;
outMs = now; outSeen = yes.

Every call: outEff = fma(f1, 2, -f2) (short filter with its lag compensated), outAtt = slow.

**Outside valid** = outSeen and ok(f1) and now - outMs <= 14 400 000 (4 h). So after the outside value is lost the filters stand still
and the curve is used for four more hours.

### 4.3 Flow curve [E] (0x420360a4)

curve(sp, now) = NaN if outside is not valid or sp is NaN. Otherwise:

1. F = learnedFlow if ok, else flowAtDesign. If F < sp + 5, F = sp + 5.
2. d = sp - outDesign, at least 1.
3. q = (sp - fma(f1, 2, -f2)) / d, clamped to 0..1.2.
4. n = emitExp if emitExp > 0.5, else 1.25 (decided when the configuration is applied).
5. curve = fma(F - sp, pow(q, 1/n), sp).

### 4.4 Trim [E] (0x420361d0, 0x42121bf0)

A = trimAuth. `update(err, c, sp, rate, dt, inhibit)`, c = curve value:

1. err NaN: result clamp(I, -A, A), nothing else changes.
2. g = ((c - sp) * kpBase) / 20, clamped to 1..6; gain = g.
3. P = err * g; if |err| <= deadband, P = P * 0.1.
4. If not inhibit and |err| <= 1.5: k = 2.5 if (I < 0 and err > 0) or (I > 0 and err < 0), else 1 (unwinds faster than it builds up).
   I = fma(dt, ((g / trimTi) * k) * err, I), clamped to -A..A.
5. D = 0. Only if trimKd > 0 and not (|err| <= deadband) and ok(rate): r1 = fma(rate, 0.8, r1 * 0.2); r2 = fma(r1, 0.6, r2 * 0.4);
   D = (-trimKd) * r2. Never runs with the constants of 3.0.0.
6. result = clamp((P + I) + D, -A, A).

`preset(x, err)` (bumpless): e = err, or 0 if NaN. I = clamp(fma(-gain, e, x), -A, A); r1 = r2 = 0.
Applying a configuration: trimTi is replaced by 6000 unless > 100; I is clamped to the new -A..A.

### 4.5 Fallback PI [E] (0x42121c2c, 0x42121c88)

Used while outside is not valid. Kp = fbKp if > 0 else 10. Ki = fbKi if > 0 else 0.003. M = chMax if > 30 else 80. When a configuration
is applied J is clamped to 10..M.

`update(err, dt)`: err NaN gives 10, nothing changes. Otherwise J = clamp(fma(err * Ki, dt, J), 10, M); result = clamp(fma(Kp, err, J), 10, M).
`preset(flow, err)`: nothing if flow is NaN; e = err or 0; J = clamp(fma(-Kp, e, flow), 10, M).

### 4.6 Setpoint change [E] (0x420376b0, 0x42121cc8)

err = sp - room (NaN if either is NaN). Skip this section if sp is NaN.

If ok(lastSp): d = sp - lastSp. If |d| > 0.5:
- spMs = now.
- **Quick setback:** if quickSetback and d <= -1 and err < 0: coasting = yes (4.10 step 5).
- If |d| > 1 and curveHasRun and ok(demand) and curve(sp, now) is ok: trim.preset(demand - curve, err). The flow setpoint therefore does
  not jump; the trim takes up the difference within its limits.

Then lastSp = sp.

`recent` = spMs is set and now - spMs <= 1 799 999 (30 min after a change of more than 0.5 K).

### 4.7 Demand: the 10-second stage [E]

Runs if lastTrim is not set (then dt10 = 10) or if now - lastTrim > 9999 (dt10 = float(now - lastTrim)/1000, **not** limited). lastTrim = now.

1. rate = NaN. If ok(room): if ok(rateRoom) and rateMs is set: el = float(now - rateMs)/1000; if 5 <= el <= 60, rate = (room - rateRoom)/el (K/s).
   Then rateRoom = room, rateMs = now. The lower limit of 5 s never acts, because the stage runs at least 10 s apart; the rate has no effect while trimKd = 0.
2. inhibit = dhwActive or sensorBad or room is NaN or recent or `freeze` (governor, from the previous call).
3. Outside valid:
   - c = curve(sp, now); tsetFF = c.
   - If wasFallback and curveHasRun and ok(demand) and ok(c): trim.preset(demand - c, err).
   - curveHasRun = yes. trim = trim.update(err, c, sp, rate, dt10, inhibit). demand = trim + c, or NaN if c is NaN.
4. Outside not valid:
   - tsetFF = NaN. If not wasFallback and ok(demand): fallback.preset(demand, err).
   - If not inhibit **or** ok(err): demand = fallback.update(err, dt10); else demand = NaN. trim = 0.
     (Because of the "or", inhibit has no effect whenever room and setpoint are known: defect H6.)
5. wasFallback = not outside valid.

Every call: ffAbsent = not outside valid.

### 4.8 Open window [E] (0x42037334)

Every call, only if ok(room):

1. If winRoom is NaN, or winMs is not set, or el = float(now - winMs)/1000 > 120: winRoom = room, winMs = now, winCount = 0. Done.
2. If room = winRoom or el < 5: nothing. (So the slope is measured between changes of the value.)
3. r = (room - winRoom)/el.
   - r < -0.000667 K/s (2.4 K/h): if enabled and chActive: when winCount = 0, winStart = winRoom; winCount + 1; if winCount >= 3 and
     winStart - room >= 0.1: winUntil = now + 1 800 000. If not (enabled and chActive): winCount = 0.
   - otherwise winCount = 0, and if r >= 0 also winUntil = 0 (a rising room ends the window state at once).
   - winRoom = room, winMs = now.

openWindow = winUntil is set and (signed)(winUntil - now) > 0. While it is set the governor gets demand = NaN, which means "no heat" (4.10),
but frost protection still works.

### 4.9 Burn tracker [E] (0x42036428)

First part of the governor, runs on every call, also when heating is off. `D` = the demand passed to the governor.

1. If hourStart is not set or now - hourStart > 3 599 999: hourStart = now, starts = 0.
2. burnCH and not `burning` (start): burnStart = now, starts + 1, dm = 0.
3. burnCH and `burning`, now - burnStart > 120 000 and |D - lastTset| < 2:
   - ema(steadyFlow, 600 s, flow, dt).
   - If mod, flow, minMod are ok and minMod + 5 < mod and mod < 95: x = fma(flow, 1 - mod/100, -3); if 30 < x < 90: ema(opv, 1200 s, x, dt).
4. burnCH: ema(avgRet, 300 s, ret, dt).
5. Not burnCH and `burning` (end): prevBurn = lastBurn, burnEnd = now, lastBurn = (now - burnStart)/1000 in whole seconds.
6. burning = burnCH.

`opv` estimates the boiler's flow temperature at minimum output (04b, calibration).

### 4.10 Governor [E] (0x420366a4)

Result defaults: tset 10, ch off, state 0, dutyPct NaN, flags off, dm as stored. Steps in this order:

1. **Burn tracker** (4.9).
2. **Frost protection**, if frostProt and ok(room): enters when room < frostTemp, leaves when room > frostTemp + 1 (state becomes 0 and the
   remaining steps run). While active: tset = lastTset = frostFlow, ch on, state 6, freeze = yes, result flags off, **return**. Works with heating switched off.
   No limit of steps 9-11 applies to it.
3. **Not enabled:** state 0, coasting off, lastTset = NaN, freeze off, result flags off, **return**. dm, timers, `heatLimited` and learned values are kept.
4. **Degree-minutes**, if not burnCH, ok(flow), ok(D) and D > 10: dm = clamp(((flow - D) * dt)/60 + dm, -200, 50).
   Negative means the water has been colder than wanted.
5. **Heating limit**, if ok(sp), ok(outAtt) and heatLimitD > 0.01: x = sp - heatLimitD. If off: on when x < outAtt. If on: off when
   outAtt < x - 1. Then, if err > 1: off. If one of the three conditions fails: off.
   **Coasting** ends when err is NaN or err >= -0.1.
6. `want` = ok(sp) and ok(D) and sp + 3 < D and not heatLimited and not coasting.
   `over`: if err <= -0.5: overStart = now if not set; over = now - overStart > 599 999 (room 0.5 K too warm for 10 min). Otherwise
   overStart = 0, over = no. (overStart still 0 because now = 0: over = no.)
7. **Defrost** (applType 2 only, and ok(flow)): if defrostRef is NaN or now - defrostRefMs > 180 000: defrostRef = flow, defrostRefMs = now.
   If state = 1 and burnCH and defrostRef - flow > 5: defrostUntil = now + 900 000.
   `defrosting` = defrostUntil is set and (signed)(defrostUntil - now) > 0 (evaluated for every applType).
8. **State change**, at most one per call, from the state left by step 2 (when frost protection has just ended that is 0, so 6 can become 1 in the
   same call); `go` = want and not over:

| From | Conditions in this order | To |
|---|---|---|
| 0 | want and (err is NaN or err >= -0.1) | 1 |
| 1, 2 | not go | 0 |
| | defrosting | 7 |
| | burnCH: now - burnStart < minBurnSec * 1000 | 2, otherwise 1 |
| | no burnCH: lastBurn not 0, lastBurn < minBurnSec, burnEnd set, now - burnEnd <= 1999 | 3, offStart = now |
| | no burnCH: low-load test passed (4.11) | 4 |
| | otherwise | unchanged (state 2 stays 2) |
| 3 | not go | 0 |
| | now - offStart >= minOffSec * 1000 **and** dm <= -dmRelease | 1 |
| 4, 5 | not go | 0 |
| | steadyFlow is NaN, or not lowLoadOk, or steadyFlow <= emitBase + 2 | 1 |
| | load above 0.9 for 10 min; phase changes | 4.11 |
| 6 | (only when room became NaN or frostProt was switched off during frost protection) | 0 |
| 7 | not defrosting (`go` is not looked at) | 1 |

9. **Target** t for the new state:
   - 1: D.
   - 2: D if flow is NaN, else min(D, flow + a) taken as: x = flow + a; if D < x then t = x else t = D. (So t is the **larger** of the two:
     the setpoint is kept above the water temperature so the burner does not cut out.) a = 5 if both lastBurn and prevBurn are 1..59 s, else 2.
   - 4: x = opv if ok, else steadyFlow if ok, else D. t = the larger of D + 2 and x.
   - 7: lastTset if ok, else D.
   - 0, 3, 5: off, t = 10.
10. **Limits**, in this order:
    - Condensing guard (4.12), only when on.
    - boilerFloor > 0, on, burnCH and t < boilerFloor: t = boilerFloor.
    - emitterCap > 0 and emitterCap < t: t = emitterCap.
    - chMax < t: t = chMax.
11. If off: lastTset = NaN. If on: demandHours = dt/3600 + demandHours, then the **ramp**, skipped in states 2 and 7, and in state 4 unless
    applType = 2:
    - If lastTset is NaN: lastTset = min(flow, t) if ok(flow) and flow > 20, else t.
    - R = rampLimit. If demandHours < 48, or hpLikely with applType 0: R is limited to at most 1 K/min.
    - If err > 2 and applType is not 2 and demandHours >= 48: no ramp.
    - Otherwise s = (R * dt)/60, x = t - lastTset, x = clamp(x, s * -3, s), t = lastTset + x. (Falls three times as fast as it rises.)
    - In every call that requests heat, lastTset = t at the end, also when the ramp was skipped (states 2, 4 and 7, or err > 2) [E].
12. freeze = state is 3 or 7. tset = t if on (10 if off). ch = on and t > 10. dutyPct is only set in states 4 and 5 (4.11).

### 4.11 Low-load pulsing [E] (0x420366a4, 0x4203659c)

When less heat is needed than the boiler can give without cycling, it is pulsed: on with a high setpoint, off for a while.

**Entry test**, from state 1 or 2 without burnCH, if pwmLowLoad, lowLoadOk, ok(steadyFlow), steadyFlow > emitBase + 5, ok(D):
q = (D - emitBase)/(steadyFlow - emitBase). If q < 0 or min(q, 1) < 0.85: if armSince is not set, armSince = now; else if
now - armSince > 300 000: state 4, phaseStart = now, ignition = 0, ignDelay = 0, armSince = 0. Otherwise (q high) armSince = 0.
If one of the conditions before the test fails, armSince is left as it is. It is also left alone while the burner burns, so the 5 minutes
run on from the first moment without flame at low load.

**In state 4 or 5** after the exits of the table: duty = q limited to 0..1, dutyPct = duty * 100.
If duty > 0.9: if exitSince is not set, exitSince = now; else if now - exitSince > 600 000: state 1, exitSince = 0, done. If duty <= 0.9: exitSince = 0.

**Times** (floats, at the end cut to whole seconds): b = max(minBurnSec, 180); n = maxCyclesH, or 6 if 0; T = 3600/n; r = b/T.

| Case | on | off |
|---|---|---|
| duty < r | b | x = b/max(duty, 0.02) - b; T - b if x < T - b, else at most 2T |
| duty <= 1 - r | T * duty | T * (1 - duty) |
| otherwise | x = b/max(1 - duty, 0.02) - b; T - b if x < T - b, else at most 2T | b |

el = (now - phaseStart)/1000 in whole seconds.
- State 4: if burnCH and ignition is not set, ignition = now. ign = (ignition - phaseStart)/1000 if set, else el. w = min(on, ign).
  When el >= on + w: ignDelay = w (16 bit), ignition = 0, state 5, phaseStart = now. The time until the burner lights is added to the on
  phase, at most once its length.
- State 5: wait = off - ignDelay if ignDelay + 30 < off, else 30. When el >= wait and starts < maxCyclesH: state 4, phaseStart = now,
  ignition = 0. With maxCyclesH = 0 it never leaves this way.

While in state 4 the controller may also send "maximum modulation 0" (setting pwmId14Zero, 04b).

### 4.12 Condensing guard [E]

Only if applType = 0, condTarget > 0, ok(avgRet), ok(D) and the state requests heat:

- If ok(err), condTarget < avgRet and |err| < 0.3: if guard is NaN, guard = D. If now - guardMs > 299 999: guardMs = now, guard = guard - 0.5.
  If guard < D - 8, guard = D - 8.
- Else if ok(guard): if avgRet < condTarget - 1 and now - guardMs > 299 999: guardMs = now, guard = guard + 0.5, and if then D <= guard, guard = NaN.
  Between these steps the guard stays, even if D is below it [E].
- Then, if ok(guard) and guard < t: t = guard and the flag condGuard is set.

The guard keeps its value while the conditions of the first line fail.

### 4.13 Learners [E]

**Limits** of the learned flow: 30..60 (applType 2); else 28..emitterCap if emitterCap > 0; else 35..85.

**Night sum** (0x420370b4), every call. If ok(sp): if |sp - nightSp| > 0.3, nightSpMs = now; nightSp = sp. Then, only if adaptCurve, hour known
and not 7..21, ch on, state 1 or 2, nightSpMs not set or now - nightSpMs > 10 799 999 (3 h), |err| <= 1:
sumTrim += double(trim) * double(dt), sumTime += double(dt). `trim` is 0 in fallback and is summed as such.

**Nightly step** (0x4203719c), once when hour = 3 and lastHour was not 3: a = float(sumTrim/sumTime) if adaptCurve and sumTime >= 3600,
else nothing. Both sums are always cleared. base = learnedFlow or flowAtDesign. If a > 0.7: learnedFlow = clamp(base + 1, limits).
If a < -0.7: learnedFlow = clamp(base - 1, limits). Then lastHour = hour (only if the hour is known).

**Reach assist** (0x42037444), every call: raises the curve when the trim is at its limit and the room still does not warm up.
1. Room slope: if ok(room): if reachRoom is NaN or reachMs not set: reachRoom = room, reachMs = now. Else e = now - reachMs: if e > 600 000: new
   reference and reachRate = NaN; else if e > 299 999: reachRate = (room - reachRoom)/(float(e)/60000) (K/min), new reference.
2. reachAssist = no. Needs all of: adaptCurve; err >= 1.2 (>= 0.8 once reachStart is set); trim >= trimAuth - 0.2; state 1 or 2; not (dhwActive,
   sensorBad, room NaN, openWindow or recent). If one fails: reachStart = 0, done.
3. If reachStart is not set, reachStart = now. If reachRate is NaN, or now - reachStart <= 1 199 999 (20 min), or not (reachRate <= 0.04): done.
4. reachAssist = yes. x = clamp((dt * 0.1)/60 + base, limits). If base < x: learnedFlow = x. (0.1 K per minute.)

**Ours** (B139, design decision 41): the assist does not write to the learned flow; only the nightly step learns.
- E is an addition in K, starts at 0, is not stored. Curve (4.3): F = base + E; with E > 0 at most the upper limit of the learned flow. base = learnedFlow or flowAtDesign as before.
- Rises under steps 1 to 3 above, but step 2 also allows states 4 and 5 (decision 56). Step 4: x = clamp(base + E + 0.1 K/min * dt, limits); if E < x - base: E = x - base.
- Falls by 0.1 K/min in every call with err < 0.3, also while nothing is requested. Between 0.3 and the start condition it holds.
- E = 0 when `adaptCurve` is off, heating is disabled, Hybrid does not decide in this pass, the curve was edited by hand, or the learned values are reset.
- `reachAssist` ("Catch-up boost") is on only in step 4.
- The limits act at once, as in the original: after `emitterCap` or `applType` was changed the nightly step may move the learned flow by more than 1 K.

### 4.14 Statistics [E] (0x42036f44)

Only shown, never used for control. 24 counters of starts and 24 of burn minutes (u16, wrap), index `bin`.
- Start of burnCH: starts[bin] + 1, start time kept. While burnCH: carry = dt + carry; for each full 60 s: minutes[bin] + 1, carry - 60; and if
  ok(ret): ema(below54, 60 s, 100 if ret < 54 else 0, dt).
- End of burnCH: ema(meanBurn, 60, float(now - start)/1000, 1), i.e. an average with weight 1/60 per burn; the first burn sets it.
- If ok(err): e2 = err * err; first value sets `mse`; then a = min(dt/3600, 1), mse = fma(a, e2 - mse, mse).

`bin` is never changed in 3.0.0 (no writer found [C]; 30 emulated hours all land in counter 0 [E]), so "24 h" values count since boot: defect H7. Shown values: sums over the
24 counters, limited to 65535; square root of mse.

### 4.15 New configuration while running [E] (0x420375bc)

Replaces all parameters and derived values (tau, exponent, Ti, Kp, Ki, limits) and clamps `I` and `J`. Nothing else is touched: state, timers, filters
and learnedFlow stay.

## 5 Special situations

What follows from section 4, for reading and for tests. Names in quotes are sequences in the vector files.

| Situation | What happens |
|---|---|
| Outside temperature missing from the start | fallback PI at once: `fb-pi`, tsetFF NaN, trim 0. Governor, window, frost protection work as usual; no heating limit (outAtt is NaN) [E] |
| Outside lost while running | the filters stand still, the curve goes on for 4 h, then the fallback takes over without a jump. When the value returns the curve takes over in the next 10 s stage, trim preset to the difference within +-trimAuth [E] "K06 outside lost" |
| Outside source frozen (network sources) | not noticed here: the caller keeps passing the last value for ever [C 0x4202bfd4], see 04b |
| Room value missing (NaN passed) | err NaN: the P part drops out, the integral stands still, so demand = curve + I and heating goes on; without outside temperature too: demand NaN, state 0. Window and frost protection stand still. In the device the control step is skipped before it comes to that (spec 01) [E] "sensors lost" |
| Setpoint NaN | curve and demand NaN: state 0 [E] |
| Flow NaN | dm stands still, no steady-flow learning, burn-hold uses D; an off-lock then cannot end by itself [E] |
| Hot water | burnCH is false, so for the burn tracker the burn has ended: state 1 or 2 stays or becomes 3 (H1). Trim integration is held. dm goes on with the hot-water temperature. Pulse phases go on. `tset` and `ch` stay as they are; the hot-water request itself is made elsewhere (spec 01, 02) [E] |
| Heating switched off | state 0 at once, from any state except frost; coasting and lastTset cleared; dm kept. **Trim, filters, window, learners and statistics go on** (H5) [E] |
| Heating switched on | idle -> demand in the first call with err >= -0.1; the ramp starts from the water temperature. No minimum off time is applied [E] "heating off and on" |
| Setpoint changed | 0.5 K or less: nothing special. More: no integration for 30 min. More than 1 K: trim preset (H4). Down by 1 K or more with the room above it: coasting [E] |
| Idle -> demand | the only conditions are the row "0" in 4.10: demand above setpoint + 3 K, no heating limit, not coasting, err >= -0.1. `dm`, minOffSec and maxCyclesH play **no** role here [E] "K20 variant: idle with dm at +50" |
| maxCyclesH | limits only the pulsing (4.11). Normal burns are counted, not limited [E] |
| Reboot | everything starts as in section 3; kept are learnedFlow, steadyFlow, opv, demandHours (saved hourly, 04b) and the trim integral (spec 01, 4.12). An off-lock or an open-window state ends with a reboot [E] |
| Clock not set | hour = -1: no night sum, no nightly step; all else works [E] |
| Millisecond counter wraps | time differences go on correctly. If a time is stored while the counter is exactly 0 it counts as "not set" for that moment [E] "clock wrap". Old end times: H8 |

**Names.** *Pulsing* is `pwm-on` / `pwm-off`. *Setback* has no state of its own: it is `idle` with the flag `coast`. *Open window* is `idle` with `+win`.

**Priority in the governor**, highest first: frost protection, heating off, open window (demand NaN), heating limit / coasting / "room 0.5 K too warm for 10 min",
defrost, minimum burn time, off-lock, pulsing, normal. The room being too warm ends a burn also inside the minimum burn time (row "1, 2").

## 6 Timing

- The caller runs the algorithm once per control step: when 1000 ms have passed since the last one, and at once when the setpoint has changed by 0.1 K or more (spec 01) [C 0x420215d0].
  Not called: during calibration (04b), in manual mode, while the boiler link is lost for more than 60 s, with another algorithm selected.
- Called with `enabled` = 0 while heating is off.
- Gaps: a call after a long gap counts as 10 s in filters, dm, ramp and hours, but with full length in the 10-second stage (4.7) and in all timers.
- The trim stage runs when more than 9999 ms have passed, so with 1000 ms steps every 10 s.

## 7 Constants

All in section 4 next to their use. Those that a user might look for: outside hold 4 h; setpoint-change pause 30 min; window 2.4 K/h, 3 drops, 0.1 K, 30 min; heating
limit hysteresis 1 K; dm -200..+50; first 48 heating hours ramp at most 1 K/min; no ramp above 2 K error; pulsing below 85 % load for 5 min, ends above 90 %
for 10 min; frost flow 35 degC, hysteresis 1 K; defrost 15 min; nightly step 1 K at 03:00; reach assist 0.1 K/min after 20 min.

## 8 Test vectors

Made by `tools/re/gen_vectors_04.py` from the original 3.0.0 machine code. Floats are strings `"hex bits=value"`; the bits count, NaN is `7fc00000`.

| File | Content |
|---|---|
| `vectors/04-stages.json` | single stages: `pow`, `ema`, `curve` (first three rows: the vendor's published example, 60 / 44 / 36 degC [W V12]), `trim update`, `trim preset`, `fallback`, `pulse times`, `preheat`. `fields` names the columns |
| `vectors/04-sequences-normal.json` | 16 sequences of ordinary operation: cold start, 26 h winter day, pulsing, condensing guard, limits, heating limit, setback, frost, lost sensors, reach assist, heat pump, clock wrap, irregular steps |
| `vectors/04-sequences-faults.json` | 24 sequences: every fault of section 10 with a control run beside it |
| `vectors/04-sequences-random.json` | 60 random configurations with jumping inputs |
| `vectors/04-services.json` | for 04b |

**Replaying a sequence.** Create a new object, apply `config` (names of 2.2; missing ones have the defaults of 2.2, and here fbKp = 30, fbKi = 0.01, chMax = 80,
emitBase = 27), then, if `restore` is given, set those six values as at boot (04b). now = `start`, no call yet. Then for each entry of `steps`:
- `{"config": ...}`: change these settings and apply the configuration (4.15). No call.
- otherwise repeat `n` times (default 1): now = now + `ms` (modulo 2^32), change the inputs in `in`, call, compare all fields of `out`. Fields not listed must be **unchanged**.
- `inner`: internal values after that call, listed only when changed since the last listing (checked every `inner_every` calls). `end`: internal values at the end. Useful to find an error,
  not required for parity. Names as in section 3; `below54`, `mse`, `meanBurn` are in 4.14.

**Checks done**
1. An implementation in C written during the analysis: 21.6 million steps of long runs and 6.2 million single steps from random states, all 760 state bytes equal to the original after each step.
2. A second, throwaway implementation (Python) written from the text of this file only: all 100 sequences, 157 285 steps, every result field identical; all rows of the stage vectors
   identical (`preheat` belongs to 04b). The first run showed one error in the text (the mask in `pow`), corrected above.
3. The proposals H1, H3 and H4 of section 10 were built into that second implementation and run on the same sequences.

## 9 Differences between versions

- 2.3.0.beta and older: no Hybrid at all [C]. No image between it and 3.0.0 is available.
- **3.0.1.alpha: the core is the same code**, constants included; around it only the positions of variables moved [C, `tools/re/funcmatch.py`]. All 100 sequences replayed on the
  3.0.1.alpha code give identical results [E]. So none of the faults below is fixed there, although a fix for H1 was announced for a later alpha [W V01#83].
- Vendor text against code: the help says the ramp is "halved" in the first 48 h; the code limits it to 1 K/min [E]. The help says a manual change of the curve pauses learning; no such pause
  was found, only the learned value is cleared (04b) [C]. The article of 2026-11-22 [V12] agrees with the code in all defaults and ranges.

## 10 Defects in the original

Verdicts as in decision 0003. "Instead" is decided (decision 0003 and `docs/design-decisions.md`); outside the described case the behaviour stays identical.
Sequence names refer to `04-sequences-faults.json`. K20, K21, K22, K26, K06 and K07 were run beside a control in which the claimed cause is missing. H1, H3 and H4 proposals were
tried in our own implementation, the others were not.

### Reported faults

| Report | Verdict | Short |
|---|---|---|
| K20 off-lock after hot water | **Proven** | H1. The vendor's explanation is right in every step, with one addition |
| K20 variant: idle blocked by dm = +50 (V01#83, 2026-12-26) | **Refuted** | dm is not looked at in idle; with the numbers of the report the code starts heating within a minute |
| K21 open window detected without a window | **Proven** | H2 |
| K21 "never clears" | **Refuted** as a latch, **Proven** for one case | H2. It ends after 30 min unless fast drops go on while the boiler reports CH active |
| K22 trim winds up while no heat is needed | **Proven** | H3 |
| K22 setpoint increase swallowed | **Proven** | two causes: H3 and H4 |
| K22 "CH off for 11 h, caused by the trim" (V01#78, 2026-12-11) | cause **Refuted** as described | with the reported inputs the code requests heat at once and the trim rises, quick setback on or off. The reporter's own capture before the reboot shows `off-lock`, dm = 50, so H1 is likely, not proven |
| K26 integral changes while heating is off | **Proven** for Hybrid, **Refuted** for PID | H5. In PID mode with heating off the PID is not called. PID mode with heating on and the room too warm: spec 01 |
| K06 Hybrid side: fallback asks for the CH maximum at 0.2 K error | **Proven** | that is a plain PI at work; the fault is the lost outside value (04b, S1), made worse by H6 |
| K07 Hybrid side: filters start at 0 | **Refuted** for Hybrid, **Proven** for the caller | the filters start with the first value they get; the sources deliver 0.0 before they have one (04b, S2) |
| K07 "24 to 36 h too hot" | **Refuted** for the curve | curve error 13 K at once, 4 K after 1 h, none after 2 h, then up to 2 K too **low** until 8 h. Only the heating limit is wrong for days (time constant 25 h) |
| K87 "24 h" values | **Proven** | H7 |

### H1 Off-lock after an interrupted burn (K20)

Step by step, each checked by a run:
1. Hot water makes burnCH false, so the burn "ends". If it lasted less than minBurnSec (1 s to minBurnSec - 1; exactly 180 s is not short): state 3, CH off, 10 degC.
   Same without any flame loss. Hot water after the minimum burn time, or in a pause: no lock ("control" sequences).
2. dm counts on during hot water and afterwards: 65 degC water against 39 degC demand gives +50 in 116 s.
3. Exit needs minOffSec **and** dm <= -dmRelease. With water falling from 60 to 25 degC in 2 h that took 95 min; with water that stays at 60 degC it had not ended after 48 h.
   There is no maximum. The trim is frozen meanwhile. A higher setpoint does not help (tested +0.5 and +3 K).
4. Other exits: heating off and on, reboot, or "not go" (room 0.5 K too warm for 10 min, heating limit, setpoint 5 K down for a moment). Then state 0, and heating can start in the next call although dm is still +50.
   The reported release at 63 degC water and dm 50 fits this: demand 35.0 - 9.98 = 25.0 against setpoint 22 + 3, exactly the limit for "not go".

Addition: **any** short burn does it, also a burner that goes out by itself. With water that cools the lock then works as intended (590 s in the test).
Lowering dmRelease helps little (0 instead of 30: 5421 instead of 5715 s), because dm starts at +50.

**Instead:** (a) a burn that ends while hot water is active does not lead to state 3 and does not change lastBurn, prevBurn, burnEnd;
(b) at the end of step 8: if the state is 2 and burnCH is false, it becomes 1. Needed with (a): otherwise burn-hold goes on during hot water and its target "water + 2 K" follows the hot tank water
(the trial requested 62 degC); (c) dm stands still during hot water; (d) state 3 also ends when now - offStart >= `LOCK_MAX_FACTOR` (3) * minOffSec (900 s by default), whatever dm is.
Tried [own implementation]: demand again in the same second, 40 instead of 10 degC after the draw. The lock after a burner that goes out by itself is unchanged (590 s).
Parity: identical without hot water and with locks shorter than `LOCK_MAX_FACTOR` * minOffSec; during hot water the shown dm differs.

### H2 Open window (K21)

Trigger, hold and exit: 4.8. Through the original room filter (setting 0.00833) a **single** step of the room value of -0.19 K is enough, -0.18 K is not. -0.2 K is detected 85 s after the step, -1 K after 15 s.
0.1 K steps trigger when they come every 60 s, not every 120 s. Any switch to a colder sensor therefore counts as a window.
It is also only looked for while the boiler reports CH active.

Exit: a rise of the filtered room value, or 30 min after the last fast drop. Setpoint changes and heating off/on do nothing. The reports of "more than an hour" need further fast drops within 30 min while CH active is still
reported: steps of -0.2 K every 15 min with a boiler that keeps that bit set never end ("boiler keeps the CH bit"); if the bit follows the request, the state ends after 30 min and comes back with the next step.
Whether that happened in the reports is not known [?].

**Instead:** (a) step 3 of 4.8 needs winStart - room >= `WINDOW_MIN_DROP` (0.5 K) instead of 0.1; (b) after a change of the room source, F01 included: winRoom = NaN, winCount = 0, winUntil = 0, no detection for `WINDOW_PAUSE` (5 min).
Computed with the filter of 0.00833: a single step is ignored up to -0.58 K and detected from -0.6 K on; a room that falls by 5 K/h is found after 512 instead of 202 s, by 10 K/h after 299 instead of 124 s. 0.3 K would ignore steps up to
-0.3 K (362 and 219 s). 0.5 K, because many sensors and senders move in steps of 0.5 K, and with a value every 15 min a room that cools by 2 K/h looks like steps of 0.5 K; 0.3 K would take both for a window [model of 4.8]. winUntil = 0, because only a rise at the sensor that saw the drop would end the pause (decision 56). Apart from that hold and exit stay as in the original: the case "never ends" needed steps of -0.2 K, which no longer count. Parity: identical as long as no drop of less than 0.5 K triggers.

### H3 Trim winds up while no heat is requested (K22)

Inhibit (4.7) covers hot water, lost sensors, 30 min after a setpoint change, off-lock and defrost, but not idle, coasting, heating limit, open window or heating off. In "K22 night setback" the room is 0.1 to 1.6 K too warm
for 8 h, nothing is requested, and the trim falls to -8.7 K. The setpoint rise in the morning then gives 29.3 instead of 37.9 degC, and recovers with only 0.7 K per hour.

**Instead:** in state 0 (and 6) the integral may rise, and fall only down to 0 (one below 0 stays where it is), (a) after the target was lowered by more than 0.5 K, until err >= 0 once or the target is raised; also from every start until err >= 0 once (the note is not stored); (b) while the open window or the heating limit holds the demand back. It may rise so that a cold room can still raise the demand above "setpoint + 3" and start heating. In all other cases it moves as in the original, which so lowers a curve that is too high. With heating off it stands still. Tried without any fall: 38.9 instead of 29.3 degC the next morning. Why it falls to 0: decision 56. Parity: identical as long as
state 0 does not occur with a room that is too warm.

### H4 A setpoint rise of more than 1 K is cancelled by the trim preset (K22)

4.6 sets I so that the demand stays the same after the change. After a rise the curve and the P part grow, so I is driven down, to -trimAuth if necessary, and as integration stops above 1.5 K error it **stays** there.
Rise from 17 to 21 degC, cold house, 0 degC outside: one step gives 50.3 degC for hours; the same rise in steps of 0.9 K (no preset) gives 54.4 after 1 h and 67.6 after 4 h, because the trim is at its
limit and the reach assist raises the curve. In a simple house model:
18.9 against 21.4 degC room temperature after 10 h. A change of exactly 1 K is not affected.

**Instead:** no preset on a rise; I keeps its value. That is exactly what the original does for the same rise in small steps, and the ramp limit already prevents a jump. Falls keep the preset.
Tried: 21.3 degC after 10 h in the same house model. Parity: identical without a rise of more than 1 K.

### H5 Integral moves while heating is off (K26)

The caller goes on calling Hybrid with enabled = 0, and 4.7 does not look at it. 4 h with the room 1 K too warm: trim -6.0 K, the same with heating on and off ("K26 ..." in 04-services.json). In PID mode with heating off the PID state is not touched.
**Instead:** see H3.

### H6 Fallback PI ignores the inhibit

The condition "not inhibit or err known" is always true when it matters, so J goes on during hot water, off-lock and after setpoint changes. "K06 outside lost, hot water active all the time" gives the same rise to 50 degC as without hot water [E].
**Instead:** with inhibit, J stands still and the result is Kp * err + J. The unlimited 0.01 per K and s stays, as in PID mode.

### H7 Statistics

`bin` never advances, so the values count since boot. A burn interrupted by hot water counts as two starts. **Instead:** next counter every hour, cleared when entered; show the sum of 24. Burns interrupted by hot water count once.

### H8 End times that come back after 24.9 days

"Active" is tested as (signed)(until - now) > 0, and `until` is not cleared at the end. 2^31 ms after the end the test is true again, for another 24.9 days.
- **Defrost** (applType 2): **Proven**. One defrost at the start; on day 24.9 the state returned, and lasted until day 49.7. In state 7 the room is not looked at: heat is requested at a room 2 K too warm.
  ("defrost state returns after 24.9 days")
- **Hot-water boost**: 04b, S3.
- **Open window**: same code, but any rise of the room value clears it, so it can only happen if the room value never rises in 24 days. No practical effect.

**Instead:** in every control pass, whichever algorithm decides and also with heating off, an end time that has passed is cleared (defrost, window; boost: spec 01, H21).
Clearing it where it is tested is not enough: the governor returns before that test while heating is off, and is not called at all in another algorithm.

### H9 Smaller ones, found in the code

| What | Verdict | Instead |
|---|---|---|
| State 2 stays without a flame when the burn ends in the very step in which it completes minBurnSec, until the next burn or "not go". The target then stays at "water + 2 K", which is too high if the water was heated for hot water | Proven | H1 (b) |
| Pulse phases go on during hot water, an on phase can pass unused | Proven | copy: not in the bug list, comfort only |
| Frost protection sets 35 degC without looking at emitterCap and chMax; the common path still limits to the CH maximum (spec 01) | Proven | copy: the page's range for emitterCap begins at 35, and below it frozen pipes are worse than water of 35 degC (`../docs/design-decisions.md`, no. 77) |
| The heating limit goes on with the long mean of an outside value that was lost: step 5 of 4.10 only asks whether outAtt is NaN. 20 degC outside, value lost, then cold: the room stays 0.8 to 1 K below the setpoint until a value or a restart comes | Proven (B186) | for the limit outAtt is NaN while "outside valid" (4.2) is no. The first value after a gap of more than 4 h goes into `slow` with dt = the gap, so that the limit follows the weather of now; f1 and f2 as before |
| "Outside valid" is true again for 4 h, 49.7 days after the last value, when the millisecond counter has started anew | Proven (B187) | once lost, it stays lost until the next value, also while another algorithm heats |
| hpLikely is also set for gas boilers whose heating maximum (`ch_upper`, ID 49; spec 02) is 60 degC or less, or with the cooling bit; effect: ramp at most 1 K/min | Proven | copy: it acts only with applType 0 and then limits the ramp to 1 instead of 1.5 K/min, hardly noticeable. A heat pump cannot be told from such a boiler, and without this rule it would lose its gentle ramp |
| CH min of 10 or more turns the "off" value 10 into a real setpoint in the common path (as K05) | Explained [C 0x42120d2c, spec 01] | Hybrid's 10 stays off (01, K05) |

## 11 Open questions

- [?] Which of the two conditions kept the open-window state active in the reports (H2).
- [?] Behaviour of the first seconds after boot: we assume that the control step runs before the first network value arrives (04b, S2). The order is plausible, not measured.
- [?] How the trim reached -19 K in the 11 h report (V01#78). It cannot integrate that fast. Passing through a very low setpoint (7 degC for a minute) gives -19.9 through the preset (H4); whether that
  happened is unknown.
- [?] What `sensorBad` was meant for: the caller always passes 0.
- [?] Effects on a real boiler (does it keep the CH bit set, how fast does its water cool) cannot be shown here.
