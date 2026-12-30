# F04 Always report the built-in temperature sensor
Source: a request (2026-12-29): report the built-in sensor's value even when Bluetooth is the room source, "but if it causes problems, don't".

- **Original:** 3.0.0 reads the sensor only while it is the selected source; `SensorInt` is missing otherwise (spec 05b, 03d).
- **Ours:** read all the time in the original's rhythm, reported as `SensorInt` (key exists) in MQTT and in the web data, plus one Home Assistant entity of its own, marked as
  diagnostic, and one row on the page System. F01 (fallback) needs the same reading, so both share one reader.
- **Never used for control** unless it is the selected source or F01 takes over. Nothing else changes when the value is missing or wrong.
- **Default on**; the switch exists for tests and for a unit that shows problems.
- **With its offset, whatever the source is** (setting "Built-in sensor offset"; corrected 2026-12-30, before that without it beside another source): the value doesn't jump when the source changes. Exception: while the wired
  sensor is chosen, the setting is the offset of that one, as in the original, so the built-in sensor is reported as measured. The sensor sits in a warm case (reports of 0.8 to 2 K too high), so the name must say "built-in sensor", not "room temperature".
- **Home Assistant:** sensor "Built-in sensor temperature" (`diyless_<ID>_builtinSensorTemp`), unit, class and availability like the original's temperatures. It is always there, also while the built-in sensor is the source. "Unknown" without a good
  value. It reads the state message, so nothing is sent more often. The original's own entity "Internal Sensor Temperature" stays as it is and only has a value while this sensor is the source.
- **Web data:** `SensorInt` in `/system-status` and `/system-data`, only while another sensor is the source and there is a good value. With the built-in sensor as the source each answer stays the original's.
- **Page:** the row "Built-in sensor" on System, last under "Room sensor", under the same condition; `showBuiltInSensor` in `fixes.js`.
- **After the way back to the original** the entity stays behind and shows "unknown" while another sensor is the source; an empty retained message to its `config` topic removes it.
- **Reasons that would speak against it, to be ruled out before it stays on:** the I2C bus is shared with the touch controller (delayed or lost touches, bus stuck by a
  faulty sensor); wake-ups from light sleep (own heat, power); the faults B03, B05 and the handle leak H2 would now concern everybody: fixed first; time taken from the display task.
  Checked by trace comparison (only the additional reads may differ) and on the bench (touch while reading, 7 days, temperature of the case with and without).
- **If one of them shows up and cannot be solved simply: off by default**.
- **Built in the core:** `Deviations::builtin_always_read`; `Orders::builtin_c` is the value for `SensorInt`: with the offset, see above, nothing without a good
  reading for 120 s. When the sensor becomes the source, its present value gets the present offset at once. The order of the polls is that of the original. No setting for the user, because none is named here.
- **For the driver:** if there is no built-in sensor, or it is broken, its start-up sequence (up to about 0.2 s, 05b, 4) now runs every 5 s in every unit, not only where it is the source. It must not hold up the display.
- **Driver:** the first start waits as in the original, before the display is lit. Repeated starts go on in steps in the main loop; so a sensor that was missing at the start and comes back is used 5 s later than in the original.
- **Known limit, kept as in the original:** a sensor that stops answering in the middle of the very first start makes that start up to about 5 s longer (102 questions of at most 50 ms), once. Later starts end at the first transfer without an answer: at most one time-out (50 ms) per pass, twice in 5 s if the bus hangs.
- Status (2026-12-30): core, driver, entity, web data and page are built; everything ran on the PC only. The core was reviewed: with the switch off it is the same as before.
  The entity, the offset, the web data and the page (c3c87e32) were read by an independent reader before the third merge: join, no musts. Missing: the bench tests B51 (taps) and B52 (bus held low).
