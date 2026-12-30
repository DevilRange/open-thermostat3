# OpenTherm for a room thermostat (master)

Written for whoever implements or checks frames, polling and the boiler model. Own words; facts cite IDs from `docs/sources.md`.
The thermostat is the **master**, the boiler is the **slave**. Read 2026-12-29.

**On the specification.** The association gives the protocol to members only [P04]. Copies of version 2.2 [P01] and 4.2 [P02] are
public on third-party sites and were read here for facts. They are copyrighted: do not commit, quote at length or redistribute them. Do not
use the OpenTherm name as a compliance claim or use the logo; what the association allows here was not researched.

**Who does what on this board.** The line itself is driven by the STM32 (see specs/02). Sections 1 and 5 matter for judging what the
STM32 does and for the failure cases; sections 2-4 and 6-9 matter for our code.

## 1. Read this first: a silent line can mean "heat"
- Every heating boiler must treat **short-circuited terminals as a heat demand**, within 15 s, so an on/off thermostat works [P01 3.5, P02 3.5].
- The boiler may detect the short in software: line in the low-voltage state and **no valid frame for at least 5 s** [P01 3.5, P02 3.5].
- The idle level that a master puts on the line between frames is that same low-voltage state [P01 3.2, P02 3.2].
- Consequence (our conclusion, not a quote): a master that keeps the line powered at idle but stops sending can look like an on/off thermostat
  that calls for heat, at whatever flow temperature the boiler is set to. This touches safety requirement S3.
- To be answered by Analysis and later on the bench: what does the STM32 put on the line when the ESP32 is silent, resets, or is being
  flashed? Safe answers are: it keeps sending frames with CH enable = 0, or it opens the line (high impedance).
- Users reported boilers that kept heating for days after a lost OpenTherm link (`known-bugs.md`, K01). This mechanism would explain it, but that is a guess, not a finding.
- "No heat" must therefore be **sent** (ID 0 with CH enable = 0), not implied by silence.

## 2. Frame
34 bits on the wire: start bit `1`, 32 frame bits, stop bit `1`; most significant bit first [P01 4.2, P02 4.2]. Wikipedia gives 0 for start and
stop [P08]; both specifications and the library [P05] say 1, so 1 is right.

| Bits | Field | Notes |
|---|---|---|
| 31 | parity | makes the number of ones in all 32 bits even |
| 30-28 | message type | table below |
| 27-24 | spare | send 0 |
| 23-16 | data ID | 0-127 defined by the protocol, 128-255 test and diagnostics (maker-specific) |
| 15-0 | data value | HB = bits 15-8, LB = bits 7-0 |

| Type | Master to slave | Type | Slave to master |
|---|---|---|---|
| 0 | READ-DATA | 4 | READ-ACK |
| 1 | WRITE-DATA | 5 | WRITE-ACK |
| 2 | INVALID-DATA (master knows the value is bad) | 6 | DATA-INVALID (ID known, value not available or refused) |
| 3 | reserved | 7 | UNKNOWN-DATAID (ID not supported) |

[P01 4.2, P02 4.2]

A conversation is one master frame and one slave reply with the same data ID; there is no slave-initiated traffic [P01 4, P02 4].
A frame with any error (bit timing, parity, start/stop) is dropped without a reply or correction; the master repeats the conversation at
its next scheduled moment [P01 4, P02 4].

Bit coding on the wire is Manchester (bi-phase-L): `1` = active then idle, `0` = idle then active, 1000 bit/s, 900-1150 us between mid-bit
transitions [P01 3.3, P02 3.3].

## 3. Data formats
| Format | Meaning | Example |
|---|---|---|
| flag8 | 8 single bits, bit 0 = least significant | |
| u8, s8 | 8-bit unsigned / two's complement | |
| f8.8 | signed 16-bit two's complement, value = raw / 256 | 21.5 = `0x1580`; -5.25 = `0xFAC0` (both from the specification) |
| u16, s16 | 16-bit unsigned / two's complement | |

Unused bits and bytes are sent as 0 and ignored by the receiver [P01 5.1, P02 5.1].

Rounding of f8.8 is not defined. The common library truncates and clamps to 0..100 [P05], which is wrong for negative temperatures (IDs 16, 24,
27). For P1 parity copy what the original does, per ID.

