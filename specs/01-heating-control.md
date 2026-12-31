# 01 Heating control

Firmware 3.0.0. Evidence tags as in `specs/README.md`. [E] = run in the emulator, see `specs/vectors/01-*.json`; [C] = read in the machine
code, with the address. State variables have the same names as in spec 02. Section 8 has the defects, the verdicts on reported faults and what we
do instead; section 10 what is not known. Elsewhere: OpenTherm exchange spec 02, storage and checking of settings spec 03, Hybrid spec 04, sensor
drivers spec 05b.

## 1. Purpose

Turns the room temperature, the outside temperature and the settings into the flow setpoint (ID 1), the CH, DHW and cooling requests (ID 0),
the DHW setpoint (ID 56) and the cooling level (ID 7). Two parts run in two tasks and share plain variables without a lock [C 0x4202c34c, 0x4202bd18]:

- the **settings pass**, in the main loop: polls the sensors, chooses room and outside temperature, translates mode and settings (4.1, 4.2, 4.4);
- the **control pass**, in the OpenTherm task, once a second: filter, algorithm, limits, cooling (4.3, 4.5 to 4.10).

## 2. Inputs and outputs

| In | From |
|---|---|
| settings of section 6; room setpoint already chosen by schedule, hold and buttons | spec 03 |
| built-in, external and BLE sensor; value pushed over MQTT or REST | specs 05b, 02, 03 |
| boiler answers 3, 6, 9, 27, 48, 49, 57, 100 | spec 02 |
| weather services, pushed outside value | spec 03 |
| stored integral: RTC memory, retained MQTT message | 4.12 |

| Out | To |
|---|---|
| `flow` (float, °C; 10 or less = no heating) | ID 1 |
| CH, DHW, cooling, OTC and summer bits | ID 0 |
| `dhw_setpoint`, boost | ID 56 |
| `room_target`, `room_filtered` | IDs 16 and 24, web page, MQTT |
| `room_raw`, `room_error` | display, web page, MQTT |
| PID integral | 4.12, web page, MQTT |

## 3. State

All floats are IEEE singles. "Start" is the value after a restart [E]. Times are milliseconds since boot, 32 bit, and wrap after 49.7 days.

| Name | Start | Meaning |
|---|---|---|
| `room_raw` | 0.0 | last value taken from the chosen room sensor |
| `room_valid` | 0 | a value was taken at least once since the restart; never goes back to 0 |
| `room_ready` | 0 | a good value was taken since the chosen sensor was last not ready |
| `room_error` | 0 | **the sensor-failure state** (4.2) |
| `outside` | 0.0 | outside temperature, NaN = unknown |
| `ch_enable`, `manual`, `manual_setpoint` | 1, 0, 10.0 | result of the mode table |
| `cooling_mode`, `dhw_enable`, `dhw_setpoint` | 0, 1, 60.0 | same |
| `room_target` | 0.0 | room setpoint in use |
| `room_filtered`, `room_known` | 0.0, 0 | filtered room temperature; filter has started |
| PID: `kp`, `ki`, `lo`, `hi`, `integral` | 30, 0.01, 10, 80, 30.0 | `lo`, `hi`: whole degrees, 8 bit unsigned |
| `heating` | 0 | state of the on/off band; shared by algorithms 1 and 2, kept when the algorithm changes |
| `ch_min`, `ch_max` | 0.0, 0 | user limits in use; `ch_max`: whole degrees, 8 bit **signed** |
| `max_tset`, `ch_upper` | 80, 80 | boiler limits from IDs 57 and 49, whole degrees |
| `flow` | 10.0 | flow setpoint in use |
| `hybrid_ch` | 0 | Hybrid asks for heat although `ch_enable` is 0 |
| `cooling_call`, `cooling_level`, `cooling_changed` | 0 | 4.10 |
| `last_control`, `last_valid` | time of setup | time of the last control pass; of the last accepted boiler answer |

## 4. Behaviour

**Arithmetic.** Single precision unless stated otherwise. `fma(a, b, c)` = a x b + c with **one** rounding (`fmaf` in C). Separate operations give
other last bits and fail the vectors. Every comparison with NaN is false.

### 4.1 Settings pass and modes

Order in each pass [C 0x4202c34c]: apply sensor choice and offsets (only if any setting changed), poll the sensors, room temperature (4.2), outside
temperature (4.4), once a minute the legionella check (4.11), then the table below. The table is applied only in the first pass, if **any setting
changed**, or if `room_error` changed. A new setting therefore acts at the next settings pass, without a restart.

[E] `01-modes.json`:

| Mode | `room_error` | `ch_enable` | `manual` | `manual_setpoint` | `cooling_mode` |
|---|---|---|---|---|---|
| `manual` | any | 1 | 1 | setting `manualSetpoint` | 0 |
| `heat` | 0 | 1 | 0 | unchanged | 0 |
| `off` | 0 | 0 | 0 | unchanged | 0 |
| `cool` | 0 | 0 | 0 | unchanged | 1 |
| `heat`, **`off`** | 1 | setting `heatOnSensorFail` | 1 | setting `sensorFailSp` | 0 |
| `cool` | 1 | 0 | 1 | setting `sensorFailSp` | 0 |

A mode name other than these four (possible from storage, spec 03) acts like `off`, also with `room_error` [E].

At the same time: `dhw_enable` = 1 if the DHW mode is `water`; `dhw_setpoint` = setting; `ch_max`, `ch_min` (4.8); filter factor; `kp`, `ki`; member ID, modulation
limit and its repeat option (spec 02). `ch_enable` = 0 does not stop the control pass, the filter or the messages. It only decides 4.7 and the CH bit.

The band of 4.6 (offset, slope, bottom, top), the algorithm and the room setpoint are not copied here: the control task reads them from the settings in every
pass [C 0x4202bd18].

### 4.2 Room temperature and the sensor-failure state

Setting `roomTempSource`: 0 built-in, 1 MQTT/REST, 2 BLE, 3 external (reported by the STM32, spec 02). Only the chosen sensor counts; there is no fallback to another
one. Each settings pass [E, C 0x4202c100]:

1. Unknown source number: warning in the log, nothing changes.
2. Sensor **not ready**: `room_ready` = 0. Nothing else changes: `room_raw`, `room_valid` and `room_error` keep their values.
3. Sensor ready, value **not good**: `room_error` = 1. `room_raw`, `room_valid` and `room_ready` keep their values. A warning at most every 5 s.
4. Sensor ready, value **good**: `room_raw` = value, `room_valid` = `room_ready` = 1, `room_error` = 0.

"Ready", "good" and "value" are answers of the sensor:

