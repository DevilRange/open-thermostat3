# 05c Screen and touch

Firmware 3.0.0 (stock image). Evidence tags as in `specs/README.md`: [E] run in the emulator (`tools/re/xtui.py` runs the original's user interface code and
draws its pages), [C] machine code with address, [W] public source, [?] assumption, repeated in section 12.
This file describes function and content. The exact look is in `05d-screen-design.md` (decision 0007).

## 1. Purpose
Show the state, let the user set targets, modes, sources, schedule and network without a phone, and save power and light when nobody looks.

## 2. Panel [C 0x420147d8, 0x42046388]

| Item | Value |
|---|---|
| Controller, size | ST7701S, 480 x 480 |
| Interface | 9-bit SPI for set-up commands, then 16-bit RGB (565) |
| Set-up commands | the standard list of LovyanGFX for ST7701 (data at 0x3c1dac94), nothing of the vendor's own |
| Pixel clock | 16 MHz; LovyanGFX options `pclk_active_neg` = 1, `de_idle_high` = 1 |
| Front porch, sync, back porch | 4, 4, 4, horizontal and vertical |
| Picture rate | 16 MHz / (492 x 492) = 66 Hz |
| Frame buffer | one, 460,800 bytes, in PSRAM. DMA reads it in a ring of 4032-byte pieces. **No bounce buffer, no second frame buffer.** The vertical-sync interrupt restarts the DMA |
| Pins, reset | 05a, 2.2 |

The vendor's ESPHome file (V07) uses 10 MHz, porches 10 to 14 and inverted colours. Both sets come from the vendor. Start with the values above; they are what the closed firmware uses.

## 3. Graphics library
- **LVGL 8**, most likely 8.4.0 (build recipe), dark default theme, blue and red as theme colours, Montserrat fonts in seven sizes, 130 dpi.
- **LovyanGFX** drives panel, bus and backlight.
- The page code has the shape that SquareLine Studio generates: one very large function builds everything (0x4203f224). [?]
- One draw buffer of 28,800 bytes (30 lines), copied into the frame buffer. It is taken with plain `malloc` [E] and lies in **PSRAM**: this image's `malloc` puts every request above **4,096 bytes** there and uses internal memory only if that fails [C 0x40375f58; the limit is set at 0x4200ac2a when the PSRAM joins the heap]. ESP-IDF's default limit is 16,384. LVGL's objects live in PSRAM too (0x42087ae4).
- The interface runs in the main loop. In which passes: 05e, section 5, "How often". With 50 to 70 ms per pass, animations run at 15 to 20 pictures per second at best.

## 4. Touch [C 0x4201468c]

| | GT911 | FT6xxx |
|---|---|---|
| Address, tried in this order | 0x14, then 0x5D; after its reset always used at 0x5D (05e, section 5) | 0x48 |
| Reset | with the interrupt pin selecting the address: steps of 10, 1, 5, 50, 50, 50 ms | low 10 ms, then 500 ms wait |
| Set-up | reads the 185-byte configuration, writes back 480 x 480 with a new checksum; up to 6 tries, then a pause of 5 s | none |
| Reading | register 0x814E: bit 7 ready, bits 0 to 3 number of points (max. 5 used), points from 0x814F, 8 bytes each; then write 0 | 6 bytes from register 2 |

Each address gets 50 ms. If none answers, an error is logged and the unit works without touch. Only the first point is used. The touch shares the I2C bus with the AHT20.

## 5. Brightness and time-outs [C 0x4201910c]

| Setting | Default | Range on the screen |
|---|---|---|
| active brightness | 255 | 0 to 255 |
| dimmed brightness | 150 | 0 to 255 |
| dim after | 30 s | 0 to 255 s, 0 = never |
| off after | 60 s | 0 to 255 s, 0 = never |

These are the defaults of the 3.0.0 code (0x4200f974). The help text of the web page says 200, 10, 30 s and 0 [W V27]; **the code decides**, so 255, 150, 30, 60.

- Both times count from the last touch. "Off" is checked first, so an off time below the dim time skips dimming.
- **Off** means: backlight 0, pixel clock stopped, light sleep allowed, then one reset pulse to the panel (low 2 ms, then high again: it is not held in reset) [C 0x42014fac, 0x42014f84] [E 05e]. Waking sets the panel up again.
- Any touch wakes the screen **and is passed on as a press** (K100).
- While the slider for the dimmed brightness is held, the screen shows that brightness.
- Home Assistant and MQTT can ask for "dim" (0x42015d04) or "off" (0x42015d58). Neither does anything if its own time-out is 0. Both set the time of the last touch to now minus that time-out (never before the start of the unit), so the rules above go on from there: after "dim" the screen goes off when the rest of the off time has passed.
- **"Dim" wakes a dark screen** to the dimmed brightness: the request itself switches the panel on and sets the light, then changes the time [C, E]. The request comes from another task than the main loop, which still sees the old time and may switch the panel off once more in between; then the 38 panel commands run twice before the light is on (seen: 269 ms after the request) [E]. If the off time is not longer than the dim time, the next pass switches it off again [E]. "Off" on a dark screen changes nothing [C].
- Backlight steps are immediate, no fading. [?]

## 6. Structure
One LVGL screen. A bar at the top stays; below it one page is shown at a time. Start page: heating. [E]