### Example frames (own calculation, parity checked by script; not from a document)
| Frame | Meaning |
|---|---|
| `00000300` | READ-DATA ID 0, CH enable + DHW enable |
| `00000000` | READ-DATA ID 0, everything off |
| `10013C00` | WRITE-DATA ID 1, 60.0 C |
| `900E6400` | WRITE-DATA ID 14, 100 % |
| `10101580` | WRITE-DATA ID 16, 21.5 C |
| `9018FAC0` | WRITE-DATA ID 24, -5.25 C |
| `80190000` | READ-DATA ID 25 |
| `4000010A` | READ-ACK ID 0, master CH enable echoed, slave CH active + flame |
| `C0193080` | READ-ACK ID 25, 48.5 C |
| `D0013C00` | WRITE-ACK ID 1, 60.0 C |
| `60180000` | DATA-INVALID ID 24 |
| `F0740000` | UNKNOWN-DATAID ID 116 |

`00000000` is a valid frame ("all off"), so an all-zero buffer cannot double as "no data".

## 4. Timing
| Rule | 2.2 [P01 4.3] | 4.2 [P02 4.3] | Advice |
|---|---|---|---|
| Slave starts its reply after the end of the master frame | 20-**800** ms | 20-**400** ms, typically up to 100 ms; with gateways in the line up to about 800 ms (796) | wait at least 800 ms |
| Master waits after the end of a conversation | 100 ms or more | 100 ms or more | 100 ms |
| Longest interval between master messages | 1 s, +15 % = 1.15 s | below 1 s typical, 1.15 s maximum | start one conversation per second |
| Frame length | about 34 ms | same | |

- Seen in practice: boilers mostly answer within 200 ms; an OpenTherm gateway adds about 70 ms [P07].
- Other implementations: library [P05] gives up 1 s after the request and pauses 100 ms; ESPHome [P06] uses 800 ms, 1150 ms and 100 ms.
- Even a reply after the full 800 ms fits into the 1.15 s: 34 + 800 + 34 + 100 = 968 ms (own sum), 180 ms to spare. There is no time for a retry in the same second.
- No valid reply for 20 s at start: the master may conclude the boiler is not OT/+. In OT/+ operation, no valid reply for 1 minute is a
  communication fault [P01 2, P02 2]. (OT/+ is the digital protocol described here, OT/- the older pulse-width variant.)
- Smart Power (3.0 and later): the slave returns to low supply current if it sees only the same message for 1 minute; a master that uses it
  should vary its messages [P02 3.4.2]. Only relevant if the STM32 sets ID 2 bit 0.

## 5. Electrical summary (context only)
Two wires, any polarity, up to 50 m. The boiler supplies the line and signals with current (5-9 mA low, 17-23 mA high). The thermostat signals with
voltage (up to 7 V low, 15-18 V high). Open circuit is at most 42 V DC [P01 3, P02 3].

## 6. What a master must send
| ID | Master | Slave must answer |
|---|---|---|
| 0 | must send, READ-DATA, with all master status bits supported | READ-ACK |
| 1 | must send, WRITE-DATA (INVALID-DATA allowed, not recommended) | WRITE-ACK |
| 3 | must read, at least once at start | READ-ACK |
| 14 | optional; recommended with on/off control | WRITE-ACK |
| 17, 25 | optional | READ-ACK or DATA-INVALID |
| 2 | optional; needed for Smart Power (4.x) | 4.1+: WRITE-ACK |
| 93, 94, 95 | optional | 4.1+: READ-ACK or DATA-INVALID |
| 125, 127 | optional | 4.1+: READ-ACK |

[P01 5.2, P02 5.2.1]. The full 4.x list per function is in a separate document for members ("Function Matrix"), not seen.

A slave may answer anything else with UNKNOWN-DATAID [P01 5.2, P02 5.2.1]. Old boilers do so for many IDs, so every ID except 0, 1, 3 must be treated as
"may not exist". The OpenTherm gateway stops asking for an ID after three UNKNOWN-DATAID replies in a row [P07]; that is a convention, not a rule.

Recommended start order: read ID 3 and write ID 2 before control and status [P02 5].

## 7. Data IDs a thermostat uses
Direction is seen from the master: R = READ-DATA, W = WRITE-DATA. Ranges are those of the specification, not of a given boiler.
Sources for the whole table: [P01 5.3-5.4], [P02 5.3-5.4], cross-checked with the 2.3b list [P03] and the tables in [P05] and [P06]. Only differences are cited.