| Sensor | Ready | Good | Value |
|---|---|---|---|
| built-in (AHT20) | first contact succeeded | from the same moment, for ever | last plausible reading + offset; **0.0 until the first reading** |
| external | first report of the STM32 arrived | the last report is finite and -55 <= T <= 125; **its age is not checked** | last good T + offset |
| MQTT/REST | first value accepted, or 120000 ms after the first settings pass since the restart | a value exists and is not older than 120000 ms | last accepted value, no offset |
| BLE (details spec 05b) | first reading, or its own start time limit | the newest reading is not older than 3 x its interval, limited to 90000..480000 ms; 240000 ms with a connected sensor [C 0x4203b648] | no offset |

**Entering the failure state.** The moment is the first settings pass in which the chosen sensor is ready and not good, so within one settings pass (section 5) after the time
limit has passed, or after a bad report of the external sensor. There is no waiting time and no counting beyond the table above. [E `01-scenarios.json` "room sensor lost and back",
`01-sensors.json`]

| | At the moment of failure | During the failure | At the moment of recovery |
|---|---|---|---|
| trigger | see above | | first settings pass with a good value; no waiting time |
| mode table | applied in the same settings pass | not applied again unless a setting changes | applied in the same settings pass |
| `flow`, CH bit | change at the next regular control pass, not earlier | `sensorFailSp` through the limits of 4.8, or off | change at the next regular control pass |
| `room_raw` | keeps the last good value | unchanged | new value |
| `room_filtered` | nothing special | the filter keeps running towards the old `room_raw`, once per control pass | **not restarted**: runs on from its value towards the new one |
| PID integral | nothing special | stands still. Only a lower `hi` (IDs 49, 57) or a restored value (4.12) changes it | kept; the PID adds the first step in the next control pass |
| `heating` (band of 4.6) | nothing special | stands still | kept |
| cooling | call ends at the next control pass | off | may start again after its minimum off time |

- In mode `manual` only `room_error` changes; the output stays. In mode `off` the original starts to heat with `heatOnSensorFail` (H1).
- The failure state has no time limit (K12).
- A sensor that never gets ready (built-in sensor absent, external sensor never reported) is **not** a failure: `room_error` stays 0 and the fail-safe never acts [E].
- If no good value was ever taken since the restart, the failure state is entered but the control pass does not run (4.7), so nothing is heated (H2).
- The control pass does not look at `room_error`. The old value is kept away from the control only because the mode table sets `manual`.
- After a change of the source the old value stays in use, without a time limit, until the new sensor is ready; `room_error` keeps its old state too.

`sensorFaultChangeThreshold` and `sensorFaultCountIgnore`: **no effect at all.** They are handed to two functions of the external sensor that do nothing; apart from that only the
settings output reads them [C 0x4202c1e4, 0x421214f0, 0x421214f8]. Results with four very different value pairs are identical [E].

**Built-in** [E, C 0x4203a07c, 0x42039f88]. Polled when more than 5000 ms have passed since the last poll. While there was no contact yet, each poll tries to initialise the sensor; after a failure it
stays "not ready". After the first success "ready" and "good" are 1 for ever. A poll either starts a measurement or reads the one started by the poll before, so there is a new value about
every 10 s. The CRC-8 of the answer must match (spec 05b, C 0x42043ca8). T = raw / 2^20 (exact), x 200 (rounded), - 50 (fused or not gives the same bits), + offset; raw has 20 bits. Humidity = raw / 2^20 x 100, cut to whole percent. A reading with T < -40 or T > 125
is dropped (the code also drops humidity > 100, which 20 bits cannot give). A failed or dropped reading changes nothing; at most the log tells.

**Pushed value** v [E, C 0x4201f5bc]. Ignored when its source is not selected (a selection acts from the next settings pass) and when v is NaN. If a value `old` exists and |old| >= 1:
change = |old - v| x (100 / old). If change > 50 and the push before was not ignored for this reason, v is ignored. Every other v is taken, its time is noted and the "ignored"
mark is cleared. So a first outlier is dropped and a second one in a row is believed. For `old` below 0 the change is negative and nothing is dropped. Limits of the value: H12; the text conversion for MQTT and
REST refuses NaN, infinity and numbers outside the float range [E, C 0x42013084]. Time 0 means "no value", so a value noted in the one millisecond in which the counter is 0 is not good until the next push.

**Offsets.** Number of steps (signed) as float x 0.05f, added in single precision when the reading arrives; a new offset acts from the next reading (for ID 27 at once, 4.4). `intSensorOffset` applies to the built-in or external sensor when it is the room sensor. If the external
sensor is also the outside source (0), `extSensorOffset` wins for both uses [E `offsets`]. An offset beyond +/-6.3 is ignored and the one before stays.

### 4.3 Room filter

First step of each control pass, for every algorithm and also when heating is off [E `01-filter.json`, C 0x42120cd0]:

- first pass with a known temperature after a restart: `room_filtered` = `room_raw`, `room_known` = 1;
- after that: `room_filtered` = fma(k, `room_raw` - `room_filtered`, `room_filtered`), with k = setting `roomTempFilter`, default 0x3c087a8d (0.00833, 1/120).

The factor is used unchecked: with k = 0 the filtered value stays at the first reading for ever, with k < 0 or k > 2 it runs away, k = 2 swings for ever, NaN or infinity gives
NaN [E]. Ours (B85): a factor that is not above 0 and at most 1 is replaced by the default.

With one pass a second the time constant is 1/k s, 120 s by default: 83 s for half of a step, 276 s for 90 %. The filter is never restarted: not on a change of source, mode or algorithm and not
after a failure. All algorithms, cooling and ID 24 use the filtered value; display and web page show `room_raw`.

### 4.4 Outside temperature

Chosen in each settings pass from setting `outsideTempSource` [E `01-sensors.json` `outside`, C 0x4202bfd4]:

| Source | Value | Unknown (NaN) when |
|---|---|---|
| 0 external sensor | as in 4.2, with `extSensorOffset` | never (0.0 before the first report) |
| 1, 6 (default) boiler, ID 27 | v = value + `extSensorOffset` x 0.05 | ID 27 is unsupported or quarantined (spec 02, 4.7), or not -40 < v < 50, or v = 0.0 |
| 2 MQTT/REST | last accepted pushed value (accepting as in 4.2) | never: neither the start value 0.0 nor the age is checked |
| 3 DIYLESS, 4 WeatherAPI, 5 OpenWeatherMap | last value received, or its "feels like" partner if `useFeelsLikeTemp` | never: 0.0 before the first answer, then the last value for ever |
| other | - | always |

DATA-INVALID for ID 27 sets the value to 0.0 (spec 02).