**Bar:** left the station address, or "<address> setup" in set-up mode, or "WiFi: connecting...". Right three icons: Wi-Fi; Bluetooth (lit if Bluetooth is the source and works); OpenTherm (lit if the link
works and there is neither fault nor service request). A menu button leads to the menu.

```
heating  <->  menu 1: Central Heating | Hot Water | Sensor | Schedule
              menu 2: WiFi | Display Settings | System Info | Reset Settings
```
Arrows switch between the two menu pages. There is no swiping and no way back other than the menu button.

## 7. Pages [E] [C]

**Heating.** Ring = target, large number = room temperature with one decimal, smaller number = target (two decimals if the step needs it), one status line.
- Buttons heat, manual, off, and cool. "Cool" appears only if the boiler offers cooling or the mode is already cool. Ring colour shows the mode.
- Ring and the − / + buttons change the target by `RoomSpStep` (default 0.5) between `RoomSpMin` and `RoomSpMax`; holding a button repeats. In manual mode the number is the flow temperature, 10 to CH max, step 1.
- Ignored if the mode is off or the value is out of range.
- **Status line**, first that applies, errors in red: `OT conn loss`; `Boiler error <number> (<text>)`; `Boiler service`; `Sensor error`; `MQTT error: <text>`. Otherwise `off` (mode off), `idle`,
  `heating` (boiler reports heating and flame [?]) or `cooling` [C 0x4202c948].

**Hot water.** Same layout: hot-water temperature large, target 30 to 80 °C in steps of 1, buttons on and off. Changes are ignored when off. The limits of the boiler are not used for this ring.

**Sensor.** Four tiles: built-in, external, MQTT, Bluetooth. A tap selects at once. For Bluetooth a list of found addresses and a rescan button; the first scan starts by itself. The address is stored when
the page is left by the menu button.

**Schedule.** Switch on/off; tabs Monday to Sunday; rows with time and temperature, each with a delete button; "+" opens a form: temperature (starts at 5.0, steps of 0.1), hour, minute, the weekdays it is for, Add, Cancel.
Rows are kept in order of time. Storage format: spec 03.

**WiFi.** List of networks (scan starts by itself), rescan, password with on-screen keyboard, OK. OK stores, shows a message for 3 s and **restarts the unit**.

**Display.** The four settings of section 5.

**System info.** Firmware version, seconds since start, Bluetooth signal, battery and packet loss, time (`--:--` if unknown), state of the schedule with its present target. Switch for light sleep.

**Reset.** Four buttons: network and settings, network, settings, restart. **No question "are you sure?"**; a message for 3 s, then restart.

English only, °C only, 24 h clock. No PIN or lock. No page for Hybrid, curve, limits, hold (boost, away) or the cloud: those are web only.

## 8. What the page code needs
In: room, flow, hot-water and target temperatures, modes, limits, errors, link states, Wi-Fi state and list, BLE list, state and statistics, time, schedule. Out: setters of these settings, scan requests, restart and reset. The page code reads
the shared state in each pass (0x420183b8); there are no events from the control side.

## 9. Constants
Buffer 30 lines; arc ranges in 1/100 °C; message 3 s; touch probe 50 ms.

## 10. Defects in the original, and what we should do

| No. | Finding | Verdict | Do |
|---|---|---|---|
| 1 | K100: the first touch on a dark screen also presses what is under the finger | **Explained** [C]: the wake-up and the press use the same event, nothing swallows it | if the screen was dark, the first touch until its release only wakes it |
| 2 | Reset buttons act without confirmation, and 1 makes it worse | **Explained** [C] | copy: 1 cures the accident; a question would be a new page |
| 3 | Network names over 19 characters are cut on this page | **Explained** [C]; 05a, section 11 | 32 characters |
| 4 | K101: "display off" does nothing useful if the off time is 0 | turning the screen **on**: **Refuted** for 3.0.0. The command is now ignored when the off time is 0 (0x42015d58) [C] | turn off anyway |
| 5 | K102: picture jumps sideways under load | **Explained** in part: frame buffer in PSRAM without a bounce buffer, sharing the PSRAM with code (05a); the DMA restarts at the next picture, which hides it after 1/66 s. Not reproduced: the emulator has no timing | copy, not reproduced. If the bench shows the jump: bounce buffer in internal RAM, invisible otherwise |
| 6 | K104: at most 7 networks in the list | **Unproven** for 3.0.0: the scan code (0x420342f0) has no such limit; the page code was not checked | copy: no limit in the scan code |
| 7 | K103: purple haze | hardware | keep the panel in reset when off, as the original does |
| 8 | The Bluetooth address is lost if the page is left in another way (time-out, restart) | **Explained** [C] | store on selection |

## 11. Test vectors, versions
No vectors: our pages will look different. `tools/re/xtui.py` draws the original pages for comparison; its pictures contain the vendor's artwork and must not be published. Versions: K100 is in all of them [W]; the pages of
other versions were not compared.

## 12. Open questions
1. [?] Panel maker and type: only visible on the unit.
2. [?] Does the picture jump on the test unit, and does a bounce buffer cure it? Bench, with RGB timing from section 2.
3. [?] Which touch controller the test unit has: console log at start.
4. [?] Whether SquareLine Studio was used. Of no importance for us.
5. [?] Number of networks in the list (K104); fading of the backlight.
6. The light value the STM32 reports is not used by the screen as far as found [?].
