# 02 STM32 link and OpenTherm traffic

Firmware 3.0.0. Evidence tags as in `specs/README.md`. [E] = run in the emulator, see `specs/vectors/02-*.json`; [C] = read in the machine
code, with the address. Section 9 lists what we should do differently, section 11 what is not known.

## 1. Purpose

The ESP32 does not drive the OpenTherm line. An STM32 on the same board does the bit timing. The ESP32 sends it complete 32-bit words over a
UART and gets back the boiler's word and a status byte. This part of the firmware

- moves words and sensor data over the UART (link layer, sections 4.1 to 4.4),
- decides which data ID to ask next, builds the word, evaluates the answer (OpenTherm manager, 4.5 to 4.11),
- learns which data IDs the boiler supports, and detects a lost boiler.

The control pass (section 4.10) lives in the same task. What it computes (PID, curve, limits) is spec 01, Hybrid is spec 04.

## 2. Inputs and outputs

| In | From |
|---|---|
| CH enable, DHW enable, manual mode and setpoint, cooling mode, DHW setpoint, CH max, modulation limit and its repeat option, member ID, algorithm | settings (specs 01, 03) |
| room setpoint, room temperature or "unknown", outside temperature | thermostat manager (spec 01) |
| two flags of the Hybrid algorithm | spec 04 |
| boiler words, STM32 sensor values | UART |

| Out | To |
|---|---|
| OpenTherm words | boiler, through the STM32 |
| boiler values (section 4.9) | control, web page, MQTT, telemetry, display |
| external temperature and light value | sensor choice (spec 01), display (spec 05) |
| connection state, error statistics, capability map | web page, MQTT |

## 3. State

These names are also used in the vector files. "Start" is the value after a restart, before settings are applied [E]. Integers are unsigned
8 bit unless noted. Times are milliseconds since boot, 32 bit, and wrap. We take all differences modulo 2^32; the original does not everywhere (9.1, D1).

| Name | Start | Meaning |
|---|---|---|
| `master_id` | 255 | member ID sent in ID 2, from the settings |
| `ch_enable`, `dhw_enable` | 1, 1 | from the settings (heating mode, DHW switch) |
| `manual`, `manual_setpoint` | 0, 10.0 | fixed flow setpoint instead of a control algorithm |
| `algorithm` | 0 | 0 PID, 1 weather curve, 2 on/off, 3 Hybrid |
| `cooling_mode` | 0 | thermostat is in cooling mode |
| `room_target`, `room_filtered`, `room_known` | 0, 0, 0 | target in use, filtered room temperature, filter has started |
| `flow` | 10.0 | flow setpoint; 10 or less means "no heating" |
| `dhw_setpoint` | 60.0 | °C |
| `ch_max` | 0 | user's maximum flow setpoint, 0 = none |
| `max_modulation`, `id14_loop`, `id14_sent` | 100, 0, 0 | modulation limit in %, repeat for ever, times sent |
| `boost_end`, `boost_temp` | 0, 60.0 | DHW boost: end time (0 = none), temperature |
| `hybrid_ch` | 0 | Hybrid asks for heat although heating is disabled |
| `hybrid_feedback`, `hybrid_heating_limit` | 0, 0 | Hybrid works without outside temperature; Hybrid's summer limit is active |
| `cooling_call`, `cooling_level`, `cooling_level_sent`, `cooling_changed` | 0 | cooling request, level in %, level last sent, time of the last change (0 = never) |
| `fault`, `ch_active`, `dhw_active`, `flame`, `cooling_active`, `ch2_active`, `diagnostic` | 0 | boiler status bits |
| `last_status` | -1 | last status byte received, signed 16 bit |
| `t_boiler`, `t_return`, `t_dhw`, `t_dhw2`, `t_outside`, `pressure` | 0.0 | floats |
| `t_exhaust` | 0 | signed 16 bit |
| `modulation` | 0 | % |
| `fault_flags`, `oem_fault` | 0 | from ID 5 |
| `max_tset`, `ch_upper`, `ch_lower`, `dhw_upper`, `dhw_lower` | 80, 80, 30, 70, 30 | boiler limits |
| `capacity`, `min_modulation` | 0, 0 | kW, % |
| `burner_starts`, `burner_hours` | 0, 0 | 16 bit |
| `member_id`, `product_type`, `ot_version` | 0, 0, 0.0 | boiler identity |
| `dhw_present`, `control_type`, `cooling_supported`, `dhw_config`, `low_load` | 1, 0, 0, 0, 0 | from ID 3 |
| `dhw_writable`, `max_writable` | 1, 1 | from ID 6 |
| `override`, `override_last`, `override_count`, `override_cancelled`, `override_function` | 0.0, -1.0, 0, NaN, 0 | remote room setpoint |
| `seen`, `last_valid` | 0, time of setup | an answer was ever accepted; time of the last accepted answer |
| `repeat`, `first_failure` | 0, 0 | repeat the last word; since when |
| stored word | 0 | the word sent last. A failure reported before the first word therefore sends `00000000` first (ID 0, everything off), then the schedule starts [E] |
| `caps` | all P | capability of 18 data IDs, with a failure counter each (4.7) |
| `sent`, `not_initialised`, `parity_errors`, `other_invalid`, `timeouts` | 0 | counters since boot, 64 bit |
| `pid_min`, `pid_max`, `pid_integral` | 10, 80, 30.0 | belong to the PID (spec 01), changed here by IDs 49 and 57 |
| time of the last control pass | time of setup | so the first pass without a target change comes 1000 ms after setup |

## 4. Behaviour

### 4.1 Start-up of the link

In this order [E] (`02-link.json`, `startup`; numbers follow ESP-IDF 5.5):

1. UART 1: 200000 baud, 8 data bits, no parity, 1 stop bit, no flow control, APB clock. TX = GPIO 12, RX = GPIO 11. RX and TX buffers 256
   bytes each, no event queue.
2. GPIO 13 (STM32 reset): open-drain output, high (released). GPIO 44 (STM32 BOOT0): output, low.
3. Light sleep: UART wake-up threshold 3 and wake-up by UART 1; the sleep pin configuration is switched off for GPIO 12 and 11; pull-up on
   GPIO 11; wake-up on low level at GPIO 11; an interrupt on its falling edge.

There is **no reset pulse** at start-up [E]: only "released" is ever written to the reset pin. After a restart of the ESP32 alone (web page, crash, watchdog) the STM32 therefore
keeps running in whatever state it is in: ESP-IDF restarts only the processor cores and leaves the pin outputs alone [W, ESP-IDF 5.5 `system_internal.c`]. After a power cut both chips start new. Then the pin
becomes an output (step 2, first call) before the high level is written (second call), so reset may be low for some microseconds [?]. The open component pulses the reset line at every start [W, V05].

