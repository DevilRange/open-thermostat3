# 0003 Defects of the original
Date: 2026-12-29. Status: accepted, with the condition: only faults that are proven or make sense; no blind belief in reports.

"As close as possible" does not include faults that heat when nobody asked, or leave a house cold. But a user report alone is not a fault.
Reports are numbered K.. in `docs/research/known-bugs.md`. Each one we act on needs a verdict:

| Verdict | Needs | What we do |
|---|---|---|
| **Proven** | reproduced with the original's 3.0.0 code in the emulator, or on hardware | deviate; the parity test covers the faulty case separately |
| **Explained** | the cause is visible in the 3.0.0 code, address given, and the reasoning holds, but it was not run | deviate; note what would prove it |
| **Unproven** | only reports, or the code does not support the claim | **copy the original**; keep it on the list, no special code |
| **Refuted** | the 3.0.0 code shows it cannot happen, or it is fixed | copy the original |

- A vendor statement is a strong hint, not proof. It still has to be found in the code.
- Reports about old versions say nothing about 3.0.0 until checked there.
- Boiler-side effects (what a certain boiler did) cannot be proven here; only what the thermostat sends can.
- The parity test is identical to the original outside the proven faulty case.

**Added on 2026-12-29: every meaningful confirmed bug is corrected in our firmware.** So "copy" is not an option for an entry of `docs/original-bugs.md`, unless
fixing it changes nothing a user, the boiler or Home Assistant could notice, or would break compatibility; then `docs/design-decisions.md` gives the reason.
Tests name the entry they prove by its number.

## Verdicts
| Item | Claim | Verdict |
|---|---|---|
| K05 | CH min of 10 or more in PID mode: heating never switches off | **Proven** on 3.0.0 (emulator, 2026-12-29) |
| **D1** | not reported by anyone, found by Analysis: the OpenTherm link stops for good when the millisecond counter wraps, 49.7 days after a start (spec 02, 9.1) | **Proven** on 3.0.0. Confirmed by a separate run on two images. Which of its two forms occurs depends on timing; that the watchdog ends the second form is Explained |
| K01 | link lost, boiler heats on | **Refuted** for 3.0.0 (heating is switched off after 60 s without an answer), except through D1 |
| K15 | hot-water setpoint is sent while hot water is off | **Proven** for what is sent |
| K61 | link lost until a power cut | cause **Unproven**. The counter wrap is Refuted as its cause: a restart would cure that |
| K08 | one false 0 °C | **Refuted** as a bus error (checksum and range are checked). But the built-in sensor gives 0.0 °C as a good value for about 5 s after **every start**: **Proven** in the emulator, not seen on hardware |
| K02 | mode Off, failed sensor, "keep heating" on: heats | **Proven** |
| K03 | setpoint flips between CH min and 10 | **Refuted** for 3.0.0 |
| K06 | outside temperature from the boiler is lost | **Proven**: a steady value is blocked for good; read in the code (0x4201ffd8) |
| K07 | outside temperature 0 after a restart | **Proven** for the curve |
| K12 | "keep heating" has no time limit | **Proven**, intended by the vendor |
| K29 | schedule slot skipped after a restart | **Proven** on 3.0.0 |
| K85 K86 K90 | wrong values on the web page | **Explained** |
| K31 K40 K41 K47 K49 K82 | see spec 03 | **Unproven**: we copy the original |
| K20 | Hybrid lock-out after a short burn, no maximum time | **Proven**, step by step as the vendor explained. Any burn that is too short does it, not only hot water |
| K21 | Hybrid "open window" | false detection by a single step of -0.19 K: **Proven**. "Never clears": **Refuted** as a permanent state, it ends after 30 min |
| K22 K26 | Hybrid trim winds up while it has no effect | **Proven** (K26 for Hybrid only, **Refuted** for PID) |
| H8, S3 | heat pump defrost and hot-water boost become active again 24.9 days after their end | **Proven** in the emulator |
| S4 | weekly legionella run restarts every minute between 02:00 and 03:00 from 9 May on | **Explained**; code checked twice (0x4202c84b to 0x4202c877: day of the year kept in a signed byte) |

The proposals in spec 04, section 10, and 04b, section 8, are accepted as the basis for Build. Maximum lock 3 x `minOffSec`; window time-out 30 min as in the original.

## Our behaviour if the verdict is Proven or Explained
- K05: like the PID floor patch. CH min is the floor and heating goes off at the floor.
- K12, sensor lost with "keep heating" on: as the original, without a time limit (intended by the vendor).
- K15, hot water switched off: do not send the hot-water setpoint.
- General guide for the others: mode Off wins over fallbacks except frost protection; loss of link, sensor or outside value ends in a defined
  state; filters start with the first real value; a lock-out has an exit independent of what it locks; timers survive the counter wrap.