### 4.5 PID (algorithm 0, and every number other than 1, 2, 3)

It is a PI controller, run once per control pass while it decides (4.7). There is **no time step**: Ki is "per pass". [E `01-pid.json`, C 0x42022524]

    e = target - room
    if e is NaN: return lo                    (integral unchanged)
    integral = fma(ki, e, integral)
    if hi < integral: integral = hi
    else if integral < lo: integral = lo
    out = fma(kp, e, integral)
    if out < lo: return lo
    if hi < out: return hi
    return out                                (also if NaN)

- lo = 10; hi = cap of 4.8 at the time of the **last answer 49 or 57** (80 before the first). A new `chMax` does not reach hi before that, which takes up to about a minute (H10). On such an answer
  the integral is limited: if hi < integral: hi, else if integral < lo: lo. Any other way of setting the integral uses the same limit.
- New Kp or Ki do not touch the integral. It is not reset by mode, algorithm, setpoint or sensor changes, and stands still while something else decides. It does run while its result has no
  effect, for example at the lower bound in a warm room or during hot water.
- A NaN integral stays NaN and the result is NaN, which means off (H13).
- The smallest result is 10. That is "off" only while `ch_min` < 10 (4.8).

### 4.6 On/off band: heating curve (1) and constant temperature (2)

[E `01-onoff.json`, C 0x42120f0c]. x = `outside` for the curve. x = 0 for constant temperature, so its flow setpoint is the **curve offset**.

    if x is NaN: return NaN                                  (state unchanged)
    if heating = 0: if target + bottom <= room: return NaN
                    heating = 1
    else:           if target + top < room: heating = 0, return NaN
    return fma(slope, x, offset)

The order of the comparisons matters for the comparison with the original. Ours: with a NaN in `room` or `target` it is off (H12). `room` is the filtered temperature. bottom and top are signed and not checked against each other here. NaN means "no heating". Apart from the band the room has no influence.

### 4.7 Control pass: who decides

[E `01-loop.json`, C 0x420215d0] In **every run** of the OpenTherm task: room setpoint and remote override (4.11). Then, if a control pass is due (section 5) and the room temperature is known (`room_valid` = 1):
filter (4.3), boiler checks (spec 02) and calibration (spec 04), then the wanted flow w, first match wins:

1. calibration of spec 04 running: w = 65;
2. link lost, that is now - `last_valid` > 60000 ms: w = 10;
3. `ch_enable` = 0: w = 10. Exception algorithm 3 with `manual` = 0: w = Hybrid's result with heating disabled (frost protection), and `hybrid_ch` = 1 if w > 10, else 0;
4. `manual` = 1: w = `manual_setpoint`;
5. algorithm 2: 4.6 with x = 0; 3: Hybrid (spec 04); 1: 4.6 with x = `outside`; all others: PID.

Then `flow` = limits(w) (4.8), then cooling (4.10). `hybrid_ch` is written **only** in case 3 with Hybrid (H5). In these algorithms there is no ramp, no minimum on or off time and no
rounding of the flow setpoint.

While the room temperature is unknown (`room_valid` = 0, only until the first good value after a restart) `room_target` is updated and `last_control` runs on, but nothing else happens: `flow` stays 10, also in mode `manual`.

### 4.8 Limits

[E `01-limits.json`]

- Taking over the settings [C 0x42120d2c, 0x42120e14]: `ch_max` = 0 if the value is < 10, else cut to whole degrees. `ch_min` = 0 if the value is < 10, else unchanged. (Values the settings do not allow:
  `ch_max` is the low byte read as signed; NaN and infinity give -1.) The settings layer lowers a new `chMin` to a `chMax` above 0, but does not correct `chMin` when `chMax` is lowered later
  [C 0x420139b0].
- Boiler limits: ID 49 READ-ACK or WRITE-ACK, high byte, if 11..100: `ch_upper`. ID 57 READ-ACK only, high byte, if 11..100: `max_tset`. After each such answer, also with a refused value, the PID
  bounds are set to 10 and cap.
- **cap** [C 0x42120cf8] = `ch_max` if `ch_max` > 10 and `ch_max` < `max_tset` and `ch_max` < `ch_upper`; otherwise the smaller of `max_tset` and `ch_upper`. So 10 counts as "no limit", and without a
  user limit cap can be up to 100 (H7).
- **limits(w)** [C 0x42020654], the only writer of `flow`:

      if w is NaN: flow = 10
      lower = 10 if ch_min < 10, else ch_min
      flow = lower if w < lower, else w
      if cap < flow: flow = cap

  An idle value of 10 (PID, Hybrid, cases 2 and 3 of 4.7) is therefore lifted to `ch_min`; NaN (4.6) is not.
- The lower limits in IDs 48 and 49 and the DHW limits are not applied to any setpoint here.

### 4.9 Request bits

- **CH** = (`ch_enable` or `hybrid_ch`) and `flow` > 10.0 and link not lost [E, C 0x42021274].
- **DHW** = `dhw_enable` and the boiler has DHW (ID 3; assumed yes until it answers).
- **Cooling** 4.10. **OTC** (bit 3) = not `manual`, and algorithm 1 or Hybrid with an outside temperature; it does not depend on heating being on.
- **Summer** (bit 5) = 0 if `hybrid_ch`; else 1 if `ch_enable` = 0; else Hybrid's own flag; else 0.

"Algorithm" is the one of the last control pass. The whole status byte is in spec 02, 4.6.

### 4.10 Cooling

Mode `cool` exists in 3.0.0 and works on the thermostat's side. Last step of each control pass [E `01-cooling.json`, C 0x42021488]. Possible if `cooling_mode`, ID 3 says the boiler can cool, `room_known`,
not `hybrid_ch` and link not lost.

- Not possible: if `cooling_call` is 1, set it to 0 and `cooling_changed` = now. Level 0.
- d = `room_filtered` - `room_target`.
- Call 0 to 1: d >= 0.3f, and `cooling_changed` = 0 or more than 299999 ms ago. 1 to 0: d <= -0.2f and more than 179999 ms ago. Both set `cooling_changed` = now.
- Level while the call is 1: d x 0.5 x 100, rounded to nearest (halves away from zero), at least 20, at most 100.

### 4.11 Hot water, remote override, messages

Encoding: spec 02, 4.6. Words to compare: `01-messages.json` [E].

- **Hot water.** The thermostat only sends the enable bit (4.9) and, if the boiler allows it (ID 6), the DHW setpoint cut to whole degrees with ID 56, **also while hot water is off**. Of the whole number only the low byte is sent (256 gives 0, -5 gives 251); NaN and infinite give 255, for other values beyond 32 bits see 02, 4.6 [E]. No schedule, no limit check here, no
  priority logic. A READ-ACK of ID 56 overwrites `dhw_setpoint` until the next change of any setting.