On its first pass the receive loop sends one "status request" [E]. The answer is accepted and ignored [C 0x42121448]; nothing depends on it. **Ours (F15):** asked again after every start of the STM32's program, and the answer is shown on System; nothing depends on it either.

### 4.2 Frames

All frames, both directions [E]:

    A0  id_hi id_lo  p0_hi p0_lo  p1_hi p1_lo ...  c c c c  60

Each byte is sent as two bytes with the value of its high and its low nibble (0 to 0F). `c c c c` is the place of a 16-bit checksum. The ESP32
always sends four zero bytes there and never looks at the four it receives. Multi-byte fields are little-endian.

| ID | Direction | Payload |
|---|---|---|
| 1 | to STM32 | status request: 1 byte, 0 |
| 2 | from STM32 | status answer, 7 bytes: CPU version, firmware version, board revision, uptime u32 [names W, open component]. Ignored |
| 3 | from STM32 | sensors, 10 bytes: boiler status u32 (ignored), temperature float, light value u16 |
| 4 | to STM32 | OpenTherm request, 4 bytes: word u32 |
| 5 | from STM32 | OpenTherm answer, 5 bytes: word u32, status byte |
| 100 | from STM32 | start of a stream (4.3); nobody uses it in 3.0.0 |

Status byte: 0 not initialised, 1 success, 2 invalid, 3 timeout [E for the effect; names W, `ihormelnyk_opentherm_library`]. The open component
also knows ID 6 (log text). 3.0.0 has no handler for it, so it is dropped [E].

### 4.3 Receiver

State: waiting or inside a frame, list of up to 64 nibbles, streaming yes/no. For each byte:

- Waiting: 0xA0 starts a frame (empty list). Everything else is dropped.
- 0x60 inside a frame: the frame ends. If not streaming, evaluate it (below). Then wait again, streaming off. Every end of a frame, also by a bad byte, ends the streaming [E].
- 0xA0 inside a frame with an empty list: dropped.
- Any other byte above 0x0F, also 0xA0 when the list is not empty: the frame is dropped and the receiver waits. The new 0xA0 does **not** start a
  frame, so after a lost stop byte the next frame is lost too [E].
- 0x00 to 0x0F: append. If 64 nibbles are already stored, drop the frame and wait.
- When the list reaches two nibbles: if streaming, hand the byte to the stream consumer and empty the list. Otherwise, if the byte (the ID) is 100,
  start streaming and empty the list.

Evaluate: the number of nibbles must be even and at least 8. The first two are the ID, the last four the checksum (ignored), the rest the payload.
If the ID has a handler and the payload has exactly its size, call the handler. Otherwise drop the frame silently. The "list too long" rule
cannot be told apart from "wrong size" in the vectors, because no valid frame is that long.

The loop reads up to 64 bytes at a time without waiting. It is called from the main loop (spec 05) [C 0x4200f1a1].

### 4.4 Sending, adapter, light sleep

**Send** [C 0x42029e98, 0x4202a034; bytes E]: take the send mutex (waits at most 50 ms, then goes on without it), hold the "stm32-tx" lock against light
sleep, write the frame, wait at most 100 ms for the last byte, release both. While an STM32 update runs, nothing is sent or received.

**Adapter** between link and OpenTherm manager [E for the timing, `02-polling.json`]. States: idle, waiting, pause.