| ID | Dir | HB | LB | Unit, range | Meaning |
|---|---|---|---|---|---|
| 0 | R | flag8 master status | flag8 slave status | | see 8.1 |
| 1 | W | f8.8 | | C, 0..100 | control setpoint: wanted CH flow temperature |
| 2 | W | flag8 master configuration | u8 member ID of the master | | see 8.2 |
| 3 | R | flag8 slave configuration | u8 member ID of the slave | | see 8.3 |
| 4 | W | u8 command | u8 response | | remote commands, see 8.6 |
| 5 | R | flag8 fault flags | u8 OEM fault code | | see 8.4 |
| 6 | R | flag8 transfer-enable | flag8 read/write | | see 8.5 |
| 7 | W | f8.8 | | %, 0..100 | cooling control signal |
| 8 | W | f8.8 | | C, 0..100 | control setpoint, circuit 2 |
| 9 | R | f8.8 | | C, 0..30 | room setpoint imposed by the boiler side; 0 = none. The 2.3b list gives -40..127 [P03] |
| 10 | R | u8 count | reserved | | number of transparent slave parameters (TSP) |
| 11 | R/W | u8 index | u8 value | | one TSP |
| 12 | R | u8 size | reserved | | size of the fault history buffer |
| 13 | R | u8 index | u8 value | | one fault history entry |
| 14 | W | f8.8 | | %, 0..100 | highest allowed relative modulation; slaves start at 100 |
| 15 | R | u8 | u8 | kW; % | HB maximum capacity, LB minimum modulation level |
| 16 | W | f8.8 | | C, -40..127 | room setpoint (information for the boiler) |
| 17 | R | f8.8 | | %, 0..100 | relative modulation: 0 = lowest level of the burner, not "off" |
| 18 | R | f8.8 | | bar, 0..5 | CH water pressure |
| 19 | R | f8.8 | | l/min, 0..16 | DHW flow |
| 20 | R/W | bits 7-5 day (1 = Monday, 0 = unknown), bits 4-0 hour | u8 minutes | | day and time |
| 21 | R/W | u8 month | u8 day | | date |
| 22 | R/W | u16 | | | year |
| 23 | W | f8.8 | | C, -40..127 | room setpoint, circuit 2 |
| 24 | W | f8.8 | | C, -40..127 | room temperature |
| 25 | R | f8.8 | | C, -40..127 | boiler flow temperature |
| 26 | R | f8.8 | | C, -40..127 | DHW temperature |
| 27 | R (W from 3.0) | f8.8 | | C, -40..127 | outside temperature |
| 28 | R | f8.8 | | C, -40..127 | return temperature |
| 29 | R | f8.8 | | C, -40..127 | solar storage temperature |
| 30 | R | f8.8 or s16 | | C | solar collector temperature; **format disputed**, see 10 |
| 31, 32 | R | f8.8 | | C, -40..127 | flow temperature circuit 2; DHW temperature 2 |
| 33 | R | s16 | | C, -40..500 | exhaust temperature. Whole degrees, **not** f8.8; see 10 |
| 35 | R | u8 setpoint | u8 actual | Hz = rpm/60 | fan speed (from 2.3) |
| 48 | R | s8 upper | s8 lower | C, 0..127 | allowed range for ID 56 |
| 49 | R | s8 upper | s8 lower | C, 0..127 | allowed range for ID 57 |
| 56 | R/W | f8.8 | | C, 0..127 | DHW setpoint (remote parameter 1) |
| 57 | R/W | f8.8 | | C, 0..127 | maximum CH water setpoint (remote parameter 2) |
| 100 | R | flag8? | flag8? | | how the setpoint of ID 9 may be overruled, see 8.7 |
| 115 | R | u16 | | | OEM diagnostic code |
| 116 | R/W | u16 | | count | burner starts (4.x: successful starts) |
| 117 | R/W | u16 | | count | CH pump starts |
| 118 | R/W | u16 | | count | DHW pump or valve starts |
| 119 | R/W | u16 | | count | burner starts for DHW |
| 120 | R/W | u16 | | h | burner hours |
| 121 | R/W | u16 | | h | CH pump hours |
| 122 | R/W | u16 | | h | DHW pump or valve hours |
| 123 | R/W | u16 | | h | burner hours for DHW |
| 124 | W | f8.8 | | version | protocol version of the master |
| 125 | R | f8.8 | | version | protocol version of the slave |
| 126 | W | u8 type | u8 version | | master product |
| 127 | R | u8 type | u8 version | | slave product |

Writing 0 to 116-123 resets a counter where the boiler supports it [P01, P02]. Never write them by accident.

## 8. Bits
### 8.1 ID 0, status
Always READ-DATA with the master flags in HB and 0 in LB; the slave echoes HB and fills LB. It is never written, and the slave may not refuse it
[P01 5.3.1, P02 5.3.1].