- **Legionella boost** [E `legionella`, C 0x4202c34c]. Checked every 60 s in the settings pass, if the clock is set (2017 or later). It starts when: setting on, the boiler has a storage tank (ID 3 b3), weekday = setting (0 = Sunday),
  local hour = 2, not yet done today, ID 6 allows writing, and the upper limit in ID 48 is >= 60. Then 60 °C is sent for 60 min instead of the DHW setpoint. The enable bit is not touched. If the boiler does not meet the last two
  conditions: warning, done for today. "Today" is the day of the year in 8 signed bits (H15).
  **Ours (B147):** it starts only while the boiler is not lost (02, 4.12); otherwise nothing is marked and it is asked again a minute later. If the boiler was lost for the whole hour of the right day, the run is owed: it starts at 02:00 of the next night on which the boiler is there, whatever the weekday.
  The debt is kept in memory only; it ends with a start, with a refusal by the boiler, and when the setting or the weekday is changed. Upper limit in ID 48: only a believable one counts (02, D7).
- **Remote override** (IDs 9 and 100): full rules in spec 02, 4.11. In short: a value above 0 and up to 30 that came three times in a row replaces the room setpoint; 0 ends it; a change of the own setpoint by more than 0.1 ends it if bit 0 or 1 of ID 100 is set.
- **Changed target.** `changed` = the new target differs from `room_target` by more than 0.1 (difference in single precision, compared as double with 0.1). `room_target` is always updated, so several small steps
  never count.

### 4.12 Keeping the integral over a restart

Not in the settings storage. Two copies, handled by a separate pass every 250 ms, only while the network is connected [E `01-integral.json`, C 0x420221c4, 0x42022018, 0x42021cc4, 0x42012314]:

- RTC memory: survives a software or watchdog restart; set to 0 at start-up after any other reset, such as a power loss;
- a retained MQTT message, topic `diyless_thermostat_<device id>/iterm`, text "%.4f" and, if the clock is set, ";" and the Unix time.

The **stored value** is Hybrid's trim if the algorithm of the last control pass was 3, otherwise the PID integral. **Restoring** v [E, C 0x42020de0]: -15 <= v <= 15 goes to Hybrid's trim, limited there to +/- the trim limit
(8 by default, spec 04); everything else, also NaN, goes to the PID integral with the limit of 4.5. The algorithm in use is not looked at (H14).

D = time of setup + 10000 ms. "Clock set" = Unix time > 1735689600.

- *Message received before D, none evaluated yet.* The text before ";" (or all of it) must be a finite number, blanks around it allowed, and from 10 to cap or from -15 to 15. If not: warning; the next message or the RTC copy can still be used.
  If yes, the message is *evaluated*: no further message and no RTC copy is used, and: without a time or with time 0, ignored; clock not set, kept until it is, given up after 120000 ms; otherwise restored if its age (now - time, unsigned) is <= 43200 s.
- *First pass at or after D*, if no message was evaluated: the RTC copy is restored, if from 10 to cap or from -15 to 15.
- *Saving* starts with the first pass after a message was evaluated (also if it was ignored or is still waiting for the clock), otherwise with the first pass at or after D. From then on each pass writes the stored value to RTC memory, and
  publishes it the first time and then whenever it differs by more than 0.1 from the last published one (single precision, difference > 0.1f [E]). Before that a pass does nothing.
- A publication without a connection to the broker is lost but counts as published. A retained message that arrives after D is not used [E].
- An integral that is not finite at the first saving: nothing is published until a restart, even after good values return [E].
- **Ours (B155):** the pass runs every 250 ms from the start, with or without a network, also in set-up mode. All times above stay, so everything is restored at the latest 130 s after the start and never after that. The RTC copy is also written without a network.
  Only publishing needs one: without a network nothing is published, and nothing counts as published.
- **Ours:** a value that the user sets ends the restoring: no message and no RTC copy replaces it afterwards.

After a power loss without MQTT the integral starts at 30.

## 5. Timing

| What | Value | Evidence |
|---|---|---|
| settings pass | with the main loop, every 51 or 70 ms (1 or 20 ms wait inside, 50 ms outside) plus the run time | C 0x4200f098, 0x42010fe0 |
| control pass | when 1000 ms or more have passed since `last_control`, which then becomes now; so it drifts slightly above 1 s | E |
| extra control pass | when `changed` (4.11), at the next run of the task (at most 500 ms later). Filter and integral advance one step more, and the 1000 ms start again | E |
| runs of the OpenTherm task | at most 500 ms apart (spec 02, 4.5) | E |
| link lost | more than 60000 ms without an accepted answer, in all modes; ends with the first answer | E `01-longruns.json` |

Start-up [E, C 0x42010ad8]: the OpenTherm task starts early, the main loop later. Until the first settings pass the start values of section 3 are in force (`ch_enable` 1, `dhw_enable` 1), but without a room temperature no control
pass runs, so `flow` = 10 and the CH bit is 0. The first good room value starts heating control at once; there is no start delay.

## 6. Constants and settings

Ranges and storage: spec 03. Names in brackets are those of the vector files, if different.

| Setting | Default | Unit, type |
|---|---|---|
| heating mode; DHW mode | `off`; `water` | `off`, `heat`, `manual`, `cool`; `off`, `water` |
| `heatingAlgorithm` (`algo`) | 0 | 0 PID, 1 curve, 2 constant, 3 Hybrid |
| room setpoint (`roomSp`) | 21.0 | °C |
| `pidKp`, `pidKi` | 30.0, 0.01 (0x3c23d70a) | °C per K; °C per K and pass |
| `chMin`, `chMax` | 0, 0 | °C, 0 = none |
| `manualSetpoint` (`manualSp`) | 50.0 | °C |
| `heatOnSensorFail`, `sensorFailSp` | 0, 45.0 | yes/no, °C |
| `dhwSetpoint` (`dhwSp`) | 60.0 | °C |
| `hysteresisTop`, `hysteresisBot` | 0.15, -0.15 (0xbe19999a) | K |
| `curveOffset`, `curveSlope` | 54.0, -1.2 (0xbf99999a) | °C, K per K |
| `roomTempFilter` | 0x3c087a8d (0.00833) | 0 < k <= 1 |
| `roomTempSource` (`roomSource`), `outsideTempSource` (`outSource`) | 0, 6 | 4.2, 4.4 |
| `intSensorOffset`, `extSensorOffset` (`intOffset`, `extOffset`) | 0, 0 | steps of 0.05 K, signed 8 bit |
| `useFeelsLikeTemp` (`feelsLike`) | 0 | yes/no |
| `sensorFaultChangeThreshold`, `sensorFaultCountIgnore` | 1.5, 3 | no effect |
| legionella boost, weekday | 0, 0 | yes/no, 0 = Sunday |