- Send a word: waiting, deadline = now + 2000.
- An answer frame (ID 5) arrives, in any state: pause, deadline = now + 100; then the word and status go to the manager at once.
- Tick (start of each pass of the manager's exchange, 4.5): if a deadline is set and has **passed** (now is later, not equal): go to idle, clear the deadline. If the state was
  waiting, log "No OT response from STM". The manager is not told. A pending word is therefore dropped, not repeated, and not counted.
- "Passed" must be decided on the difference modulo 2^32, as a signed number. The original compares the two numbers directly, which fails when the counter wraps (9.1, D1).
- State and deadline change together, in one task. In the original two tasks write them without a lock, which can end the link for good (B131).

**Light sleep on receive** [E, `rx_lock`]: a falling edge on the receive line takes the "stm32-rx" lock and sets a deadline 10 ms later, unless a deadline is
already set. A stop byte (0x60) in the data clears the deadline and releases the lock, also if it was not taken (harmless). The receive loop releases it
when the deadline has passed. The original compares directly here too; at the wrap the lock can stay until the next stop byte, which is harmless.

### 4.5 One pass of the OpenTherm task

The task runs for ever [C 0x4202bd18]; its body is [E]:

1. Remote override and target (4.11). `changed` = the target moved by more than 0.1.
2. *Due* = at least 1000 ms since the last control pass.
   - Room temperature known, and due or `changed`: note the time, run the control pass (4.10), then the cooling step (4.10).
   - Room temperature unknown: if due, note the time. If due or `changed`, run **only the cooling step**, with the old `room_filtered`.
3. Tick the adapter. If it is idle:
   - If `repeat` is set and now - `first_failure` <= 60000: send the **stored word again**, unchanged. The schedule does not move.
   - Otherwise clear `repeat`, build the word for the next ID (4.6), send it, then choose the next ID (4.8).
   - In both cases count `sent`.
4. Sleep. If the adapter is waiting: w = 100, else w = min(`last_valid` + 500 - now, 500). Then sleep min(w, last control pass + 1000 - now, 500).
   All values are unsigned 32 bit: a time in the past becomes a huge number and the other limit applies.

So a word goes out 500 ms after the last accepted answer, but also at each control pass if the link is idle by then. With answers after 100 ms this gives
words at 0, 600, 1000, 1600, 2000 ms: two per second. With answers after 700 ms it is one per second.

### 4.6 Words the thermostat sends

Word: bit 31 parity (total number of ones even), bits 30..28 message type, 27..24 zero, 23..16 data ID, 15..0 data. READ = 0, WRITE = 1; the
word builder treats every other type as READ [E].
Data f8.8 = value x 256, rounded to nearest, halves away from zero, lower 16 bits. NaN, +infinity and values from 2^23 up give FFFF; -infinity and values of
-2^23 and below give 0000 [E]. HB, LB = high and low data byte.

| ID | Type | Data |
|---|---|---|
| 0 | READ | HB = status bits below, LB = 0 |
| 1 | WRITE | `flow` f8.8 |
| 2 | WRITE | HB 0, LB `master_id` |
| 7 | WRITE | HB `cooling_level`, LB 0; sets `cooling_level_sent` |
| 14 | WRITE | HB `max_modulation`, LB 0; adds 1 to `id14_sent` unless `id14_loop` |
| 16 | WRITE | `room_target` f8.8 |
| 24 | WRITE | `room_filtered` f8.8 |
| 56 | WRITE if `dhw_writable`, else READ 0 | HB = `boost_temp` while a boost is active, else `dhw_setpoint`, cut to whole degrees, low 8 bits (-5 gives FB); NaN and values from 2^32 up give FF, -2^31 and below 00 [E]; LB 0 |
| 57 | alternates, first READ | every second time WRITE with HB = `ch_max`, LB 0, if 0 < `ch_max` <= `ch_upper` and `max_writable`; READ 0 otherwise |
| 124 | WRITE | 0x0433 |
| 126 | WRITE | 0x0101 |
| others | READ | 0 |

Status bits of ID 0 [E, all combinations in `02-status-flags.json`]. "Lost" is defined in 4.12.

| Bit (of HB) | Meaning | Set when |
|---|---|---|
| 0 | CH enable | (`ch_enable` or `hybrid_ch`) and `flow` > 10 and not lost |
| 1 | DHW enable | `dhw_enable` and `dhw_present`; stays set when lost |
| 2 | cooling enable | `cooling_mode` and `cooling_call` and `cooling_supported` and not lost |
| 3 | outside temperature compensation | not `manual`, and algorithm 1, or algorithm 3 with `hybrid_feedback` = 0 |
| 4 | CH2 enable | never |
| 5 | summer mode | 0 if `hybrid_ch`; else 1 if `ch_enable` = 0; else `hybrid_heating_limit` if algorithm 3 and not `manual`; else 0 |

DHW boost [E]: starting one for m minutes sets `boost_end` = max(1, now + m x 60000). It is active while `boost_end` is not 0 and
`boost_end` - now, as a signed 32-bit number, is above 0. It is started by the weekly legionella program (60 min at 60 °C) and by the commands named
`legionella` (specs 03, 05) [C 0x4202c34c, 0x42027d51, 0x42031d81]. The weekly program needs `dhw_writable` and `dhw_upper` >= 60; the commands do not check.

### 4.7 Capability map

For 18 IDs, in this order: 28 27 15 17 18 33 26 32 116 120 14 56 57 127 125 9 100 7. States: **P** probing, **S** supported, **U** unsupported,
**Q** quarantined (answers, but the value is not believable). All other IDs count as supported and are never dropped.

- READ-ACK or WRITE-ACK: failure counter = 0; P becomes S. U and Q stay.
- UNKNOWN-DATAID: unless U, counter + 1; at 3 the ID becomes U. Only an acknowledge resets the counter, so the three need not be in a row in time.
- DATA-INVALID: no effect.
- **U is final**: a U ID is no longer asked. Older versions kept asking [W, V22].

Storage [E `restore`, C 0x4202c34c]: once per hour the settings get two bit masks (bit n = n-th ID of the list; U mask, Q mask) and an identity
= `member_id` x 256 + `product_type`. If the current identity and the stored one are both not 0 and differ, the map is reset to P, the counters to 0 and both
masks are stored as 0. An identity of 0 is not stored. At start-up the masks are loaded (U wins over Q). The load function refuses masks of another
identity, but at start-up the boiler's identity is still 0, so they are always taken. It refuses only if the stored identity and `member_id` are both not 0 and differ; the product
type is not looked at [E, C].

**Health check**, at the start of each control pass, before the calibration step [E `health`]. "Heating" = `flame` and `ch_active` and not `dhw_active`.

1. If heating and ID 28 is not U: samples + 1. If `t_return` <= 0.5: zero + 1. Else if `t_boiler` > 1.0 and |`t_return` - `t_boiler`| < 0.5: mirror + 1.
2. If -40 < `t_outside` < 50 and ID 27 is S: outside samples + 1, keep minimum and maximum (start 999 and -999).
3. If heating starts (it was off in the pass before): rises + 1; if `burner_starts` differs from the value remembered at the last change (start 0): remember
   it, rises = 0. Rises is 8 bit and is not reset by the hour.
4. If not calibrating (spec 04), heating, `max_modulation` < 100 and `modulation` > `max_modulation` + 5: count + 1, and at 5 set `id14_ignored`, which
   stays set until a restart or Hybrid's action `reset`. A `modulation` above 100 counts like any other here (B108). A boiler that obeys but reports its lowest power as more than 5 % is marked too; kept (design decision 28). The count goes on above 5 [E]. Otherwise count - 1, not below 0.
5. `hp_likely` (probably a heat pump) = `cooling_supported`, or `ch_upper` from 1 to 60.
6. Hourly, when more than 3599999 ms have passed since the last time (the first pass starts the clock):
   - samples >= 60: if zero x 10 >= samples x 9 or mirror x 10 >= samples x 9, ID 28 goes from S to Q; otherwise from Q to S.
   - outside samples >= 20 and maximum - minimum < 0.1: ID 27 goes from S to Q. There is no way back [E].
   - rises >= 5: ID 116 goes from S to Q. No way back.
   - Samples, zero, mirror, outside samples, minimum and maximum start again.

### 4.8 Which ID comes next

    wheel = [SLOW, SPECIAL, 0, 25, 1, 17]
    slow  = [3, 2, 49, 57, 15, 124, 126, 6, 48, 56, 26, 32, 14, 28, 24, 16, 18, 27, 33, 5, 116, 120, 127, 125, 9, 100]
    start: phase = START, wheel index = 0, next ID = 3, slow index = 1

After each new word (not after a repeated one), and before its answer is known:

1. Take the wheel entry at the wheel index.
   - A number: that ID.
   - SLOW: take the ID at the slow index and move the index on. If the phase is START and the index is now 9 or more, the phase becomes RUN. After 26 it wraps to
     0. If the ID is U, take the next one, at most 26 tries.
   - SPECIAL: 5 if `fault`; else 7 if (`cooling_mode` or `cooling_level_sent` is not 0) and `cooling_supported` and ID 7 is not U; else none.
2. In phase RUN move the wheel index on, after 5 back to 0. In phase START it stays, so the first nine words are 3, 2, 49, 57, 15, 124, 126, 6, 48.
3. If there is no ID, or it is 14 while `id14_loop` is 0 and `id14_sent` is 3 or more: go to 1. A skipped ID 14 is not replaced by another slow ID.

In RUN a round is 0, 25, 1, 17 and one slow ID, about 2.5 s. All slow IDs take about 65 s if the boiler knows them all.
`id14_sent` is set to 0 when the limit (cut to at most 100) or the repeat option changes [C 0x42120de0, 0x42120dfc].
Nothing special is sent when a lost boiler comes back: the schedule simply goes on.

### 4.9 Answers

An answer is **accepted** if its parity is even and its type is 4 to 7 (READ-ACK, WRITE-ACK, DATA-INVALID, UNKNOWN-DATAID). The status byte is not
checked for this. Every accepted answer, also UNKNOWN, sets `seen` = 1 and `last_valid` = now. The ID need not be the one that was asked. Values are taken from
READ-ACK and WRITE-ACK alike, except where noted. [E] `02-responses.json`.

| ID | Effect | Used by |
|---|---|---|
| 0 | LB equal to `last_status`: b0 `fault`, b1 `ch_active`, b2 `dhw_active`, b3 `flame`, b4 `cooling_active`, b5 `ch2_active`, b6 `diagnostic`. Then `last_status` = LB. So a change needs two equal answers in a row, about 2.5 s | display, web, MQTT, Hybrid, health check |
| 3 | HB b0 `dhw_present`, b1 `control_type`, b2 `cooling_supported`, b3 `dhw_config`, b4 `low_load`; LB `member_id` | status bits, cooling, identity |
| 5 | HB `fault_flags`, LB `oem_fault` | web, MQTT |
| 6 | `dhw_writable` = HB b0 and LB b0; `max_writable` = HB b1 and LB b1 | IDs 56, 57 |
| 9 | remote room setpoint, 4.11 | target |
| 15 | if 4 <= HB <= 100 and LB <= 80: `capacity`, `min_modulation`; otherwise both unchanged | Hybrid |
| 17 | `modulation` = HB, no check | web, MQTT, Hybrid (values above 100 ignored there) |
| 18, 25, 26, 27, 28, 32 | `pressure`, `t_boiler`, `t_dhw`, `t_outside`, `t_return`, `t_dhw2` = signed f8.8, no check | web, MQTT; 25 and 28 Hybrid; 27 outside source |
| 33 | `t_exhaust`, signed 16 bit, no check | web, MQTT |
| 48 | `dhw_upper` = HB, `dhw_lower` = LB, no check | web, legionella |
| 49 | `ch_upper` = HB if 11..100, `ch_lower` = LB if 11..100, each on its own; then set PID limits | limits |
| 56 | READ-ACK only: `dhw_setpoint` = HB | ID 56 itself, web |
| 57 | READ-ACK only, HB 11..100: `max_tset` = HB; then set PID limits | limits |
| 100 | `override_function` = LB | 4.11 |
| 116, 120 | `burner_starts`, `burner_hours`, 16 bit | telemetry, health check |
| 125 | `ot_version` = HB + LB / 256 (unsigned) | log only |
| 127 | `product_type` = HB | identity |

IDs 117 to 119, 121 to 123 and all others are neither asked nor evaluated; an answer still counts as a sign of life.
DATA-INVALID on 18, 25, 26, 27, 28 or 32 sets that value to 0. On all other IDs, and UNKNOWN on every ID, the values stay as they were.

PID limits: lower = 10, upper = `ch_max` if 11 <= `ch_max` < min(`max_tset`, `ch_upper`), else that minimum. `pid_integral` is clamped to them.

Users of the values apply their own checks [C]: Hybrid takes `t_boiler` only between 0.5 and 110 and `t_return` only between 5 and 95 with ID 28 in state P or S
(0x42020e28). The outside source needs ID 27 in P or S and -40 < value < 50, not 0 (0x4202bfd4). While the connection is lost, MQTT leaves the boiler values empty
(0x4201c324). Meaning of `fault_flags`: b0 service request, b1 lockout reset possible, b2 low water pressure, b3 gas or flame
fault, b4 air pressure fault, b5 water over-temperature [W, P01, P02].

**After evaluation**, by status byte [E]:

| Status | Counter | `repeat` |
|---|---|---|
| 0 | `not_initialised` | unchanged |
| 2, wrong parity | `parity_errors` | set |
| 2, parity good, type 7 | none | cleared |
| 2, parity good, type 6 | `other_invalid` | cleared |
| 2, parity good, other type | `other_invalid` | set |
| 3 | `timeouts` | set |
| 1 and all others | none | cleared |

Setting `repeat` stores `first_failure` = now only if `repeat` was 0.

**Diagnostic output**: with the serial option each sent word is printed as `T%04lx` and each received one as `B%04lx`, followed by a line feed. Leading zeros of the
8 digits are missing. Two optional queues (log over MQTT, telemetry) get entries of time, word, direction (1 sent, 0 received); times are made strictly
increasing; a full queue drops its oldest entry [C 0x42020264, 0x4201fa44].

### 4.10 Control pass

Order [E `control`, `lost`; C 0x420215d0]: filter the room temperature (first value taken as it is, then filtered = filtered + factor x (new - filtered), one rounding); health
check (4.7); calibration step (spec 04), which gives up when the boiler is lost. Then the raw flow setpoint, first match wins:

1. calibration running: 65;
2. lost: 10;
3. `ch_enable` = 0: 10, except algorithm 3 without `manual`: Hybrid decides, and `hybrid_ch` = 1 if its result is above 10;
4. `manual`: `manual_setpoint`;
5. the algorithm.

Then `flow` = raw value, at least the larger of 10 and the user's minimum, at most the upper PID limit of 4.9 (which wins); an unknown raw value (NaN) gives 10. Details in spec 01.

**Cooling step**, also run without a room temperature (4.5):

- Possible if `cooling_mode`, `cooling_supported`, `room_known`, not `hybrid_ch` and not lost. If not possible: if `cooling_call` was 1, it becomes 0 and `cooling_changed` = now;
  level 0.
- d = `room_filtered` - `room_target`. Off to on: d >= 0.3 and (`cooling_changed` = 0 or more than 299999 ms since it). On to off: d <= -0.2 and more than 179999 ms since
  it. Each sets `cooling_changed` = now.
- Level: 0 when off; when on, d x 0.5 x 100 rounded, at least 20, at most 100.

If the room temperature is **not known**, everything above the cooling step is left out and `flow` keeps its last value [E]. What the rest of the firmware does about a failed sensor is spec 01.

### 4.11 Remote override (IDs 9 and 100)

- Value v = signed f8.8, taken as 0 if below 0 or above 30. If v equals `override_last`: count + 1, at most 3; else `override_last` = v, count = 1. With a count of 3, and v different
  from `override_cancelled`: `override` = v, `override_cancelled` = none. A value equal to `override_cancelled` is ignored until another value has arrived three times. [E]
- In each pass, with a valid own setpoint: if `override` > 0 and bits 0 or 1 of `override_function` are set and the own setpoint differs from the one of the pass before by more than 0.1: `override_cancelled` =
  `override`, `override` = 0. [E]
- Target = `override` if above 0, else the own setpoint. While the own setpoint is unknown the override stays the target, and the last known own setpoint is kept for the comparison [E].

All comparisons with 0.1 use single-precision differences; 21.1 - 21.0 counts as more than 0.1 [E]. The end of the override compares in single precision too (difference > 0.1f); only
"target moved" (4.5, step 1) compares the difference in double precision with 0.1 [E, C 0x42020604].

### 4.12 Loss of the boiler or the STM32

| Rule | Condition | Effect |
|---|---|---|
| **Lost** | now - `last_valid` > 60000 | control pass gives `flow` 10; bits 0 and 2 of ID 0 are 0. The same for all algorithms and for manual mode |
| Connection shown | `seen` and now - `last_valid` <= 1149 | "OK", or "Fault" if `fault`; otherwise "No connection". Only at two places: `otStatus` of `/system-status` and `/system-data`, and the OpenTherm icon of the display [C 0x420218f0, called at 0x42030123 and 0x42015209] |

"Lost" is not an event. Nothing is stored; each user works it out when it needs it [C 0x420210a8]. Users:

| Who | Does |
|---|---|
| control pass (0x420216ba, 0x420218a5) | `flow` 10. Same for all algorithms, manual mode and Mode Off [E `lost`] |
| ID 0 (0x4202129a, 0x420212ca) | CH enable and cooling enable 0, also when the control pass does not run because the room temperature is unknown [E `lost`] |
| cooling step (0x420214a9), calibration (0x420210dd, 0x42021171) | cooling request off; calibration refused or stopped |
| MQTT, web page, Home Assistant action, display text "OT conn loss", telemetry (0x4201adf5, 0x4201c388, 0x42023d2f, 0x4202babf, 0x4202c99b, 0x4202ca39, 0x4202cb58) | show it |

Setup sets `seen` = 0 and `last_valid` = now [C 0x42020549, 0x42020552], and "lost" does not look at `seen`. **So the start counts as an answer for "lost", but not for "connection shown".** The first minute after a start, as long as no answer has come:

| Place | Shows |
|---|---|
| Display, status line; page, `c_error` (same function, 0x4202cb3c) | **not** "OT conn loss"; the next line of the list that applies (05c, 05d) |
| Page and Home Assistant: `c_action`, `w_action`, `action`, `DHWAction` | as with a boiler: `idle` or `off`, not empty |
| MQTT: `OTConnLoss`, `OTConnState`, `ot` in `/avail` | false, true, `online` [E `03-mqtt.json`, "fresh start, nothing received"]; `OTConnState` is only the opposite of `OTConnLoss` |
| Calibration | can be started |
| `otStatus`; OpenTherm icon | "No connection"; not lit |

After 60 s without an answer the first four change to "lost" together. `otStatus` and the icon also change for a moment when a single answer is missing or late: that is the original's behaviour, not a loss.

Nobody restarts the ESP32 or the STM32, and polling goes on [C].

- **Boiler silent, STM32 alive** (status 3): the same word is sent again for 60 s, then the next ID for 60 s, and so on. With a timeout of 1000 ms a word goes out every 1500 ms
  [E]. If ID 0 or 1 was due, its **old content** is repeated. The first ID 0 with CH enable 0 goes out **61 to 308 s** after the last answer, depending on where the schedule stood [E, 66 start times, `tools/re/sim_loss_delay_02.py`].
  A boiler that is really silent cannot hear it anyway. It matters if only the way back is broken.
- **STM32 silent**: every 2100 ms the next ID, no repeats, no error count [E]. The first ID 0 with CH enable 0 goes out 61 to 70 s after the last answer [E]. Nothing resets the STM32: the reset line is only used by the update [C].
- **Back again**: the first accepted answer ends "lost"; the next control pass computes a normal setpoint again.
- **After a restart** `flow` is 10 and `last_valid` is the time of setup. Nothing about the link is remembered over a restart except the capability map. The first ID 0 goes out as the tenth word, about 5 s after the task start.
  CH is only requested if a control pass with a known room temperature came before it. Before a restart nothing special is sent, so the boiler keeps the last request.

Error statistics (`otErrStats`) [E]: four whole percentages, `parity_errors / other_invalid / timeouts / not_initialised`, each count x 100 / `sent` cut down and reduced to 8 bits, as
"0% / 1% / 99% / 100%"; 0 while nothing was sent. The counters run since boot.

**How long the ESP32 is silent towards the STM32.** Important because a boiler may read a quiet OpenTherm line as a closed on/off thermostat, that is as a call for heat, after as little as 5 s [W, P01 and P02 3.5].
What the STM32 puts on the line meanwhile is not known (11.2).

| Situation | STM32 held in reset | No words for |
|---|---|---|
| normal operation | never | at most 1000 ms; 1700 with answers after 1200 ms [E] |
| boiler silent | never | 1500 ms [E] |
| STM32 silent | never | 2100 ms [E] |
| restart from the web page, crash, watchdog | never [E, C] | the start time of the ESP32: not known, to be measured. The first word goes out in the first pass of the task |
| power cut | with the supply | the same |
| STM32 update, its boot loader does not answer | first 110 ms, and 100 ms near the end; the STM32 runs its boot loader in between | 11760 ms, plus the time to close the UART [E `update_without_answer`] |
| STM32 update that works | the same | about 2 s for 1000 bytes, about 28 s for 64 KiB [E with a simulated boot loader that needs 22 ms per page, an assumption; `tools/re/sim_stm_update_02.py`] |
| counter wrap, 49.7 days after a start | never | **for ever**, or until the watchdog restarts the ESP32 (9.1, D1) [E] |

The update is the only place where the ESP32 stops polling on purpose. The OpenTherm task has no handle that anyone could use to stop it [C 0x4202bf85].

### 4.13 External sensor on the STM32

ID 3 [E]: the light value is always stored. The temperature is accepted if it is finite and between -55 and 125 inclusive; then the stored temperature = value + offset. If not, the sensor becomes
invalid and the stored temperature stays. The offset must be finite and between -6.3 and 6.3, otherwise the old one stays.

### 4.14 Updating the STM32 (overview, [C] 0x4202d224, 0x42029e04, 0x42029d7c)

A POST to `/fw-upload-stm` with the raw image, at most 65536 bytes, held in PSRAM. Protocol: the UART bootloader in the STM32's ROM.

1. Stop normal traffic, hold the light sleep lock, pull reset low, close the UART.
2. UART 1 at 115200 baud, 8 data bits, **even** parity, RX buffer 2048. Flash page size 128 bytes.
3. BOOT0 high, 10 ms; reset low 100 ms, high, 500 ms; 500 ms more; BOOT0 low; synchronise. If that fails, try "get ID" in case the bootloader was already synchronised; if that fails too, give up.
4. Commands get, get version, get ID. Results are logged. The get command decides between erase and extended erase.
5. Erase the pages the image needs, write blocks of 256 bytes from 0x08000000, read back and compare.
   The last block is always sent with 256 bytes; behind the end of the file come whatever bytes lie there in memory (0x420391ec, 0x42039e58) [C].
6. Always: BOOT0 low, 50 ms, reset pulse as in 3, UART back to 200000 baud 8N1, normal traffic on. The wake-up threshold of the UART is not set again (05e, section 6) [E].

Safeguards: the size limit only. There is no check that the file is an STM32 image. The web answer is "File uploaded successfully" whatever happened after the upload; errors appear in the log only.

## 5. Timing

| What | Value |
|---|---|
| Control pass | 1000 ms, or at once if the target moved by more than 0.1 |
| Word after an accepted answer | 500 ms, or at the next control pass if the link has been idle for more than 100 ms |
| Poll while waiting for an answer | 100 ms |
| STM32 timeout | 2000 ms (seen at the next pass, 2100) |
| Pause after an answer | 100 ms |
| Repeating the same word | up to 60000 ms since the first failure |
| Boiler lost | more than 60000 ms since the last accepted answer |
| First "CH off" word after a loss | 61 to 308 s (boiler silent), 61 to 70 s (STM32 silent) |
| "Connection" shown | at most 1149 ms since the last accepted answer |
| Receive lock against light sleep | 10 ms, or until the stop byte |
| Send mutex, end of transmission | 50 ms, 100 ms |
| Task | "OT", priority 3, core 1, stack 3072 bytes |

## 6. Constants

Baud rate 200000; pins TX 12, RX 11, reset 13, BOOT0 44; start 0xA0, stop 0x60; 64 nibbles; message IDs 1 to 5 and 100; IDs 124 = 0x0433 (4.2) and 126 = 0x0101; lists in 4.7 and
4.8; "no heating" 10.0; plausible ranges in 4.9; override maximum 30; cooling 0.3, -0.2, 300 s, 180 s, 20 to 100 %; health check 60 and 20 samples, 90 %, 0.5, 0.1, 5.

## 7. Test vectors

All made by `tools/re/gen_vectors_02.py`, which runs the original code of 3.0.0 (emulator `tools/re/xtsim.py`, surroundings `tools/re/otenv.py`). Clock, UART driver, locks and queues are replaced by
simple models. Real timing of tasks, light sleep and the STM32 itself is not covered.

| File | Content |
|---|---|
| `02-link.json` | frames sent, 47 byte streams received (good, damaged, wrong size, stream), sensor values, start-up calls, receive lock, times of an update without an answer |
| `02-ot-frames.json` | words built and taken apart |
| `02-requests.json` | the word for each ID, normal and extreme values |
| `02-status-flags.json` | 512 combinations for ID 0 |
| `02-responses.json` | 276 answers or sequences, with every state change |
| `02-capability.json` | learning, storage, hourly check |
| `02-connection.json` | lost, connected, statistics, boost, override, control pass, cooling; `lost`: 123 combinations of algorithm, mode, loss and room temperature |
| `02-polling.json` | 17 runs of 12 to 480 s: normal, minimal boiler, slow boiler, no STM32, no boiler, interruptions, fault, cooling, hot water off, room temperature and boiler lost together |
| `02-wrap.json` | the millisecond counter wraps: what the original does, and what we must send (the original's own output away from the wrap) |

Conventions: "state" lists only what differs from section 3. "changes" lists every named state that changed. In `02-connection.json`, "set" may include `last_valid`.

## 8. Differences and comparisons

### 8.1 Between versions

- The nine start IDs, the wheel and the order of the slow list are the same from 1.10.1 to 3.0.1.alpha. Up to 2.3.0 beta the slow list ends after ID 5; 3.0.0 adds 116, 120, 127, 125, 9, 100 [C, tables in the
  images].
- New in 3.0.0: capability map, override by IDs 9 and 100, legionella boost [C, texts in the images].
- **Lost boiler.** 2.2.3 also has the 60 s test, but its control pass only writes "communication loss" to the log and goes on, and the CH bit does not depend on it [C, 2.2.3: 0x4202f132, 0x4202ee38]. 3.0.0 sets
  `flow` 10 and CH 0 [E]. The log text is in all images up to 2.2.4.alpha and gone from 2.2.4.alpha2 on; which version brought the new rule was not checked.
- The two wrap faults (9.1, D1) have the same code in 2.2.3 (0x42032980, 0x4202e758), 3.0.0 and 3.0.1.alpha [C]. Older versions were not checked.
- `otErrStats` exists since 2.2.2 [C, texts].
- Against the open component `diyless_esphome-opentherm-t3` [W, V05]: same frames, IDs, baud rate and parser. It pulses reset at start-up and handles a log message (ID 6); 3.0.0 does neither.

### 8.2 Against the published log of a 2.2 build [W, V22]

The simulated boiler answers after 239 ms, the median of the log (`02-polling.json`).

| | Log, 2.2 | 3.0.0 [E] |
|---|---|---|
| order | 0, 25, 1, 17, then one of 20 slow IDs, same order | the same, 26 slow IDs |
| cycle | 3.3 s | 3.26 s |
| all slow IDs once | 67 s | 85 s; 65 s for 20 IDs |
| pause after an answer | 500 ms | 500 ms, shorter when a control pass comes first |
| constants of IDs 2, 124, 126 | 0x00FF, 0x0433, 0x0101 | the same |
| unsupported IDs | asked for ever | dropped after three UNKNOWN answers |

### 8.3 Against `docs/research/opentherm.md`

Frame layout, parity, message types, number formats and all example frames of that document agree with 4.6 and 4.9. Differences:

| Point | Specification or advice | 3.0.0 |
|---|---|---|
| longest time between words | 1.15 s | kept in normal operation; 1.5 s with a silent boiler, 2.1 s with a silent STM32, 1.7 s if the boiler needs 1200 ms |
| ID of the answer | compare with the request | not compared |
| UNKNOWN-DATAID | drop after three in a row | three without an acknowledge in between, over any time |
| ID 100 | byte unclear, use both | low byte only |
| ID 2, member ID | 0 if none | 255 by default |
| ID 3 bit 4 (`low_load`) | 1 = the master must **not** switch the pump or run low-off | stored, no user found in this area |
| ID 0 bit 5, summer mode | new in 2.3, reserved in 2.2 | sent to every boiler |
| ID 14, 56, 57, 7 | f8.8 | whole numbers only |
| message type INVALID-DATA | allowed for unknown values | never sent; an unknown room temperature is sent as the last filtered value |
| f8.8 in the common library [W, P05] | cut to 0..100 and truncated | signed, rounded to nearest, no limit |
| IDs 48, 49 | signed bytes | unsigned; no difference in 0..127 |

## 9. Defects in the original

Verdicts as in `docs/decisions/0003-defects-of-the-original.md`. K numbers: `docs/research/known-bugs.md`. "Proven" is about what the thermostat sends. What a boiler or the STM32 makes of it cannot be shown here.

### 9.1 Faults we do not copy

| ID | What 3.0.0 does | Verdict | We do |
|---|---|---|---|
| **D1** | **The link does not survive the wrap of the millisecond counter, 49.7 days after a start.** With an answering boiler all 2970 start times tried ended in one of two ways, `02-wrap.json`. (a) **Silent**: the pause deadline (4.4) lies just below 2^32 and "deadline < now" is never true again. No word is sent any more; nothing was sent in 6 simulated hours, and the comparison stays false for another 49.7 days. The last ID 0 can carry CH enable 1. The control knows that the boiler is lost, but its "off" never leaves the ESP32. 10 to 75 % of the start times, depending on the answer time. (b) **Time stamp loop**: the log time (4.9) is made larger than the last one by counting up by one, about 4 x 10^9 steps of 8 instructions, with interrupts masked. The interrupt watchdog, which is switched on (0x42005514), should then restart the ESP32 | (a) **Proven**. (b) loop **Proven**, restart by the watchdog **Explained**, not run | all deadlines by signed difference; "no deadline" is a flag, not the value 0 (in the original a deadline that comes out as exactly 0 leaves the adapter in "pause" for good [E]); log time = max(now, last + 1), also by difference. Must send what `required_sent` says |
| **K15** | ID 56 is written with the DHW setpoint while hot water is off: neither the word nor the schedule looks at `dhw_enable` (`02-polling.json`, "hot water switched off"). ID 0 bit 1 is 0 at the same time, which is the correct way to say "off" | **Proven** for what is sent. That a boiler heats water because of it is only reported | leave ID 56 out while `dhw_enable` = 0 and no boost is active, in the way ID 14 is left out (4.8, step 3). Do not read it instead: the answer would overwrite the user's setpoint. If the last word written was a boost value, the own setpoint is written once more after the boost, also with hot water off, until WRITE-ACK, at most 3 times; otherwise the boiler keeps 60 °C |
| D2 | ID 27 and ID 116 never leave quarantine, not even over a restart. An outside value that moves less than 0.1 K in an hour is enough. This is one cause of K06 (spec 01, 8.1) | **Proven** (`02-capability.json`, `health`) | no quarantine for a steady value, for both IDs. Q bits of these two IDs in a loaded `capQuar` are ignored, otherwise a unit that ran the original stays blocked. A constant 0.0 of a boiler without a sensor: spec 01, 8.4 |
| D3 | `flow` keeps its last value while the room temperature is unknown and the boiler is there; heating can go on without control (`control`) | **Proven** for this function. When the rest of the firmware lets it happen: spec 01, H2 and H4 | the input is always defined by spec 01, 8.4: without a room value `flow` is 10, or the setpoint of manual mode or fail-safe. ID 24 is left out until the first room value |
| D4 | A limit in ID 57 is written only while 1 <= `ch_max` <= `ch_upper`, otherwise ID 57 is only read. After "50" and then "none" the boiler keeps 50, reads back 50, and cap stays 50. After `ch_max` 10 it keeps 10 °C | **Proven** with a simulated boiler that stores the value [E, C 0x420212d8] | when a limit that we wrote is removed or rises above `ch_upper`, or when the boiler reports 1 to 10 (left over from `ch_max` 10; a reported 0 is no limit and changes nothing): write `ch_upper` with ID 57 until WRITE-ACK, at most `LIMIT_WRITE_TRIES` (3) times. Never otherwise: the boiler's own setting may protect a floor heating. The limit that was written last is stored at once under `capChLimit` (u8, 0 = none, not part of the backup file) until the boiler has acknowledged `ch_upper`. After a start without a user limit it is undone in the same way if the boiler's first READ-ACK to ID 57 says exactly this limit; if it says another one, the stored one is forgotten. Another boiler (4.7): forgotten. A reset of the settings leaves it, because the reset removes `ch_max` too |
| D5 | A boiler that has been silent for 49.7 days counts as present again for 60 s, because the age is a 32-bit difference: `flow` and CH enable are set as if it answered | **Proven** [E, C 0x420210a8] | once lost, lost until the next valid answer |
| D6 | ID 14 with `id14_loop` = 0 counts words when they are built (4.6). While the boiler is silent the three are used up after 4 h 55 min, with a silent STM32 after 10 min, and the boiler never gets the limit | **Proven** [E] (B145) | `id14_sent` goes up when the boiler has answered an ID 14 word (WRITE-ACK, UNKNOWN or INVALID), or has ignored it while it answered the words directly before and after (as for D4). At most 3, as the original |
| D7 | The hot-water setpoint is not limited to the range of ID 48, though the release notes say so; the range is stored without a check | **Proven** [E `02-responses`, C 0x420212d8]; corrected in 3.0.1.alpha (B146) | a range counts only if 0 <= LB < HB <= 100 as signed bytes, HB > 30 and LB <= 60; otherwise `dhw_upper` and `dhw_lower` stay as they are. Once a range has counted, the value of ID 56 (setpoint or boost, after B82) is limited to it before it is cut to whole degrees. The stored setpoint does not change |

### 9.2 Reported faults without a cause here

| Item | Verdict | Reason |
|---|---|---|
| K01, link lost and the boiler goes on heating | **Refuted** for 3.0.0, except for D1 | Every ID 0 built more than 60 s after the last answer has CH enable 0, for every algorithm, manual mode and an unknown room temperature; `flow` is 10 as soon as a control pass runs (`lost`, `02-polling.json`). A repeated older ID 0 can carry CH enable 1 until 60.5 s [E, 660 runs]. 2.2.3 did not do this (8.1), so the vendor's statement fits. Copy the rule. Two remarks: the first such word can take up to 308 s (4.12), and D1 (a) ends exactly in the reported picture. But D1 needs 49.7 days without a restart, and most reports speak of weekly events or a few per year, so it is not their explanation |
| "A silent line explains K01" | **Unproven** | Against it: in an ordinary loss the ESP32 never falls silent, it sends a word every 1.5 to 2.1 s. For it: nothing in the code. Only D1 (a), a restart and an update silence the ESP32. What the STM32 does then is unknown |
| K61, link lost until a power cut; a restart from the web page does not help | cause **Unproven** | In the ESP32's program none was found: the adapter leaves "waiting" after 2 s and "pause" after 100 ms, whatever the STM32 sends, except at the wrap (D1) and in the rare race of B131; a restart ends both. **One possible cause is in the wiring:** while the ESP32 is in light sleep, GPIO 44 (BOOT0) and 13 (reset) are not driven [C 0x420070e8; also in 3.0.1.alpha]. If the STM32 resets in that moment it could start its boot loader, and a restart of the ESP32 would not end that. Not shown; impossible if the board has a pull-down on BOOT0 (bench tests B20, B21). Ours: `../docs/features/F13-boiler-chip-restart.md` |
| "K61 is a counter wrap" | **Refuted** for the ESP32 | D1 is real, but all of it lives in the ESP32's memory and clock, and a restart clears both. The reports say that a restart does not help. A wrap inside the STM32 is possible and cannot be checked: we have no image of it. |
| T3 no. 50 (3.0.0), link lost after "about 50 days" [V02#50] | the loss fits **D1**, the rest does not | Last restart on 5 September, link lost on 25 October 2026 at about 02:15 UTC (worked out from "noticed around 9:00, failure active for 5 h 45 min"): 49.1 to 50.2 days, D1 needs 49.71. Against it: a restart from the page did not help, a power cut did, and D1 does not explain that. The clocks also changed that night, at 01:00 UTC; the link does not use the local time |
| K61, why a restart does not help | **Explained** | Nothing resets the STM32 except the update (4.1, 4.12). If it hangs, only a power cut ends it. This explains the missing cure, not the hang |

### 9.3 Oddities we copy

No harm shown, so the original behaviour stays (decisions 0003, 0008), except where a line says "not copied". Counting them for diagnosis is allowed.

1. While the boiler is silent the old word is repeated, also ID 0 and 1 (4.12). Building them again would be a deviation without a proven fault, so: as the original.
2. The checksum of the UART frames is sent as 0 and never checked. OpenTherm parity covers only the word, not the status byte or the sensor values.
3. Answers to another ID and late answers are accepted and count as a sign of life.
4. An STM32 that stops answering is neither counted nor shown as such.
5. A data ID stays unsupported for ever after three UNKNOWN answers.
6. DATA-INVALID turns temperatures and the pressure into 0. **Not copied:** we do: "no value" (`null` for the web and MQTT) until the next READ-ACK. Outside temperature: spec 01, 8.4. For it one more thing is kept: that this boiler has once answered ID 27 with a value other than 0.0. Stored at once under `capOutSeen` (bool, default false, not part of the backup file), loaded with the masks of 4.7, cleared with them when the boiler's identity changes.
7. Percentages in the statistics are cut to 8 bits, but cannot pass 100: no effect. Diagnostic lines lose leading zeros. **Not copied:** we do: always 8 digits, serial and MQTT.
8. After 50 ms without the send mutex the frame is sent anyway; two frames could mix.
9. The web page reports a successful STM32 update whatever happened. **Not copied:** we do: answer with the real result. Any file up to 64 KiB is written: as the original.

A reset pulse for the STM32 at start-up would be a deviation too, so there is none, as in the original. In its favour: the vendor's open component does it [W, V05], and it would make a restart cure a hanging STM32. Against it: the line state during
the pulse is unknown. If the bench test (11.2) gives a reason for it, it is decided then.

## 10. Notes for the build

- Keep the link layer, the schedule and the evaluation free of hardware calls: bytes, words and "now" go in, bytes, words and state come out. All vectors can then run on a PC.
- Use single-precision floats, and fused multiply-add for the room filter.
- Tests with a clock that starts shortly before 2^32 belong to the normal test run (`02-wrap.json`).
- `id57` alternation and the last log time are global in the original, not per object. This matters only if there is more than one instance.

## 11. Open questions

1. [?] Does the STM32 fill in the checksum of its frames, and does it check ours? Record the UART of a real unit.
2. [?] **What does the STM32 put on the OpenTherm line when the ESP32 is silent?** Bench test, on a boiler simulator or a resistor load, **not on the test unit's boiler**. Record the line voltage, the frames on the line and both UART
   directions together, at least 1 ms resolution, 10 minutes each:
   - a. ESP32 running normally, last ID 0 with CH enable 1. Then stop the words (hold the ESP32 in reset; test firmware that stops sending): does the STM32 repeat the last frame, send its own, idle at the low level, or open the line? After what time?
   - b. the same with CH enable 0 as the last word;
   - c. restart from the web page, and a crash: time from the last to the first word;
   - d. GPIO 13 low (STM32 in reset) for 110 ms and for 10 s; BOOT0 high and reset (boot loader running): line voltage;
   - e. power cut and return: the first 10 s; is GPIO 13 low between the two start-up calls, and for how long?
   - f. boiler side unplugged and plugged in again; line shorted.
   - **Pass**: no phase of 5 s or more with the line at the low level and no valid frame, and no repeated CH enable 1 for more than 60 s. If it fails, the ESP32 has to send "CH off" before every planned silence and keep every silence short.
3. [?] After which time does the STM32 report a timeout? The vectors assume 1000 ms, the open component uses 800 ms for its own timer.
4. [?] Which status byte comes with DATA-INVALID and UNKNOWN answers? The author's library calls both "invalid" (2). The effect of 1 and 2 differs only in the error count and is in the vectors.
5. [?] Is reset really low for a moment after a power cut (4.1)? See 2 e.
6. [?] Does the STM32 have a counter that wraps, or another state that only a power cut ends (K61)? A run of more than 50 days on the bench, or a unit in that state, would tell: pulse GPIO 13 and see whether the link returns.
7. [?] Digits that OpenTherm Monitor expects in the diagnostic lines.
8. [?] What a stream (ID 100) is for. The image has a text for a function that sends one, but no code that uses it was found.
9. Start time of the ESP32 until the first word: see 2 c.