| Bit | Master (HB) | Slave (LB) |
|---|---|---|
| 0 | CH enable | fault |
| 1 | DHW enable | CH mode active |
| 2 | cooling enable | DHW mode active |
| 3 | outside temperature compensation (OTC) active | flame on |
| 4 | CH2 enable | cooling active |
| 5 | summer mode, 1 = summer (added in 2.3; reserved in 2.2) | CH2 active |
| 6 | DHW blocking, 1 = blocked (added in 2.3; reserved in 2.2) | diagnostic / service event |
| 7 | reserved | electricity production (4.0; reserved before) |

**CH enable decides, not ID 1**: with CH enable = 0 there is no demand even if the control setpoint is above 0 [P01 5.3.1, P02 5.3.1]. To stop heating, clear the bit;
setting ID 1 to a low value as well is harmless.

### 8.2 ID 2, master configuration (HB)
2.2: all bits reserved. 3.0 and later: bit 0 = Smart Power used [P02]. LB is the maker's member ID; 0 = not specified [P01, P02]. We have no member ID, so
0 is the honest value; for parity, use what the original sends.

### 8.3 ID 3, slave configuration (HB)
| Bit | 0 | 1 |
|---|---|---|
| 0 | no DHW | DHW present |
| 1 | modulating | on/off only |
| 2 | no cooling | cooling supported |
| 3 | DHW instantaneous or not specified | DHW storage tank |
| 4 | master low-off and pump control **allowed** | **not allowed** |
| 5 | no CH2 | CH2 present |
| 6 (from 2.3) | remote water filling available or unknown | not available |
| 7 (from 4.0) | master may switch heating/cooling | slave switches |

Bit 4 is inverted compared with what a reader expects, and ESPHome labels it the wrong way round ("allowed" when set) [P06 vs P01, P02].

### 8.4 ID 5, fault flags (HB)
0 service request, 1 lockout reset possible, 2 low water pressure, 3 gas or flame fault, 4 air pressure fault, 5 water over-temperature, 6-7 reserved.
LB is a fault number whose meaning only the boiler maker defines [P01, P02]. ID 0 slave bit 0 says whether a fault exists; ID 5 says which.

### 8.5 ID 6, remote parameters
Bit 0 = DHW setpoint (ID 56), bit 1 = maximum CH setpoint (ID 57), others reserved. HB: 1 = transfer possible. LB: 1 = read and write, 0 = read only.
UNKNOWN-DATAID means the boiler has no remote parameters [P01, P02]. Check it before writing 56 or 57.

### 8.6 ID 4, commands (HB)
| Code | 2.2 [P01] | 2.3 / 4.x [P02, P03] |
|---|---|---|
| 0 | reserved | back to normal |
| 1 | boiler lockout reset | same |
| 2 | CH water filling | same |
| 3-9 | reserved | service modes |
| 10 | reserved | clear service request |
| 11, 12 | reserved | service test, air purge |

LB of the reply: 0-127 failed, 128-255 accepted. These act on the boiler. Offer at most the lockout reset, and only on a user's press.

### 8.7 ID 100, override function
Bit 0: a manual change at the thermostat may overrule the remote setpoint. Bit 1: a programme change may overrule it [P01, P02]. **Which byte carries the bits is
contradictory** inside the specification: the class table says LB, the overview list reads as HB. The OpenTherm gateway puts the bits in both bytes [P07].
If we ever read it, accept either (OR of HB and LB).

## 9. Differences between versions
| Version | Date | What matters to a thermostat |
|---|---|---|
| 2.2 | 2003-02-07 | reply window 800 ms; base list |
| 2.3 | 2006-10-01 (draft 2.3B 2004) | summer and DHW-blocking bits, water filling bit, more ID 4 commands, IDs 35, 70-91 (ventilation), 101-108 (solar), 113, 114; IDs 50 and 58 dropped |
| 3.0 | 2008-06-16 | Smart Power (ID 2 bit 0), ID 27 may be written, IDs 36, 37, 98, 99 |
| 4.0 | 2011-05-12 | heat/cool bit in ID 3, electricity bit in ID 0, IDs 38, 109-112 |
| 4.1 | 2018-10-08 | IDs 39, 93-97; 93-95, 125, 127 mandatory for the slave |
| 4.2 | 2020-11-10 | reply window documented as 400 ms; OT/- (non-digital mode) is legacy |

Dates from the change lists in [P01, P02]. The change list does not say when the window went from 800 to
400 ms; 3.0 is the likely one, because its entry names section 4.3.1. A forum note that dates
3.0 to 2006 [P03] contradicts the change list and is taken as wrong.