Fixed: off value 10.0; PID lower bound 10; start integral 30.0; boiler limits before the first answer 80, accepted 11..100; `changed` 0.1; link lost 60000 ms; pushed value 120000 ms, 50 %; built-in sensor 5000 ms, -40..125 °C;
cooling 0.3 K, 0.2 K, 300 s, 180 s, 20..100 %; boost 60 °C, 60 min, hour 2; integral 10000 ms, 120000 ms, 43200 s, +/-15.

## 7. Test vectors

Made by `tools/re/gen_vectors_01.py`, which runs the original machine code; `ctlenv.py` builds the objects with the original constructors. Floats are [hex bits, readable value]: compare the bits, any NaN equals any NaN.
Each file explains its columns.

| File | Section | Content |
|---|---|---|
| `01-pid.json` | 4.5 | 22 sequences, 4408 steps: edge values, zero, negative and infinite gains, moving and swapped bounds, random |
| `01-onoff.json` | 4.6 | 13 sequences, 1539 steps: exact thresholds, NaN and infinities, swapped band, random |
| `01-filter.json` | 4.3 | 7 sequences, 1222 samples |
| `01-limits.json` | 4.8 | taking over chMin and chMax, 510 limit cases, effect of IDs 49 and 57 |
| `01-modes.json` | 4.1, 4.9 | all 128 combinations of mode, DHW mode, sensor error, `heatOnSensorFail` and four algorithms |
| `01-loop.json` | 4 | 10 random sequences of 701 passes through everything except Hybrid: settings, modes, lost sensor, lost link, boiler limits, remote override |
| `01-sensors.json` | 4.2, 4.4 | pushed values, external and built-in sensor, offsets, outside sources |
| `01-cooling.json` | 4.10 | exact thresholds and minimum times, blocking, random |
| `01-messages.json` | 4.11 | words of IDs 0, 1, 16, 24, 56, 57; legionella; remote override |
| `01-integral.json` | 4.12 | restoring from RTC memory and MQTT |
| `01-scenarios.json` | 4.2, 8 | sensor lost and back; defects |
| `01-longruns.json` | 8 | reported faults over hours and days; wrap of the millisecond counter |

**Our deviations from section 8 touch most files, not only the last two.** The parity test therefore needs either a switch that turns them off (then every value must match), or a list of cases to leave out:

| Deviation | Cases touched outside `01-scenarios` and `01-longruns` |
|---|---|
| K02 | `modes`: `off`, error 1, `heatOnSensorFail` 1; `loop` |
| K05, H6 | `limits` `flow`: wanted flow 10 or less with chMin >= 10; `loop` |
| H3, H4 | `sensors` `builtin`: 0.0 as a good value, the rows after "fail" |
| H8, K06 b | `sensors` `outside`: ID 27 = 0.0 or no answer; `loop` |
| K07 | `loop`: outside source 2 before the first value |
| H10 | `limits` `boiler_limits`, `loop`: after a new chMax |
| H12 | `onoff`: NaN room or target; `sensors` `pushed` and `loop`: values outside -40..85 |
| H14, H22 | `integral`: values from 10 to 15, a waiting message, "uptime ..." |
| H15, H18 | `messages`: legionella from May on and with setpoint 65; chMax 10 |

Answers used (type 4 READ-ACK, 6 DATA-INVALID, 7 UNKNOWN-DATAID): 3 (high byte: bit 0 DHW present, bit 2 cooling), 9 and 100 (4.11), 25 (sign of life only), 27 (outside, signed f8.8; three UNKNOWN make it unsupported; the
quarantine is spec 02, 4.7), 49 and 57 (4.8). Built-in sensor in the vectors: raw = round((T + 50) / 200 x 2^20).

**Self-test of this spec** (2026-12-29). A throwaway C implementation was written from this text (message encoding, remote override, quarantine of ID 27 and the wait of the task from spec 02) and compared with every value of all files, except the one sequence that needs Hybrid: 318207 comparisons, 0 differences.
The first run had 2336 differences in 316053. They led to six corrections of this text (NaN in the band, default of the DHW mode, `room_ready`, limit of the restored trim, start of saving, counter value 0), and one impossible raw value was removed from the
vectors. Then 33 deliberate mistakes were put into the implementation one at a time, such as a missing fused multiply-add, < instead of <=, or 1 ms: 32 were found. The 33rd, leaving out a second limit
in 4.8, cannot change any result; the rule was dropped from the text. Three thresholds that were not covered at first got their own vectors. Limits of this test: the implementation was written by the author of the spec, who knows the original,
so it does not prove that the text is clear to others. The vectors come from an emulator, not from a device.

## 8. Defects in the original

Verdicts as in `docs/decisions/0003-defects-of-the-original.md`. K numbers: `docs/research/known-bugs.md`. S numbers: `docs/architecture.md`.

### 8.1 Reported faults

