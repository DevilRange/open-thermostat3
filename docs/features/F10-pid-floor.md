# F10 PID floor as a setting of its own
Source: a request (2026-12-30): "Maybe instead of CH Min doing too many things at once, we do a PID Floor separately". Replaces the use of CH min as the PID's floor (the PID floor patch, K05, `ch_min_is_floor`).
The patch had to reuse CH min, because the original's image has no room for a new setting. Ours has.

| | CH min | PID floor |
|---|---|---|
| Meaning | while heating, the water setpoint never goes below this | the lowest value of the PID's result and of its integral; at it, heating is off |
| Applies to | all algorithms and manual mode, as in the original | the PID only |
| When it does nothing | 0 | 0 |

## Setting
- Key `pidFloor`, float, °C. 0 = none (the PID's lower bound is 10 as in the original); else 10 to 60, step 0.5. Missing key = 0, also in a restored settings file (known by its Kp and Ki). A thermostat that has never heated, or is reset, stores 25 (`design-decisions.md`, no. 89).
- Page: heating settings, algorithm PID, directly below Kp and Ki. Label *PID floor* (hint: 0 = none).
  Help: what it does, 25 to 35 °C for radiators, 25 to 30 °C for underfloor heating, what a higher value does, the range, and "Default: 25 (0 before 1.1.0)" (`texts-fields.js`).
- Shown with the PID only. The quick tuning button "Standard" fills it too, "Gentle" and "Classic" leave it alone. Also in `/save-config`, the settings answer, backup and MQTT `config`, like Kp.

## Rules
1. `lower` = 10 without a floor, else the floor, but at least 5 K below the highest allowed setpoint (`cap`) and never under 10. Without this a floor at or above CH max would leave the PID no room: plain on/off heating at CH max (tried with the code of main), and with Kp 0 no heating at all.
   The page refuses a floor above CH max - 5 and says why; the control limits it again, because CH max and the boiler's limit can change later.
   A floor of 25, the start value, never stands in the way of a lower CH max: the page lowers it by itself, says so, and takes it back when CH max goes up again before it is saved (`pid-start.js`).
   While the floor in use (`pidFloorInUse`, spec 03c) is not the stored one, the page says so below the field: "In use: 40 °C. CH setpoint max or the boiler allows no more."
2. Result and integral are limited to `lower`..`cap`. A change acts in the same pass, without a restart; an integral below a raised floor is lifted, above a lowered one it stays.
3. **PID result at or below `lower` = off**, whatever CH min is. So the proven fault K05 (CH min of 10 or more: PID never switches off) stays fixed without a floor too.
4. PID result above `lower`: a request, then CH min and CH max as in the original. CH min above the floor is allowed: the water then starts at CH min.
5. Curve, constant flow, manual, fail-safe setpoint: untouched, CH min as in the original. Hybrid: decision 40 (its own "off" stays off).
6. F05 (burner protection) takes `lower` from here.

- **Off = as the original:** with 0 every vector stays as it is (except those of K05, with its own switch).
- **Decision 40** changes: the PID half no longer looks at CH min as floor, the rest stays. The switch `ch_min_is_floor` gets a name that says what is left of it.
- **Budget:** one setting, one comparison.
- **Tests:** floor 0 bit for bit; the PID floor patch as reference: floor F and CH min 0 must give the same as the patched original with CH min F over its test runs, on, off, change while running; floor above, equal and just below CH max; boiler limit (ID 49, 57)
  below the floor; CH min above and below the floor; restart with a stored integral below the floor; change of algorithm and back; NaN and text in the setting; `tests/system` with the floor instead of CH min.
- **For the test unit:** CH min 37 of the patch becomes PID floor 37 and CH min 0. Goes into the instructions for the first installation.
- Status: core, setting and its way to the control are merged (2026-12-30). Compared with the patched original itself in the emulator (260 random lives, 91,739 passes): equal bit for bit, except that ours lifts the integral to a raised floor at once and not one PID step later, stays off with a lost link, a failed sensor or heating disabled where the patch shows CH min, and takes 35.5 exactly where the patch takes 35. Floor 0 = stock original (90 lives, 0 differences). Open: one finding of the long random days.