## 10. Where sources disagree
| Point | Positions | Use |
|---|---|---|
| Reply window | 800 ms [P01], 400 ms [P02], 1 s [P05] | accept up to at least 800 ms |
| ID 30 | f8.8 in the overview list of [P01, P02], in [P03] and [P05]; s16 -40..250 in the class table of [P01, P02] and in [P06] | not needed; if shown, decide by plausibility |
| ID 33 | s16 up to 500 C [P01, P02]; [P03] lists it with a wrong number and -40..127 | s16 |
| ID 38 | f8.8 [P02]; two u8 in a note about Remeha [P03] | not needed |
| ID 50, 58 | in the overview of [P01] and [P03], reserved in the class table of [P01], dropped in 2.3 | do not use |
| ID 100 | byte unclear (8.7) | accept either |
| ID 127, 126 | description of HB/LB is ambiguous in [P01, P02]; libraries use HB type, LB version | HB type, LB version |
| ID 3 bit 4 | 0 = allowed [P01, P02]; ESPHome label inverted [P06] | 0 = allowed |

## 11. Pitfalls seen in the common Arduino library [P05]
Relevant because the vendor's older open code uses it, and the original may too (Analysis to confirm).
- A reply is accepted if parity is right and the type is READ-ACK or WRITE-ACK. **The data ID is not compared with the request.**
- The getters return 0 when the exchange fails, so "0.0 C" and "no answer" look the same.
- Temperatures are clamped to 0..100 and truncated before sending.
- UNKNOWN-DATAID and DATA-INVALID are reported the same way as a corrupt frame.
Our code should keep four outcomes apart: value, invalid now, not supported, no or corrupt reply; and should check the ID of the reply.

## 12. Unknown or not checked
- Which protocol version the original firmware and the STM32 follow.
- The members-only Function Matrix and compliance test documents.
- Behaviour of real boilers when frames stop: the 5-15 s rule above is the specification; each boiler may differ.
- Which IDs the test unit's boiler supports. Readable from the running thermostat.

## 13. What real boilers and other projects do
Weights: A = standard, study or maker, B = established open project, C = several users, D = one user; all code read 2026-12-29 at the commits listed there. Nothing above was changed.

**Sending ID 14 (power limit)**
| Who | When it is sent |
|---|---|
| Original firmware | about every 65 s for ever (default), or 3 times after a change (`loopMaxModLvl` off) |
| OTGateway, ESPHome, SAT | again and again, also at 100 % (OTGateway every 5 s, SAT in every control step, ESPHome in its endless list) |
| OTGW-firmware | after a change, again every 60 s, and at once when the link or the gateway chip comes back |
| immergas-dominus hub | every 60 s |

- **Harm by repeating:** a Lemax jumped to the limit power at each repetition, every 90 s (T3#12 = K66). A tado user's boiler did not modulate down while tado sent it every 6 s; a gateway that passed on only changes solved it
  (found by Gemini on r/tado; two posts in the [tado community](https://community.tado.com/en-gb/discussion/22548/make-opentherm-boiler-specific-tweaks-possible) [S] tell the same, perhaps the same person).
- **Harm by not repeating:** no report found. It would hit a boiler that forgets the limit, for example after its own power cut.
- **So all projects repeat it about once a minute or faster, and most boilers take that well.** The original's default is the common practice; boilers that react badly are the exception.
- **What suits both kinds:** send after a change (3 times is enough) and again when the link comes back after a loss (as OTGW-firmware does). The setting "3 times" already does the first part.
- **Ignored or refused:** Immergas, Ideal, older Intergas (SAT #21, B); a Vitodens in some states (T#34, D). An acknowledgement does not prove that the limit is used; only ID 17 or the water temperature does.

**Values that boilers send in another form**
- ID 33 with 8 bits behind the point: Immergas (3 boilers), Remeha Quinta. Section 10 stays right: the standard says whole number.
- ID 17 above 100 % or negative at the lowest power: Immergas Tera (raw 0x8300, 0x9600). The first byte is then 131 or 150. Treat a first byte above 100 as "not known", not as full power.
- ID 28 = 0 or equal to ID 25, ID 15 = 0 / 0, ID 18 constant: see the capability rules in spec 02.
- A value read back directly after a write may still be the old one, and may differ by up to 0.4 K for good (Immergas Zeus, B).

**Low byte of the status request:** 0 by the standard. Some old Immergas boilers need 0xCA there, otherwise they acknowledge setpoints and ignore them.