| Item | Verdict | What 3.0.0 does | We do |
|---|---|---|---|
| K02 Off + failed sensor + "keep heating" | **Proven** | mode `off`, `heatOnSensorFail` on, sensor failed: CH bit 1, flow `sensorFailSp`, with every algorithm. Not in mode `cool`, not with the option off (`01-modes.json`) | the fail-safe acts only in mode `heat`. In mode `off` (or an unknown mode) a failed sensor gives the state the original has with `heatOnSensorFail` 0: `ch_enable` 0, `manual` 1, flow 10, CH bit 0. Without a room value Hybrid's frost protection cannot act either; alarm. Order of all rules: 8.4 |
| K03 curve and chMin, setpoint flips between chMin and 10 | **Refuted** | `flow` has one writer, called once per control pass; "off" from the band is not lifted to `chMin`. 4 h above target: no change at all. Room crossing the band: only the switches the band asks for (`01-longruns.json`) | copy |
| K05 chMin >= 10 in PID mode never switches off | **Proven** | 24 h at 6 K above target: CH bit 1, flow = `chMin` all the time. With `chMin` 0 it is off | a PID result at or below the lower bound is 10 = off, whatever chMin is; compare **before** limiting to cap. Lower bound = 10, or the setting `pidFloor` (F10), at least 5 K below cap. (Until 2026-12-30 chMin was the floor, as in the PID floor patch.) 10 is "off" only from PID at its bound, Hybrid, link lost and `ch_enable` 0. A request of 10 or less from curve, constant flow, manual or `sensorFailSp` is lifted to chMin by limits(w) as in the original (design decision 40) |
| K06 outside temperature from the boiler gets lost | **Proven**, for the thermostat's part | Three causes, all with the raw value of ID 27 still visible or simply 0: (a) the value moved less than 0.1 K within an hour: ID 27 is quarantined for good, also over restarts (spec 02, 4.7); (b) the value is exactly 0.0, or DATA-INVALID; (c) three UNKNOWN-DATAID. Effect: **curve: heating goes off and stays off** (a, c) or for the time of the 0.0 (b); constant temperature and PID: none; Hybrid: spec 04. The report describes Hybrid, the loss itself is the same code | no quarantine for a steady value (spec 02, D2); "valid" is kept apart from the value; when it is missing the curve follows 8.4. That it then goes off with the boiler's sensor is what the vendor's page says, so it stays |
| K07 outside value 0 after a restart | **Proven** for the curve | sources 0, 2, 3, 4, 5: 0 °C until the first value arrives, so the curve asks for its offset (54 instead of 39.6 at 12 °C). After a loss the last value is used for ever. The slow filter named in the report belongs to Hybrid: spec 04 | unknown until received; expires (8.4); filters start with the first real value |
| K08 one 0 °C reading starts the boiler (built-in sensor) | **Refuted** as a bus error, **Proven** that a 0 with a correct CRC passes; same verdict as spec 05b, 11, no. 2 | A reading must have the right CRC and lie in -40..125 °C. Run with zeros on the bus, all bits 1, a flipped bit, and a 0 °C value with a wrong CRC: all dropped, the old value stays. Only the exact raw value 0x40000 with its correct CRC gives 0.0. Such a reading counts for about 10 s and pulls the filtered value down by 1.6 K. In the vector it counts for 12 s, 1.9 K: with the room 1 K above target the PID then heats for 84 s, up to 37 °C; with 2 K distance nothing happens. **Every restart gives a 0.0 without any reading** (H3), the likelier cause [?] | H3 only. No check against the last value: not a confirmed fault, so as the original |
| K12 sensor lost with "keep heating" | **Proven** | 14 days at `sensorFailSp` without any limit | copy: the vendor's intent, not a fault. `sensorFailSp` through the limits of 4.8, without a time limit, only in mode `heat` (K02). The original's sensor error shows on screen, page and MQTT from the first moment |
| K23 manual mode does not heat | **Proven** for one case | without a good room value since the restart (H2). If a value was there once, manual mode heats, also after the sensor failed. Other causes in the reports: not found here | manual mode needs no room value (8.4) |
| K73 pushed values expire after 2 min | **Proven** for the room, **Refuted** for the outside value as used by the control | room 120 s (the help text says 15 min [W, V27]); the outside value is never dropped by the control. What the web page shows about it is spec 03 | one constant for room and outside value, `PUSH_LIMIT` = 960 s: the 15 min of the page plus 1 min, so that a sender with a cycle of exactly 15 min is never late |
| K09 external sensor +85 and -127 °C | -127: **Refuted**. +85: **Proven** that it passes | -127 is a failure at once (and gone with the next good report); 85.0 is taken as a value, and so is 0.0, which costs 0.17 K per second in the filter until the next report. Pushed values: the first 0 is ignored, a second in a row is taken. The two fault settings do nothing | a report of exactly 85.0 is ignored like no report at all, unless the last accepted value is 80 or more |
| K01 link lost, boiler goes on | **Refuted** for the control | after 60 s `flow` = 10 (or `chMin`) and CH bit 0, in PID, curve, constant, Hybrid and manual mode. A boiler that no longer hears the thermostat cannot be told | copy |
| K15 DHW setpoint sent with hot water off | **Proven** | ID 56 is written in the normal exchange with the DHW bit at 0 (4.11) | spec 02, K15 |
| K25, K26 integral low or running | behaviour as in 4.5, no fault in the code | the integral falls to 10 in a warm room; it stands still in `off`, `manual` and failure | copy |

Vendor's curve example [W, V12] (60, 44, 36 °C at -10, +5, +12, target 21): this is **Hybrid's** curve. The original function of spec 04, 4.3 gives 60.00, 44.45, 36.06 with emitter exponent 1.3 and 60.00, 43.98, 35.50 with the default 1.25 [E].
Algorithm 1 is a straight line, 66.0, 48.0, 39.6 with the default settings, and no straight line fits the three points exactly.

### 8.2 Found in the code

| ID | What happens | Verdict | We do |
|---|---|---|---|
| H1 | = K02 | Proven | see above |
| H2 | No good room value since the restart: neither `heatOnSensorFail` nor `manual` heats. A sensor that never gets ready is not even reported as failed | Proven | fail-safe and manual mode work without a room value; "never ready" is a failure after the time limit (8.4) |
| **H3** | **The built-in sensor delivers 0.0 °C as a good value from the first contact until the first reading, about 5 s.** The filter starts at 0 and needs minutes to recover. After every restart in mode `heat` with the PID: room 20, target 18: 6.5 min of heating, up to 80 °C, integral 30 to 46. Room 20, target 21: 80 °C for more than 11 min, integral 62. The restored integral (4.12) hides only a part of it. Curve and constant mode start heating as well | Proven in the emulator with a sensor that answers normally; not seen on hardware | "good" only after a real reading was stored, and from then on until the time limit; the filter starts with it |
| **H4** | **A built-in sensor that fails after the first contact is never noticed. The same if the STM32 stops reporting the external sensor.** The last value is used for ever, without `room_error`; `heat` goes on (24 h run). Violates S1 | Proven | a value older than a fixed time is a failure for every source; same after a change of the source (8.4) |
| H5 | `hybrid_ch` stays 1 when the algorithm is changed while Hybrid's frost protection asks for heat. With `chMin` >= 10 the CH bit is then 1 in mode `off`, until Hybrid runs again with heating disabled, or a restart. Cooling is blocked too | Proven | `hybrid_ch` = 0 at the start of each control pass, also of one without a room value; only case 3 of 4.7 with Hybrid sets it |
| H6 | = K05. In mode `off` ID 1 also shows `chMin`, with CH bit 0 | Proven | idle is 10 |
| H7 | Without a user limit cap follows the boiler, up to 100 °C. Violates S2 | Proven | copy: the lowest of user maximum and the boiler's limits, no own limit (decision 0008) |
| H8 | With an outside offset other than 0, a boiler that never sent ID 27 or answers DATA-INVALID gives outside = offset as a good value; without an offset a real 0.0 °C counts as unknown (K06 b) | Proven | a "valid" flag, set by READ-ACK, cleared by DATA-INVALID; when 0.0 counts: 8.4 |
| H9 | = K07 | Proven | see above |
| H10 | A lowered `chMax` limits `flow` at once, but the PID bounds and integral only after the next ID 49 or 57 answer. `chMin` can end up above `chMax`; `chMax` wins | Proven | a new chMin or chMax sets both PID bounds in the same settings pass |
| H11 | = K12 | Proven | see above |
| **H12** | Pushed values, the room filter and the band: which numbers count | Proven | pushed values, room and outside: outside `PUSH_MIN`..`PUSH_MAX` (-40..85) is ignored and is no sign of life. A push dropped as a jump (spec 05b, 11, no. 9) is one: it renews the age of a value that is still valid, but does not revive an expired one. Filter starts again with the next value if it is not finite. Band: a NaN in `room` or `target` = off, `heating` 0. Limits of the other sources as in the original |
| H13 | A NaN integral is never repaired: no PID heating until a restart or until the integral is set from outside; new gains, setpoint, mode or algorithm do not help [E]. The NaN goes to RTC memory but is not restored from there, and is not published | **Proven** | copy; ours takes no setting that is not finite, so it cannot get there |
| H14 | A PID integral from 10 to 15 is restored into Hybrid's trim and the PID starts at 30. A message that is too old also cancels the RTC copy. While a message waits for the clock, 30.0000 is published over it | Proven | the **selected** algorithm decides where a value goes: Hybrid: trim, if -15..15; all others: PID, if 10..cap; anything else is ignored. The message format stays. A message that is too old, without a time or with time 0, or given up because no clock came, counts as not received, so the RTC copy is used (`design-decisions.md`, no. 19). While a message waits for the clock nothing is saved or published. Publish also when the last publication is `INTEGRAL_REPEAT` (1 h) old, otherwise the time of a steady value gets too old |
| H15 | From 9 May (leap years 8 May) to 31 December the day of the year does not fit into its 8 bits: the boost restarts every minute from 02:00 to 02:59 and lasts 119 instead of 60 min. A DHW setpoint above 60 is lowered to 60 during the boost | Proven | 16 bits for the day; during a boost send the higher of 60 and the own setpoint |
| H16 | The two sensor fault settings do nothing | Proven | as the page and the vendor describe them [W, V27, V01#62], for the external sensor: a report that differs by more than `sensorFaultChangeThreshold` (0 = no check) from **the report before it** is bad. The value in use stays, but every plausible report, bad or not, is the reference for the next one and a sign of life. More than `sensorFaultCountIgnore` bad ones in a row: failed. The next good report ends count and failure. No reference, so no check: after the start, after 120 s of silence, after a report that is not plausible (4.2; it fails at once and the next plausible one ends it, as in the original). Examples with 1.5 K and 3: reports 20, 22, 22 give 20, 20, 22; reports 20, 22, 24, 26, 28, 28 give 20, 20, 20, 20, failed, 28 |
| H17 | = K73, first part | Proven | see above |
| H18 | `chMax` = 10 is "no limit" inside but is written to the boiler as 10 °C (ID 57) | Proven | a whole part of 10 or less is "no limit" everywhere, also for ID 57. Storage and API keep accepting it |
| H19 | No lock between the two tasks: a control pass can see a half-applied change, for example `manual` = 1 with the old setpoint, for one pass | Explained (0x4202c34c, 0x420215d0) | pass one consistent copy |

The number of passes counts, not the time: moving the setpoint in steps above 0.1 adds an integral step each time [E]. We copy that.

### 8.3 Timers and the wrap of the millisecond counter (every 49.7 days)

The hot-water boost is active while end - now > 0 as a signed number: at exactly 2^31 ms after its end it is over [E]. The other signed timers test now - end >= 0.

On the device **D1 of spec 02 comes first**: at the wrap the link falls silent or the OpenTherm task hangs. This table describes only the code of this spec, run without the link. H21 and H22 need no wrap, they begin after 24.9 days.
Kinds of comparison: *unsigned difference* (now - start, modulo 2^32) is right for 49.7 days after the start; *signed difference* (now - end >= 0) turns wrong 24.9 days after the end; *direct* (now > end) fails at the wrap.

| Timer | Compared | Effect | Evidence |
|---|---|---|---|
| control pass, 1000 ms | unsigned difference | none | E |
| link lost, 60000 ms | unsigned difference | none in this rule. What the link itself does: D1 | E, C 0x420210a8 |
| age of a pushed value, 120000 ms | unsigned difference; time 0 = no value | H23 | E |
| age of a BLE reading | unsigned difference | none for a sensor that sends | C 0x4203b648 |
| cooling, 180 s and 300 s | unsigned difference; time 0 = never | none in practice | E, C 0x42021488 |
| start limit of pushed values, 120000 ms | signed difference, result is kept | none | E |
| legionella check, 60 s | signed difference, set again each time | none | C 0x4202c34c |
| warning "failed to update", 5 s | signed difference, set again only when used | log only: a warning can be missing | C 0x4202c100 |
| end of the DHW boost | signed difference, never cleared | **H21** | E, C 0x42020cbc |
| stored integral, 10000 ms | signed difference, never cleared | **H22** | E, C 0x42022018 |
| waiting for the clock, 120000 ms | signed difference, ended by a flag | none | C 0x42022018 |
| poll of the built-in sensor, 5000 ms | **direct** | **H20** | E, C 0x4203a07c |
| wait and deadlines of the link, quarantine of ID 27 | spec 02 | D1 | spec 02 |

[E] = `01-longruns.json`, `01-integral.json` "uptime ...".

| ID | What happens | Verdict | We do |
|---|---|---|---|
| **H20** | If the wrap falls between the due time and the settings pass that would do the poll, the built-in sensor is **not read for 49.7 days** and its last value stays in use, without an error. Chance about 1 % per wrap (1 of 100 tried phases) | Proven | keep the time of the last poll, also while the sensor is not selected; poll when now - last poll > 5000 (unsigned). A signed difference to a "next poll" would stop the sensor after 24.9 days of not being selected |
| H21 | 24.9 days after a DHW boost has ended it becomes **active again for 24.8 days**, unless a new boost was started in between. The weekly program does that; a single boost by command, or the program switched off afterwards, does not | Proven | clear the end time in the first settings pass after it |
| H22 | From day 24.9 to 49.7 of uptime the integral is not written to RTC memory or MQTT, and a retained message that arrives with a reconnection is accepted as at start-up, if not older than 12 h | Proven | a "restored" flag instead of a time |
| H23 | A pushed value that has been silent for exactly 49.7 days counts as fresh for 2 min. One noted while the counter is 0 is a failure until the next push | Proven | latch the failure until a new value; a flag for "no value" |

Rule for our code: differences only, and no time comparison stays armed after it has fired.

### 8.4 What we do when a value is missing: one order for all fixes

The fixes K02, K06, K07, H2 to H5, H8, H9 and F01 act at the same moments. This is their common order.

**Room.** A source is *failed* when it gave no good value for its limit; the clock starts at the start-up or at the change of the source, later at the last good value. What fails at once in the
original (a report that is not plausible, 4.2) still does. A value that the newly chosen source still holds from earlier counts only if it is younger than the limit.

| Source | Limit |
|---|---|
| built-in, external | `WIRED_SENSOR_LIMIT`, 120 s. The external one reports every 5 or 20 s [?]; a shorter limit could switch the heating off for nothing |
| MQTT/REST | `PUSH_LIMIT`, 960 s (K73) |
| BLE | as in the original, 4.2; without any value 180 s after listening began: failed (B118) |

1. Until the source is good or failed: the old value stays in use as in the original; with none since the start, `heat` waits (flow 10).
2. Failed, F01 on, built-in sensor good: its value is used, and nothing below happens (`room_error` 0, notice).
3. Failed otherwise: `room_error` = 1 and an alarm. `manual`: no change. `heat`: with `heatOnSensorFail` the fixed `sensorFailSp` through the limits of 4.8 until a good value comes, without a time limit, as in the original (K12); else off. All other modes: off.
4. No room value at all since the start: the control pass runs only cases 2, 3 (without Hybrid) and 4 of 4.7, without filter, boiler checks and calibration; in all other cases flow is 10. ID 24 is left out
   until the first value, because it would say 0.0 °C.
5. The first good value of the selected source ends 3 and 4 at once; so does a good value of the built-in sensor with F01 on (then 2 applies). Filter and integral go on as in 4.2.
   Only the way back from 2 takes longer: the selected source must have been good for 5 min (F01, no. 3). If the built-in sensor fails before that, a good selected source is used at once.

**Outside.** Valid means:

| Source | Valid |
|---|---|
| boiler (1, 6) | READ-ACK, value with offset inside -40..50 as in 4.4, ID 27 not given up. A raw 0.0 only if this boiler has ever sent another value: boilers without a sensor may answer 0.0 for ever. That fact is stored (spec 02, 9.3 no. 6), otherwise a restart at exactly 0 °C would keep the curve off until the value moves |
| external (0) | not failed by the table above |
| MQTT/REST (2) | not older than `PUSH_LIMIT` (K73) |
| WeatherAPI, OpenWeatherMap (4, 5) | not older than 900 s, the original's own limit for "old" (spec 05b, 8) |
| DIYLESS (3) | the boiler's value, by the rule of the first row: ours does not ask that server (`design-decisions.md`, no. 65) |

- **Hybrid** gets "unknown" at once; it bridges 4 h itself (spec 04). No second bridge here.
- **Curve, boiler's sensor (1, 6) without a valid value of the boiler since the start, or an unknown source number:** as the original, off until a value comes. The vendor wants it so: the curve function asks for "no value" [C 0x42120f0c] and the page says it [W, V27].
- **Curve, boiler's sensor (1, 6), its value lost** (ours, `design-decisions.md`, no. 1; the original: off): steps 1 and 2 below. Only if the last valid value came from the boiler itself; a restart forgets it, and the heating is off.
- **Curve, all other sources (0, 2 to 5):** the original goes on heating here, with the old value or 0 °C for ever, although its page says the opposite. Ours goes on heating too, but with sensible values:
  1. the last valid value, from whatever source, for `CURVE_HOLD` (4 h, as Hybrid) after it became invalid;
  2. then `CURVE_SUBSTITUTE` (0 °C: the curve gives its offset, the value the original starts with);
  3. with no valid value since the start: off until the limit of the chosen source has passed, counted from the start or the change of the source, then the substitute. So a healthy sender always comes first. Source 3 has no such limit: the substitute at once, until the boiler sends a valid value. Nor have 4 and 5 while key or position is missing (`design-decisions.md`, no. 71), nor 2, 4 and 5 in a reduced start (no. 68).

  A valid value ends this at once. The room band keeps deciding on and off, so a wrong outside value cannot overheat the room. The page says which value is used (spec 03c, 3c-9).
- PID and constant temperature do not use the value.

### 8.5 Constants of our own
Not in the original. Reasons: `docs/design-decisions.md`.

| Name | Value | Used in |
|---|---|---|
| `WIRED_SENSOR_LIMIT` | 120 s | 8.4, built-in and external sensor |
| `PUSH_LIMIT` | 960 s | K73, 8.4, spec 03d |
| `PUSH_MIN`, `PUSH_MAX` | -40, 85 °C | H12 |
| `PUSH_JUMP` | 10 K | spec 05b, 11, no. 9 |
| `CURVE_HOLD` | 4 h, as in Hybrid (spec 04) | 8.4 |
| `CURVE_SUBSTITUTE` | 0 °C | 8.4 |
| `INTEGRAL_REPEAT` | 1 h | H14 |

## 9. Differences

**Open ancestor** [W, https://github.com/diyless/esp32-wifi-thermostat, MIT]:

| Point | Open sketch | 3.0.0 |
|---|---|---|
| gains | Kp 30, Ki 0.02 | 30, 0.01, adjustable |
| time step | measured, multiplied into the integral | none, one step per pass |
| start of the integral | 0 | 30, or restored |
| anti-windup | the step is undone when the output leaves 10..80 | the integral itself is limited to 10..cap |
| room filter | none | 4.3 |
| flow setpoint sent | whole degrees | 1/256 degree |
| CH and DHW enable | switches only | mode, `flow` > 10, link |
| negative or missing sensor value | 0 | 4.2 |
| algorithms | PI | PI, curve, constant, Hybrid, manual |

**2.2.3**: the built-in sensor reports "good" from the first contact there too, and does not check the range of a reading [C 0x4203cff0 of 2.2.3]. Nothing else was compared. 3.0.1.alpha and 1.10.1 were not compared.

## 10. Open questions

- H3, H4 and H20 were proven with a simulated AHT20. A restart of a real unit with the built-in sensor should show 0.0 °C for about 5 s in the MQTT or web values. Worth one look at the test unit (read only).
- [?] That a restart was the cause of report K08 is a guess; the report does not mention one.
- Which boilers send a steady, zero or invalid ID 27 is not known (K06).
- BLE rules in 4.2 were read, not run here (run in spec 05b).
- Whether the unset variable behind `ierr` (spec 03c, H4) can be NaN and so trigger H13 was not checked. NaN and infinity as text are refused for the pushed value (MQTT, REST) and for the integral message.
