# 05d Look of the screen

Firmware 3.0.0 (stock image). Evidence: [E] run in the emulator, [C] machine code, [W] public source, [?] assumption, repeated under "Open questions".
Unless marked otherwise everything here is **[E]**: the original's screen code ran in `tools/re/scrsim.py`; elements, styles, texts and pixels were read from it.
Function and time-outs: `05c-display.md`. Decisions: 0007 (faithful look), 0008 (identical by default).

## 1. How to use this file
- **Build** each page from its element table. **Check** it with the input states in `specs/vectors/05d-pages.json` and pictures of the original (not in this repository; `tools/re/README.md` says how to make them):
  `python3 tools/re/compare_screens.py OUR_PICTURES --out DIFF_FOLDER`. Section "Test data" explains both.
- Colours are given as the panel shows them: RGB565, written as `#rrggbb` (5- and 6-bit values spread over 0 to 255). Converting them back to RGB565 gives the exact value.
- *Box* = x, y, width x height on the 480 x 480 panel in the normal state. *Placement* = what is set: size, alignment to the parent with offset, or flex layout as main axis/cross axis/lines.
  *pad* = inner distance top/right/bottom/left, *gap* = rows/columns. `content` = as large as the content. Elements in a flex container have no alignment of their own.
- *Look* lists only what is set on top of the theme (section 3). Order in the tables = drawing order; children are marked with dots.

## 2. General settings

| Item | Value | Evidence |
|---|---|---|
| Library | LVGL 8.4.0. Structure layout, style numbers and theme values agree with it; 8.3.11 is excluded by the order of calls in one function | [E], [C 0x42071a54] |
| Resolution, colour | 480 x 480, 16 bit (RGB565), not swapped | [E] |
| Density | 130 dpi (`LV_DPI_DEF`); the theme's radius 7 and distance 16 follow from it | [E] |
| Theme | LVGL's default theme, dark, primary blue `#2095f6`, secondary red `#f64031`, growing on press and transitions as in the default configuration | [E], [C 0x42035a08] |
| Default font | Montserrat 14 | [E] |
| Draw buffer | one, 480 x 30 pixels | [E] |
| Screens | one. Pages are containers in it; one is shown, the others have the flag "hidden" | [E] |
| Built-in features used | flex layout, tab view, keyboard, spin box, arc, slider, switch, roller, checkbox, drop-down list, text area, image button, image recolouring, animation, long press with repeat | [E] |
| Not used | gestures, screen change animations, input groups (so nothing gets a focus frame, and the text field shows no cursor), scrolling of whole pages. The tab view on the schedule page is no exception to this list but its own feature: its content follows the finger sideways, and lists scroll up and down (section 10) | [E] |

### Fonts
| Name here | Font | Line height / base line | Used for |
|---|---|---|---|
| text_14 | LVGL's built-in Montserrat 14 | 16 / 3 | default |
| text_20 | Montserrat 20 | 22 / 4 | titles, status line, lists |
| text_26 | Montserrat 26 | 29 / 5 | targets in the menu |
| text_32 | Montserrat 32 | 35 / 6 | target on the heating and hot-water page, measured values in the menu |
| text_36 | Montserrat 36 | 40 / 7 | "-" and "+" |
| text_38 | Montserrat 38 | 41 / 7 | temperature in the form of the schedule |
| digits_large | not an LVGL font: 8 bits per pixel, characters U+0020 to U+007E and U+00B0, no kerning | 72 / 15 | the large temperature |

All six Montserrat fonts are equal to LVGL's own files (all glyphs, widths and kerning). They also hold LVGL's symbols. Other characters than U+0020 to U+007E, U+00B0 and U+2022 are drawn as an empty box
(a network called "Café"). Source of the replacement for the large font: `third_party/README.md`.

## 3. Theme values
What the default theme gives at this size and density. A build with the same theme setting gets them by itself; the full list per element is in the JSON (`theme`).

| Element | Values |
|---|---|
| Screen | background `#101418`, text `#fffaff`, gap 10. The page code sets the background to black |
| Container (obj) | radius 7, pad 16, gap 10, background `#292831`, border 2 `#293031`, drawn after the children |
| Button | radius 10, pad 10 (top, bottom) and 16 (sides), background `#2095f6` unless set; pressed: 2 px larger on each side, colours darkened (filter opacity 35 of 255) |
| Arc | track 12 wide `#293031`, indicator `#2095f6`, round ends; knob: circle, 5 px wider than the ring on each side |
| Slider | track `#2095f6` at opacity 51 unless set, indicator `#2095f6`, round; knob 5 px wider on each side |
| Switch | track `#293031`, on: `#2095f6`; knob `#ffffff`, 3 px inside the edge |
| Tab bar | background `#292831`; current tab: text and 4 px line below `#2095f6`, background the same blue at opacity 51 |
| Checkbox | box radius 3, border 2, background `#292831`; checked: `#2095f6` with the tick symbol. The page code changes both, see the form |
| Drop-down list | closed: container look, pad 10. Open: radius 7, max. height 260, line distance 16, chosen line on `#2095f6` |
| Roller | container look, line distance 16, centred, chosen line on `#2095f6` unless set |
| Text field, spin box | container look, pad 10; hint text `#626162` |
| Keyboard | background as screen, pad and gap 5; keys radius 7, `#292831`, special keys `#293031` |
| Scroll bar | 4 px wide, 6 px from the edge, `#626162` at opacity 102, 255 while scrolling |

## 4. Behaviour of all pages

| Item | Behaviour |
|---|---|
| Refresh | In every pass of the main loop the shown page reads the shared state again (dimmed or dark: every 7th pass). Texts and colours change at once. Only the shown page is refreshed; the two menu pages together |
| Buttons (btn) | colours change over 80 ms when pressed; after release they wait 70 ms and change back over 80 ms (LVGL's theme default) |
| Image buttons | change at once |
| Switch | the knob moves in 120 ms |
| Tabs | the content changes at once, no sliding |
| Tap | acts on release ("clicked") |
| Long press | after 400 ms, then a repeat every 100 ms (LVGL's defaults, read every 30 ms). Measured: first step 560 ms after the touch, then every 120 ms. **Release after a long press counts as one more tap** |
| "-" and "+" | the text in the button takes the pressed colour together with the button |
| Dimming | after the dim time (default 30 s) the backlight drops at once to the dimmed value, after the off time (60 s) to 0. Both count from the last touch. **The page stays**: after waking the same page is shown |

### Images
All icons are white shapes with transparency. Their colour comes from LVGL's image recolouring: "recolour `#292829` opacity 200" mixes 200/255 of that grey into the white.
Two looks occur everywhere: **lit** (recolour opacity 0, white) and **unlit** (with recolour). Names and sizes: `firmware/components/screen/assets/screen_assets.h`.

## 5. Bar
On every page.

| Element | Kind | Box | Placement | Look (beyond the theme) |
|---|---|---|---|---|
| `bar` | obj | 0, 0, 480 x 32 | 100% x 32, flex row, end/start/start, pad 0, gap 0/0 | no background, no border, radius 0 |
| · `bar_address_box` | obj | 0, 0, 400 x 32 | auto x 32, grows (1), pad 8 | no background, no border, radius 0 |
| · · `bar_address` | label | 8, 8, 76 x 16 | content x content, left middle +0,+0 | text #6a6d6a |
| · `bar_icons` | obj | 400, 0, 80 x 32 | 80 x 32, flex row, end/start/start, pad 8, gap 0/8 | no background, no border, radius 0 |
| · · `bar_wifi` | img `bar_wifi` | 408, 8, 16 x 16 | content x content | original colour |
| · · `bar_bluetooth` | img `bar_bluetooth` | 432, 8, 16 x 16 | content x content | recolour #292829 opacity 200 |
| · · `bar_opentherm` | img `bar_opentherm` | 456, 8, 16 x 16 | content x content | original colour |

| Part | Shows | Condition |
|---|---|---|
| Address | `<a.b.c.d>` | station has an address |
| | `<a.b.c.d> setup` | no station address, set-up network is on |
| | `WiFi: connecting...` | otherwise |
| Wi-Fi icon | lit | station has an address |
| Bluetooth icon | lit | source is Bluetooth, it has given a value since it was chosen and has not failed (state `heating/bluetooth_failed`). Unlit, not hidden, for the other sources |
| OpenTherm icon | lit | last valid answer at most 1149 ms ago, no fault, no service request |

Unlit: recolour `#292829`, opacity 200.

## 6. Heating page (start page)

| Element | Kind | Box | Placement | Look (beyond the theme) |
|---|---|---|---|---|
| `page_heating` | obj | 0, 34, 480 x 448 | 100% x 100%, centre +0,+2, pad 8/8/16/8, gap 0/0 | no background, no border, radius 0 |
| · `heating_ring` | arc | 40, 42, 400 x 424 | 400 x 100%, centre +0,+0 | arc 24 #292829; indicator: arc 24 #ff8100; knob: background #ffffff |
| · · `heating_modes` | obj | 114, 362, 252 x 48 | 252 x 48, centre +0,+132, flex row, center/start/center, pad 0, gap 0/20 | no background, no border, radius 0 |
| · · · `heating_heat` | imgbtn `icon_heat` | 148, 362, 48 x 48 | 48 x 48 | recolour #6a6d6a opacity 255; main+checked: original colour; main+pressed: background #292829, radius 40, original colour |
| · · · `heating_cool` | imgbtn `icon_cool` | 216, 362, 48 x 48 | 48 x 48 | recolour #6a6d6a opacity 255; main+checked: original colour; main+pressed: background #292829, radius 40, original colour |
| · · · `heating_manual` | imgbtn `icon_manual` | 216, 362, 48 x 48 | 48 x 48 | recolour #6a6d6a opacity 255; main+checked: original colour; main+pressed: background #292829, radius 40, original colour |
| · · · `heating_off` | imgbtn `icon_off` | 284, 362, 48 x 48 | 48 x 48 | recolour #6a6d6a opacity 255; main+checked: original colour; main+pressed: background #292829, radius 40, original colour |
| · · `heating_step_box` | obj | 174, 412, 132 x 54 | 132 x 54, centre +0,+185, flex row, space_between/start/start, pad 4 | no background, no border |
| · · · `heating_minus` | btn | 178, 416, 48 x 48 | 48 x 48 | background #000000, border 1 #9c999c, radius 48; main+pressed: background #292829, border theme #ffffff |
| · · · · `heating_minus_text` | label "-" | 195, 420, 14 x 40 | content x content, centre +0,+0 | text #9c999c, text_36; main+pressed: text #ffffff |
| · · · `heating_plus` | btn | 254, 416, 48 x 48 | 48 x 48 | background #000000, border 1 #9c999c, radius 48; main+pressed: background #292829, border theme #ffffff |
| · · · · `heating_plus_text` | label "+" | 268, 420, 21 x 40 | content x content, centre +0,+0 | text #9c999c, text_36; main+pressed: text #ffffff |
| · · `heating_room` | label "20.6°C" | 130, 191, 221 x 72 | content x content, centre +0,-27 | digits_large |
| · · `heating_status` | label "heating" | 200, 153, 80 x 22 | content x content, centre +0,-90 | text #838183, text_20 |
| · · `heating_target` | label "21.5°C" | 195, 284, 91 x 35 | content x content, centre +0,+47 | text #ff6d20, text_32 |
| `menu_button` | imgbtn `icon_menu` | 412, 52, 48 x 48 | 48 x 48, centre +196,-180 | background #000000, recolour #6a6d6a opacity 255; main+pressed: background #292829 |

**Menu button.** At the same place on every page except the menu itself and the form of the schedule.

**Ring.** Centre 240, 242, outer radius 200, width 24, from 135 degrees over the top to 45 degrees (270 degrees, clockwise, 0 = right). The box is higher than wide; the ring is at its top.
A touch more than 132 px from the centre moves the knob to that angle; inside of that the ring does not react [W, LVGL source, not run].

| What | Mode heat | cool | manual | off |
|---|---|---|---|---|
| Colour of the ring's indicator | `#ff8100` | `#08a1ee` | `#00898b` | `#292829` (invisible on the track) |
| Lowest, highest value | `RoomSpMin`, `RoomSpMax` | same | 10, CH max in effect (spec 02) | as heat |
| Ring and target show | `roomSp` | `roomSp` | `manualSetpoint` | `roomSp` |
| Large number shows | room temperature | same | flow temperature | room temperature |
| Colour of the target | `#ff6d20` | `#08a1ee` | `#ff6d20` | `#ff6d20` |
| Lit button | flame | snowflake | hand | power sign |

- The snowflake is hidden unless the boiler offers cooling or the mode is cool. The three or four buttons stay centred with a gap of 20.
- Mode buttons act on tap: the mode is stored, ring and texts follow in the next pass.

**Numbers.** `%.1f°C`: one decimal, rounded by the C library from the 32-bit value (20.65 -> 20.6, because the stored value is a little smaller; -0.04 -> `-0.0`), no space before `°C`.
Unknown = `nan°C`. The target has one decimal if ten times `RoomSpStep` is a whole number, otherwise two (step 0.25: `21.25°C`). The texts are centred.

**Changing the target.** "-" and "+": one step of `RoomSpStep` (manual: 1 °C) per tap or repeat. Ring: value rounded to a multiple of `RoomSpStep`, half up.
**Manual mode too:** the ring uses `RoomSpStep` there, not 1 °C. Measured with steps of 0.25, 0.5, 1 and 2: position 42.14 gives 42.25, 42.0, 42.0 and 42.0; position 69.62 gives 69.5, 69.5, 70.0 and 70.0.
While the finger moves, the setting receives every new rounded value at once (also those on the way: the knob runs to the finger at 720 degrees per second at most, LVGL's default). The knob stays under the finger
and jumps to the rounded value after the finger is lifted. If the rounded value lies above the limit (step 2, limit 55: 56), the text shows it while touched, nothing is stored, and the last stored value returns.
A value outside of the limits, or mode off, changes nothing.

**Status line.** First line that applies. Page (`c_error`, `uiError`, 03c) and screen take it from one function in the original [C 0x4202cb3c], and in ours (`core/include/ot3/trouble.h`), so the words are the same. Those marked "ours" are only on the screen, because the page has notices of its own for them.

| Condition | Text | Colour |
|---|---|---|
| no valid answer from the boiler for more than 60 s; the start counts as an answer (spec 02, 4.12) | `OT conn loss` | `#de3441` |
| fault bit | `Boiler error <code>`, then in brackets, separated by `, `, the texts of the flags: 1 `service required`, 4 `low water pressure`, 8 `gas/flame fault`, 16 `air pressure fault`, 32 `water over-temp`. No flag with a text (2, 64, 128 have none): no brackets | same |
| service bit | `Boiler service` | same |
| the chosen room source has failed, or has given no value since it was chosen (an old value of another source does not count; states `heating/sensor_error`, `heating/bluetooth_failed`) | `Sensor error` | same |
| **ours (decision 68):** start without Bluetooth, MQTT and weather after several crashes; without the network too | `Reduced after crashes`; `No Wi-Fi after crashes` | same |
| **ours (F01):** the built-in sensor stands in for the chosen one | `Built-in sensor in use` | same |
| **ours (B144, B165):** settings could not be opened at the start, or the storage has refused a setting, the target or a hold (or its end) that is in use | `Storage error` | same |
| MQTT set up and started, not connected | `MQTT error: <text>`, without a text `MQTT error: Disconnected` | same |
| mode off | `off` | `#838183` |
| mode heat or manual: boiler reports heating and flame | `heating` | same |
| mode cool: cooling reported or requested | `cooling` | same |
| otherwise | `idle` | same |

A long line is not wrapped or shortened: it is centred, runs over the ring and is cut at x = 40 and x = 440 (state `heating/fault_all_texts`).

## 7. Menu
Two pages with four tiles each. The menu button of the other pages always opens page 1. A tap anywhere on a tile opens its page. Tiles do not change while pressed. The menu button is hidden here.

### Page 1

| Element | Kind | Box | Placement | Look (beyond the theme) |
|---|---|---|---|---|
| `page_menu1` | obj | 16, 32, 448 x 448 | 448 x 100%, centre +0,+0, flex row_wrap, start/start/start, pad 8, gap 8/8 | no background, no border |
| · `menu_heating` | obj | 24, 40, 212 x 212 | 212 x 212 | background #181c18, border 1 #313431, radius 8 |
| · · `menu_heating_ring` | arc | 40, 56, 180 x 180 | 180 x 180, centre +0,+0 | arc theme #292829; indicator: arc theme #ff6d20; knob: background #ffffff |
| · · · `menu_heating_room` | label "20.6°C" | 80, 112, 101 x 35 | content x content, centre +0,-17 | text #ffffff, text_32 |
| · · · `menu_heating_target` | label "21.5°C" | 92, 158, 76 x 29 | content x content, centre +0,+26 | text #ff6d20, text_26 |
| · · `menu_heating_text` | label "Central Heating" | 73, 224, 114 x 16 | content x content, centre +0,+86 | text #6a6d6a |
| · `menu_water` | obj | 244, 40, 212 x 212 | 212 x 212 | background #181c18, border 1 #313431, radius 8 |
| · · `menu_water_ring` | arc | 260, 56, 180 x 180 | 180 x 180, centre +0,+0 | arc theme #292829; knob: background #ffffff |
| · · · `menu_water_temperature` | label "48.2°C" | 298, 112, 105 x 35 | content x content, centre +0,-17 | text #ffffff, text_32 |
| · · · `menu_water_target` | label "55°C" | 320, 158, 60 x 29 | content x content, centre +0,+26 | text #2095f6, text_26 |
| · · `menu_water_text` | label "Hot Water" | 313, 224, 74 x 16 | content x content, centre +0,+86 | text #6a6d6a |
| · `menu_sensor` | obj | 24, 260, 212 x 212 | 212 x 212 | background #181c18, border 1 #313431, radius 8 |
| · · `menu_sensor_text` | label "Sensor" | 105, 444, 50 x 16 | content x content, centre +0,+86 | text #6a6d6a |
| · · `menu_sensor_icon` | img `sensor_builtin` | 98, 334, 64 x 64 | content x content, centre +0,+0 | - |
| · `menu_schedule` | obj | 244, 260, 212 x 212 | 212 x 212 | background #181c18, border 1 #313431, radius 8 |
| · · `menu_schedule_text` | label "Schedule" | 316, 444, 69 x 16 | content x content, centre +0,+86 | text #6a6d6a |
| · · `menu_schedule_icon` | img `menu_schedule` | 318, 334, 64 x 64 | content x content, centre +0,+0 | - |
| `menu_next` | imgbtn `arrow_right` | 418, 228, 56 x 56 | 56 x 56, centre +206,+0 | background #000000, border 1 #313431, radius 16, recolour #6a6d6a opacity 255; main+pressed: background #292829, original colour |

### Page 2

| Element | Kind | Box | Placement | Look (beyond the theme) |
|---|---|---|---|---|
| `page_menu2` | obj | 16, 32, 448 x 448 | 448 x 100%, centre +0,+0, flex row_wrap, start/start/start, pad 8, gap 8/8 | no background, no border |
| · `menu_wifi` | obj | 24, 40, 212 x 212 | 212 x 212 | background #181c18, border 1 #313431, radius 8 |
| · · `menu_wifi_text` | label "WiFi" | 114, 224, 33 x 16 | content x content, centre +0,+86 | text #6a6d6a |
| · · `menu_wifi_signal` | slider | 87, 101, 86 x 90 | 86 x 90, centre +0,+0 | no background, background image menu_wifi recolour #292829 opacity 255; indicator: no background, background image menu_wifi; knob: no background |
| · · `menu_wifi_name` | label "Home" | 109, 78, 44 x 16 | content x content, centre +1,-60 | - |
| · `menu_display` | obj | 244, 40, 212 x 212 | 212 x 212 | background #181c18, border 1 #313431, radius 8 |
| · · `menu_display_text` | label "Display Settings" | 291, 224, 118 x 16 | content x content, centre +0,+86 | text #6a6d6a |
| · · `menu_display_icon` | img `menu_display` | 318, 114, 64 x 64 | content x content, centre +0,+0 | - |
| · `menu_info` | obj | 24, 260, 212 x 212 | 212 x 212 | background #181c18, border 1 #313431, radius 8 |
| · · `menu_info_text` | label "System Info" | 87, 444, 86 x 16 | content x content, centre +0,+86 | text #6a6d6a |
| · · `menu_info_icon` | img `menu_sysinfo` | 98, 334, 64 x 64 | content x content, centre +0,+0 | - |
| · `menu_reset` | obj | 244, 260, 212 x 212 | 212 x 212 | background #181c18, border 1 #313431, radius 8 |
| · · `menu_reset_text` | label "Reset Settings" | 297, 444, 106 x 16 | content x content, centre +0,+86 | text #6a6d6a |
| · · `menu_reset_icon` | img `menu_reset` | 318, 334, 64 x 64 | content x content, centre +0,+0 | - |
| `menu_previous` | imgbtn `arrow_left` | 6, 228, 56 x 56 | 56 x 56, centre -206,+0 | background #000000, border 1 #313431, radius 16, recolour #6a6d6a opacity 255; main+pressed: background #292829, original colour |

The arrow to the right is shown on page 1 only, the one to the left on page 2 only. They lie above the tiles and change the page on tap.

| Part | Rule |
|---|---|
| Ring "Central Heating" | colour, range and value as on the heating page (section 6), arc width 12. Not adjustable here |
| Upper number | as the large number of the heating page, `%.1f°C` |
| Lower number | target of the heating page, **always one decimal** (21.25 is shown as `21.2°C`), always `#ff6d20`, also in mode cool |
| Ring "Hot Water" | `#08a1ee`, off: `#292829`; 30 to 80 °C |
| Its numbers | hot-water temperature `%.1f°C`; target without decimals, `%.0f°C` |
| Sensor icon | by source: 0 `sensor_builtin`, 1 `sensor_mqtt`, 2 `sensor_bluetooth`, 3 `sensor_external` |
| Wi-Fi sign | connected: white; otherwise `#292829`. Built as a slider from 0 to 100 with the picture as track (dark) and as indicator (white); only 0 and 100 occur, so it does not show the signal strength |
| Wi-Fi text, connected | name of the stored network, also if it is wider than the tile: centred, cut at the edges of the tile |
| name of 32 characters | see S4 |
| not connected | name, new line, `disconnected`; both lines start at the same left edge |
| no network stored | `NOT CONFIGURED` |
| reading the network failed | `CFG GET ERROR` |

## 8. Hot-water page
Like the heating page, 2 px higher.

| Element | Kind | Box | Placement | Look (beyond the theme) |
|---|---|---|---|---|
| `page_water` | obj | 0, 32, 480 x 448 | 100% x 100%, centre +0,+0, pad 8/8/16/8, gap 0/0 | no background, no border, radius 0 |
| · `water_ring` | arc | 40, 40, 400 x 424 | 400 x 100%, centre +0,+0 | arc 24 #292829; indicator: arc 24 theme; knob: background #ffffff |
| · · `water_modes` | obj | 148, 360, 184 x 48 | 184 x 48, centre +0,+132, flex row, center/start/center, pad 0, gap 0/10 | no background, no border, radius 0 |
| · · · `water_on` | imgbtn `icon_water` | 187, 360, 48 x 48 | 48 x 48 | recolour #6a6d6a opacity 255; main+checked: original colour; main+pressed: background #292829, radius 40, original colour |
| · · · `water_off` | imgbtn `icon_off` | 245, 360, 48 x 48 | 48 x 48 | recolour #6a6d6a opacity 255; main+checked: original colour; main+pressed: background #292829, radius 40, original colour |
| · · `water_step_box` | obj | 174, 410, 132 x 54 | 132 x 54, centre +0,+185, flex row, space_between/start/start, pad 4 | no background, no border |
| · · · `water_minus` | btn | 178, 414, 48 x 48 | 48 x 48 | background #000000, border 1 #9c999c, radius 48; main+pressed: background #292829, border theme #ffffff |
| · · · · `water_minus_text` | label "-" | 195, 418, 14 x 40 | content x content, centre +0,+0 | text #9c999c, text_36; main+pressed: text #ffffff |
| · · · `water_plus` | btn | 254, 414, 48 x 48 | 48 x 48 | background #000000, border 1 #9c999c, radius 48; main+pressed: background #292829, border theme #ffffff |
| · · · · `water_plus_text` | label "+" | 268, 418, 21 x 40 | content x content, centre +0,+0 | text #9c999c, text_36; main+pressed: text #ffffff |
| · · `water_temperature` | label "48.2°C" | 130, 189, 221 x 72 | content x content, centre +0,-27 | digits_large |
| · · `water_status` | label "Heating" | 199, 151, 82 x 22 | content x content, centre +0,-90 | text #2095f6, text_20 |
| · · `water_target` | label "55.0°C" | 190, 282, 101 x 35 | content x content, centre +0,+47 | text #2095f6, text_32 |

| Part | Rule |
|---|---|
| Ring | centre 240, 240; on `#08a1ee`, off `#292829`; 30 to 80 °C |
| Large number | hot-water temperature of the boiler, `%.1f°C` |
| Target | `dhwSp`, `%.1f°C`, always `#2095f6` |
| Upper line | the fixed text `Heating` in `#2095f6`, in every state, also when hot water is off. Faults and link loss are not shown on this page |
| Buttons | drop = on, power sign = off; the lit one is the present mode |
| "-", "+" | 1 °C per tap or repeat, 30 to 80; nothing happens when off |
| Moving the ring | whole degrees, cut off, not rounded (47.9 gives 47); stored while the finger moves; nothing is stored when off |

## 9. Sensor page

| Element | Kind | Box | Placement | Look (beyond the theme) |
|---|---|---|---|---|
| `page_sensor` | obj | 0, 32, 480 x 448 | 100% x 100%, centre +0,+0, pad 8, gap 0/0 | no background, no border, radius 0 |
| · `sensor_panel` | obj | 8, 40, 464 x 432 | 100% x 100%, centre +0,+0, flex row_wrap, center/center/start, pad 8 | background #000000, border theme #313431 |
| · · `sensor_title_box` | obj | 18, 50, 444 x 48 | 100% x 48, flex row, center/center/center | **no theme styles** |
| · · · `sensor_title` | label "Sensor Settings" | 161, 63, 158 x 22 | content x content | text #6a6d6a, text_20 |
| · · `sensor_tiles` | obj | 18, 108, 444 x 260 | 100% x content, flex row_wrap, center/center/center, pad 40/0/20/0, gap 20/40 | **no theme styles** |
| · · · `sensor_builtin` | obj | 50, 148, 100 x 90 | 100 x 90, flex column_wrap, center/center/center, gap 8/0 | **no theme styles** |
| · · · · `sensor_builtin_icon` | img `sensor_builtin` | 68, 149, 64 x 64 | content x content | recolour #292829 opacity 255 |
| · · · · `sensor_builtin_text` | label "Built-In" | 73, 221, 54 x 16 | content x content | text #292829 |
| · · · `sensor_external` | obj | 190, 148, 100 x 90 | 100 x 90, flex column_wrap, center/center/center, gap 8/0 | **no theme styles** |
| · · · · `sensor_external_icon` | img `sensor_external` | 208, 149, 64 x 64 | content x content | recolour #292829 opacity 255 |
| · · · · `sensor_external_text` | label "External" | 210, 221, 60 x 16 | content x content | text #292829 |
| · · · `sensor_mqtt` | obj | 330, 148, 100 x 90 | 100 x 90, flex column_wrap, center/center/center, gap 8/0 | **no theme styles** |
| · · · · `sensor_mqtt_icon` | img `sensor_mqtt` | 348, 149, 64 x 64 | content x content | recolour #292829 opacity 255 |
| · · · · `sensor_mqtt_text` | label "MQTT" | 359, 221, 41 x 16 | content x content | text #292829 |
| · · · `sensor_bluetooth` | obj | 190, 258, 100 x 90 | 100 x 90, flex column_wrap, center/center/center, gap 8/0 | **no theme styles** |
| · · · · `sensor_bluetooth_icon` | img `sensor_bluetooth` | 208, 259, 64 x 64 | content x content | recolour #292829 opacity 255 |
| · · · · `sensor_bluetooth_text` | label "Bluetooth" | 203, 331, 74 x 16 | content x content | text #292829 |
| · · `sensor_ble_row` (hidden at first) | obj | 18, 378, 444 x 48 | 100% x content, flex row, start/center/start, pad 0/16/0/16, gap 0/4 | **no theme styles** |
| · · · `sensor_ble_list` | dropdown | 34, 382, 360 x 40 | auto x content, grows (1) | - |
| · · · `sensor_ble_scan_box` | obj | 398, 378, 48 x 48 | 48 x 48 | **no theme styles** |
| · · · · `sensor_ble_scan` | img `icon_refresh` | 398, 378, 48 x 48 | content x content, centre +0,+0 | background #000000, recolour #6a6d6a opacity 255; main+pressed: original colour |

| Part | Rule |
|---|---|
| Tiles | order built-in, external, MQTT, Bluetooth (values of `tempSource`: 0, 3, 1, 2). The chosen one: icon white, text `#ffffff`. The others: recolour `#292829` opacity 200, text `#292829`. A tap on a tile (100 x 90) chooses it at once; there is no pressed look |
| Row with list and scan button | only with the source Bluetooth, otherwise hidden; the tiles stay where they are |
| Scan | starts by itself **once after a start of the device**: as soon as this page is shown with source Bluetooth. Opening the page again, a tap on the Bluetooth tile or changing the source to and fro starts no other one, also if nothing was found [E]. A tap on the round arrow starts one, but does nothing while one runs or while the Bluetooth part is not ready [C 0x4202c0ac, 0x4203a608; the emulator's stand-in says yes every time]. While it runs the arrow turns clockwise, 360 degrees in 2000 ms, even speed, without end; afterwards it stands at 0 degrees |
| List | addresses, one per line, small letters with `:`. In every pass with source Bluetooth the stored address, then each found one, is appended **if the list does not have it yet**; so the stored address comes first at the first filling. A tap on the round arrow that starts a scan empties the list (0x42014b0c) and the scan empties the found addresses (0x4203a608), so the list is filled again from the start: stored address, then the others as they are found; the **number** of the chosen line stays, so another address may stand there (B132) [E with both steps]. Otherwise the list only grows: fewer or other results and leaving the page remove or move nothing [E]. One empty line only as long as nothing is stored and nothing was found |
| Open list | opens upwards (no room below), directly above the field, as wide as the field, as high as its lines; chosen line on `#2095f6`, pressed line darkened. Arrow of the field: LVGL's "down" symbol, also when open |
| Choosing | shows the address in the field. It is **stored when the menu button is tapped** (B67). The menu button stores the line in the field whether or not the list was touched (S5), but only with source Bluetooth, and never an empty line [E]. A choice made before the source was changed is still there when Bluetooth is chosen again [E] |
| List open while an address is added | the list stays open, but its text is freed memory: an empty list in the emulator [E]. **B134**; ours: an open list does not change, new addresses are added when it is closed (`design-decisions.md` no. 36) |
| Tap on the lower edge of the open list | chooses an empty line after the last one: the line count includes the empty text of the start [E]. **B134**; ours: the last line |

## 10. Schedule page

| Element | Kind | Box | Placement | Look (beyond the theme) |
|---|---|---|---|---|
| `page_schedule` | obj | 0, 32, 480 x 448 | 100% x 100%, centre +0,+0, pad 8, gap 0/0 | no background, no border, radius 0 |
| · `schedule_panel` | obj | 8, 40, 464 x 432 | 100% x 100%, centre +0,+0, flex row_wrap, center/center/space_between, pad 8 | background #000000, border theme #313431 |
| · · `schedule_title_box` | obj | 18, 50, 444 x 48 | 100% x 48, flex row, center/center/center | **no theme styles** |
| · · · `schedule_switch` | switch | 295, 62, 50 x 25 | 50 x 25, centre +80,+0 | - |
| · · · `schedule_title` | label "Schedule" | 192, 63, 95 x 22 | content x content | text #6a6d6a, text_20 |
| · · `schedule_days` | tabview | 18, 105, 444 x 300 | 100% x 300, flex column, start/start/start | - |
| · · · `schedule_days/0` | btnmatrix | 18, 105, 444 x 50 | 100% x 50 | - |
| · · · `schedule_days/1` | obj | 18, 155, 444 x 250 | 100% x auto, grows (1), flex row, start/start/start | **no theme styles** |
| · · · · `schedule_mo` | obj | 18, 155, 444 x 250 | 100% x 100%, flex row_wrap, start/start/start, pad 4/0/4/0, gap 4/4 | - |
| · · · · · `schedule_sample_row` | obj | 18, 159, 444 x 50 | 100% x 50, pad 0 | scrollbar: border theme #000000 |
| · · · · · · `schedule_sample_time` | label "21.5 °C" | 217, 173, 243 x 22 | content x content, right middle +0,+0, pad 0/350/0/0 | text_20 |
| · · · · · · `schedule_sample_temperature` | label "06:00" | 54, 173, 406 x 22 | content x content, right middle +0,+0, pad 0/180/0/0 | text #ff6d20, text_20 |
| · · · · · · `schedule_sample_delete` | imgbtn `icon_delete` | 392, 160, 48 x 48 | 48 x 48, right middle -20,+0 | background #292831, recolour #6a6d6a opacity 255; main+pressed: original colour |
| · · `schedule_add_box` | obj | 18, 412, 444 x 50 | 100% x 50 | no background |
| · · · `schedule_add` | imgbtn `icon_add` | 216, 413, 48 x 48 | content x 48, centre +0,+0 | background #000000, recolour #6a6d6a opacity 255; main+pressed: original colour |

The first row carries the name `schedule_sample_row` in the table and in the JSON, the others `schedule_mo/1`, `/2`, ...: only a matter of names, all rows are alike.

`schedule_tu` to `schedule_su` are the same as `schedule_mo`, each 444 px further to the right.

| Part | Rule |
|---|---|
| Switch | on = schedule used; acts at once |
| Tabs | `Mo` `Tu` `We` `Th` `Fr` `Sa` `Su`, text_14. Opens with the tab shown last, after a start with Monday. A tap changes the day at once. **Swiping left or right over the rows changes the day too** (LVGL's tab view, content follows the finger) |
| Rows | one per point. Built like `schedule_sample_row`, 54 px apart: time as stored (`06:00`); temperature = the number as stored, a space and `°C` (`18 °C`, `16.5 °C`); delete button. Entries that never act (03b, 4.1) have a row, too: `25:00` as stored; without `t` the text is `Text`, without `v` it is `null °C` [E]. Ours: `--:--` and `-- °C` (`../docs/design-decisions.md`, no. 69) |
| Order | by time; points with the same time in the order they were added. The same time can occur twice |
| The sample row | belongs to the page as built (`23:44`, `23.5 °C`) and is removed as soon as the stored schedule is read. It stays if the stored text is not valid JSON |
| More than 4 rows | the list scrolls up and down with the finger, with momentum and spring at the ends; scroll bar at the right |
| Delete | removes the point at once, without a question, and stores the schedule. Of several points with the same time it removes the first one, whichever row was tapped [E]: 06:00 with 20, 21 and 22, second row tapped twice: 20 goes, then 21. A row without a time stays: nothing is deleted [E]. Ours: the row that was tapped (`../docs/design-decisions.md`, no. 69) |
| Opening the page | the chosen day stays, but every list is at its top again [E] |
| Unreadable schedule while the page is shown | the old rows stay; their delete buttons do nothing [E] |
| Change of the day by a swipe | 30, 60 and 100 px in 200 ms: none; 200 px: the next day [E] |
| Round "+" | opens the form (section 11) |
| Empty day | no rows, no text |

## 11. Form "Add set point"
Lies over the schedule page, inside its frame; title, tabs, rows and "+" are hidden behind it. The menu button is hidden while it is open. Built as a tab view with a single tab, whose name is the title.

| Element | Kind | Box | Placement | Look (beyond the theme) |
|---|---|---|---|---|
| `form` | tabview | 18, 50, 444 x 412 | 100% x 100%, centre +0,+0, flex column, start/start/start | - |
| · `form/0` | btnmatrix | 18, 50, 444 x 50 | 100% x 50 | items+checked: text #6a6d6a, text_20, background #292829, no border |
| · `form/1` | obj | 18, 100, 444 x 362 | 100% x auto, grows (1), flex row, start/start/start | **no theme styles** |
| · · `form_page` | obj | 18, 100, 444 x 362 | 100% x 100%, flex row_wrap, start/center/space_between, pad 4 | - |
| · · · `form_days` | obj | 22, 104, 436 x 28 | 100% x content, flex row, space_between/start/center, pad 4 | **no theme styles** |
| · · · · `form_mo` | checkbox "Mo" | 26, 108, 50 x 20 | content x content | indicator: no border; indicator+checked: background #292831 |
| · · · · `form_tu` | checkbox "Tu" | 92, 108, 46 x 20 | content x content | indicator: no border; indicator+checked: background #292831 |
| · · · · `form_we` | checkbox "We" | 154, 108, 52 x 20 | content x content | indicator: no border; indicator+checked: background #292831 |
| · · · · `form_th` | checkbox "Th" | 222, 108, 46 x 20 | content x content | indicator: no border; indicator+checked: background #292831 |
| · · · · `form_fr` | checkbox "Fr" | 284, 108, 43 x 20 | content x content | indicator: no border; indicator+checked: background #292831 |
| · · · · `form_sa` | checkbox "Sa" | 343, 108, 45 x 20 | content x content | indicator: no border; indicator+checked: background #292831 |
| · · · · `form_su` | checkbox "Su" | 404, 108, 47 x 20 | content x content | indicator: no border; indicator+checked: background #292831 |
| · · · `form_values` | obj | 22, 156, 436 x 222 | 100% x content, flex row, space_around/center/center | **no theme styles** |
| · · · · `form_ring` | arc | 32, 156, 222 x 222 | 222 x 222, flex row, center/center/center, pad 4/0/0/4 | arc 16 #292829; indicator: arc 16 #ff6d20; knob: background #ffffff |
| · · · · · `form_temperature` | label "5.0°C" | 95, 248, 100 x 41 | content x content | text_38 |
| · · · · `form_hour` | roller | 275, 243, 62 x 48 | content x 48 | text_20; selected: background #292829 |
| · · · · · `form_hour/0` | roller_label | 293, 256, 26 x 896 | auto x auto, top left +0,-5 | - |
| · · · · `form_colon` | label ":" | 358, 256, 5 x 22 | content x content | text_20 |
| · · · · `form_minute` | roller | 384, 243, 63 x 48 | content x 48 | text_20; selected: background #292829 |
| · · · · · `form_minute/0` | roller_label | 402, 256, 27 x 2264 | auto x auto, top left +0,-5 | - |
| · · · `form_buttons` | obj | 22, 402, 436 x 56 | 100% x content, flex row, space_around/start/start, pad 4/0/4/0 | **no theme styles** |
| · · · · `form_add` | btn | 81, 406, 100 x 48 | 100 x 48, flex row, center/center/center | no background, border 1 #9c999c |
| · · · · · `form_add_text` | label "Add" | 116, 422, 30 x 16 | content x content | text #9c999c |
| · · · · `form_cancel` | btn | 299, 406, 100 x 48 | 100 x 48, flex row, center/center/center | no background, border 1 #9c999c |
| · · · · · `form_cancel_text` | label "Cancel" | 324, 422, 49 x 16 | content x content | text #9c999c |

| Part | Rule |
|---|---|
| Background | `#101418` (theme), the title bar `#292829`; nothing of the page below is visible |
| Title bar | `Add set point`, one tab as wide as the form |
| Weekdays | checkboxes with the text at the right; several can be ticked. When the form opens, only the day of the open tab is ticked |
| Checkbox | box `#292831` without a border, radius 3; ticked: the same box with a white tick (`#ffffff`) |
| Ring | centre 145, 269, outer radius 109, width 16, 135 degrees over the top to 45 degrees; 5.0 to 30.0 °C; colour `#ff6d20` in every mode. Shows `%.1f°C` in steps of 0.1 °C |
| Hour, minute | rollers 00 to 23 and 00 to 59, not endless; one line is visible, the neighbours are cut. The thrown roller stops on a full line |
| Values when it opens | after a start 5.0 °C and 00:00; later the temperature and time of the last use, also after Cancel. Only the weekdays are set anew |
| `Add` | stores the point for every ticked day and closes the form. A point with the same time is **not** replaced: there are two then. No ticked day: no point, the form closes. Works with the schedule switched off, too. If the stored schedule is not valid JSON nothing is stored and the form closes without a message |
| `Cancel` | closes the form |
| Leaving | there is no other way out: the time-outs dim the screen and keep the form |

## 12. WiFi page

| Element | Kind | Box | Placement | Look (beyond the theme) |
|---|---|---|---|---|
| `page_wifi` | obj | 0, 32, 480 x 448 | 100% x 100%, centre +0,+0, pad 8, gap 0/0 | no background, no border, radius 0 |
| · `wifi_panel` | obj | 8, 40, 464 x 432 | 100% x 100%, centre +0,+0, flex row_wrap, start/start/space_between, pad 8 | background #000000, border theme #313431 |
| · · `wifi_title_box` | obj | 18, 50, 444 x 48 | 100% x 48, flex row, center/center/center | **no theme styles** |
| · · · `wifi_title` | label "WiFi Settings" | 172, 63, 136 x 22 | content x content | text #6a6d6a, text_20 |
| · · `wifi_row` | obj | 18, 136, 444 x 48 | 100% x content, flex row, start/center/start, pad 0, gap 0/4 | **no theme styles** |
| · · · `wifi_list` | dropdown | 18, 140, 392 x 40 | auto x content, grows (1) | - |
| · · · `wifi_scan_box` | obj | 414, 136, 48 x 48 | 48 x 48 | **no theme styles** |
| · · · · `wifi_scan` | img `icon_refresh` | 414, 136, 48 x 48 | content x content, centre +0,+0 | background #000000, recolour #6a6d6a opacity 255; main+pressed: original colour |
| · · `wifi_password` | textarea | 18, 222, 444 x 40 | 100% x content | - |
| · · · `wifi_password/0` | label | 30, 234, 420 x 16 | 100% x auto, top left +0,+0 | - |
| · · `wifi_keyboard` | keyboard | 18, 300, 444 x 160 | 100% x 160 | background #000000 |

| Part | Rule |
|---|---|
| Scan | starts by itself as soon as the page is shown, but only until names have been found once since the start [E]; after that only by a tap on the round arrow, which does nothing while a scan runs. The rule in the code: page shown, state "none yet or failed" new to the page, no names found so far [C 0x420183b8], so before the first names a scan that fails after running is followed by the next one at once, each time; one that is refused at once is not repeated (1 call in 2 s, none at reopening); one that ends without names is not followed by another, also not at reopening [E]. The arrow turns as on the sensor page |
| List | names of the networks found, one per line. Until the first names arrive the field shows `SSID` in white (also during the first scan, after a failed one and if nothing was found) and the list has one empty line; later scans leave the old names and the choice while they run, if they fail and if they find nothing. When they find names, the list is made anew and its first line is chosen, also if the name chosen before is in it or the names are exactly the same [E]. **B140**; ours: the name in the field stays, and if it was not found it stays as the first line (`design-decisions.md` no. 42). An empty name would be an empty line [E] |
| Open list | below the field, over the password field and the keyboard; look as on the sensor page |
| Password | hint `Password`; typed letters turn into `•`, the last one stays readable for 1.5 s (LVGL default). No text cursor. A tap on the field changes nothing visible: the keyboard always belongs to it |
| Keyboard | LVGL's standard keyboard on black. Small letters first; keys `ABC`/`abc` and `1#` change the set. The rows are listed in the JSON (`buttons`) |
| `✓` (OK) | stores name and password, shows `WiFi settings updated.` (section 16) and restarts; also with an empty password, an empty list (name "") and while a scan runs [E] |
| Other keys | Enter puts a line break into the password. The left and right arrows move the place where letters are added. No limit of the length (70 letters are stored as 70). Password and key set are still there after leaving the page; then all letters are dots [E] |
| Keyboard symbol (lower left) | nothing: the page reacts to OK only [C 0x42015554] |

## 13. Display page

| Element | Kind | Box | Placement | Look (beyond the theme) |
|---|---|---|---|---|
| `page_display` | obj | 0, 32, 480 x 448 | 100% x 100%, centre +0,+0, pad 8, gap 0/0 | no background, no border, radius 0 |
| · `display_panel` | obj | 8, 40, 464 x 432 | 100% x 100%, centre +0,+0, flex row_wrap, start/start/space_between, pad 8/16/16/16 | background #000000, border theme #313431 |
| · · `display_title_box` | obj | 26, 50, 428 x 48 | 100% x 48, flex row, center/center/center | **no theme styles** |
| · · · `display_title` | label "Display Settings" | 157, 63, 165 x 22 | content x content | text #6a6d6a, text_20 |
| · · `display_active_text` | label "Brightness (0..255)" | 26, 123, 133 x 16 | content x content | text #6a6d6a |
| · · `display_active_row` | obj | 26, 164, 428 x 38 | 100% x 38, flex row, space_between/center/center, pad 0, gap 0/8 | **no theme styles** |
| · · · `display_active` | slider | 26, 171, 360 x 24 | 360 x 24 | background #181c18; indicator: background #ff6d20; knob: background #ffffff |
| · · · `display_active_value` | label "255" | 419, 172, 35 x 22 | content x content | text_20 |
| · · `display_dimmed_text` | label "Dim brightness (0..255)" | 26, 227, 167 x 16 | content x content | text #6a6d6a |
| · · `display_dimmed_row` | obj | 26, 268, 428 x 38 | 100% x 38, flex row, space_between/center/center | **no theme styles** |
| · · · `display_dimmed` | slider | 26, 275, 360 x 24 | 360 x 24 | background #181c18; knob: background #ffffff |
| · · · `display_dimmed_value` | label "150" | 422, 276, 32 x 22 | content x content | text_20 |
| · · `display_dim_row` | obj | 26, 331, 428 x 48 | 100% x 48, flex row, space_between/center/center | **no theme styles** |
| · · · `display_dim_text` | label "Dim time, sec (1..255; 0 - dim off)" | 26, 347, 230 x 16 | content x content | text #6a6d6a |
| · · · `display_dim_box` | obj | 272, 331, 182 x 48 | content x 48, flex row, start/center/center, pad 0/0/0/8, gap 0/16 | **no theme styles** |
| · · · · `display_dim_minus` | btn | 280, 335, 36 x 40 | 36 x content, pad 8/12/8/12 | no background, border 1 #9c999c |
| · · · · · `display_dim_minus_text` | label "-" | 294, 344, 8 x 22 | content x content, centre +0,+0 | text #9c999c, text_20 |
| · · · · `display_dim_time` | spinbox | 332, 332, 70 x 46 | 70 x content | text_20 |
| · · · · · `display_dim_time/0` | label "030" | 344, 344, 46 x 22 | content x auto, top left +0,+0 | - |
| · · · · `display_dim_plus` | btn | 418, 335, 36 x 40 | 36 x content, pad 8/12/8/12 | no background, border 1 #9c999c |
| · · · · · `display_dim_plus_text` | label "+" | 430, 344, 12 x 22 | content x content, centre +0,+0 | text #9c999c, text_20 |
| · · `display_off_row` | obj | 26, 404, 428 x 48 | 100% x 48, flex row, space_between/center/center | **no theme styles** |
| · · · `display_off_text` | label "Off time, sec (1..255; 0 - always on)" | 26, 420, 239 x 16 | content x content | text #6a6d6a |
| · · · `display_off_box` | obj | 272, 404, 182 x 48 | content x 48, flex row, start/center/start, pad 0/0/0/8, gap 0/16 | **no theme styles** |
| · · · · `display_off_minus` | btn | 280, 407, 36 x 40 | 36 x content, pad 8/12/8/12 | no background, border 1 #9c999c |
| · · · · · `display_off_minus_text` | label "-" | 294, 416, 8 x 22 | content x content, centre +0,+0 | text #9c999c, text_20 |
| · · · · `display_off_time` | spinbox | 332, 404, 70 x 46 | 70 x content | text_20 |
| · · · · · `display_off_time/0` | label "060" | 344, 416, 46 x 22 | content x auto, top left +0,+0 | - |
| · · · · `display_off_plus` | btn | 418, 407, 36 x 40 | 36 x content, pad 8/12/8/12 | no background, border 1 #9c999c |
| · · · · · `display_off_plus_text` | label "+" | 430, 416, 12 x 22 | content x content, centre +0,+0 | text #9c999c, text_20 |

| Part | Rule |
|---|---|
| Sliders | 0 to 255, whole numbers. The number at the right follows the finger and is stored while it moves; a value that arrives from elsewhere while the finger rests is overwritten by the slider's [E]; right edge fixed at x = 454. Upper slider `#ff6d20`, lower one `#2095f6` |
| Dim brightness | the screen takes the value of the lower slider as soon as the finger is down, also without a change, and follows it; after release the normal one. If the new value is below the upper slider's, the panel counts as dimmed, and the page and LVGL then run only in every 7th pass (rule: spec 05e, "How often"; S6): the normal brightness comes back 2 to 7 passes after the release, and the knob grows (34 to 38 px, theme) later than that of the upper slider. Counted in passes, not in time: the same with 40 and 60 ms per pass [E] |
| Times | spin boxes, always three digits (`030`), 0 to 255. Stored at once. No digit is marked, but a tap on a digit chooses it: "-" and "+" then change by 100, 10 or 1 until another one is tapped; after a start by 1. Box 70 px wide: taps at 12 and 22 px from its left edge give 100, at 32 and 35 px 10, from 38 px on 1. A step beyond an end stops at 0 or 255 [E] |
| "-" and "+" held | they repeat like those of the heating page, but the release after a long press adds nothing: "+" held for 1500 ms at 40 ms per pass makes 30 to 38 [E] |

## 14. System info

| Element | Kind | Box | Placement | Look (beyond the theme) |
|---|---|---|---|---|
| `page_info` | obj | 0, 32, 480 x 448 | 100% x 100%, centre +0,+0, pad 8, gap 0/0 | no background, no border, radius 0 |
| · `info_panel` | obj | 8, 40, 464 x 432 | 100% x 100%, centre +0,+0, flex row_wrap, start/start/space_between, pad 8/16/16/16 | background #000000, border theme #313431 |
| · · `info_title_box` | obj | 26, 50, 428 x 48 | 100% x 48, flex row, center/center/center | **no theme styles** |
| · · · `info_title` | label "System Info" | 180, 63, 119 x 22 | content x content | text #6a6d6a, text_20 |
| · · `info_lines` | label "Firmware version: 3.0.0<br>Up time, s: 93787<br>BLE RSSI, dBm: -61<br>BLE battery: 2950mV; 87%<br>BLE packet loss: <br>Time: 2026-01-14 18:24:00<br>Schedule: Disabled" | 26, 113, 428 x 300 | 100% x 300 | text #6a6d6a, text_20, line space 4 |
| · · `info_sleep_row` | obj | 26, 428, 428 x 25 | 100% x content, flex row, start/center/center, gap 0/10 | **no theme styles** |
| · · · `info_sleep` | switch | 26, 428, 50 x 25 | 50 x 25 | - |
| · · · `info_sleep_text` | label "Sleep mode" | 86, 433, 88 x 16 | content x content | - |

One label with one line per item, in this order:

| Line | Condition |
|---|---|
| `Firmware version: 3.0.0` | always |
| `Up time, s: 93787` | always; whole seconds since the start |
| `BLE RSSI, dBm: -61` | source Bluetooth |
| `BLE battery: 2950mV; 87%` | source Bluetooth |
| `BLE packet loss: ` | source Bluetooth; the number is missing (S3) |
| `Time: 2026-01-14 18:24:00` | time known, local time; otherwise `Time: --:--` |
| `Schedule: Enabled` or `Schedule: Disabled` | always |
| `Setpoint: ...` | only with the schedule enabled, see below |

| `Setpoint:` + | When | Evidence |
|---|---|---|
| `Undefined` | next point not looked up yet: the service looks every 20 s, and not during a hold or in the mode `cool`. Ours shows the point during a hold and at once after a start (`../docs/design-decisions.md`, no. 70) | [E] |
| `Not Set` | the schedule has no usable point | [E] |
| `Invalid` | the time of the point is not usable | [C 0x42026530] |
| `22.0° on Thu, 06:30` | next point: value with one decimal, `° on `, day `Mon` to `Sun`, time | [E] |

Switch `Sleep mode`: on = light sleep allowed (setting `sleepDisable` is false). A tap stores it.

## 15. Reset page

| Element | Kind | Box | Placement | Look (beyond the theme) |
|---|---|---|---|---|
| `page_reset` | obj | 0, 32, 480 x 448 | 100% x 100%, centre +0,+0, pad 8, gap 0/0 | no background, no border, radius 0 |
| · `reset_panel` | obj | 8, 40, 464 x 432 | 100% x 100%, centre +0,+0, flex row_wrap, start/start/start, pad 8 | background #000000, border theme #313431 |
| · · `reset_title_box` | obj | 18, 50, 444 x 48 | 100% x 48, flex row, center/center/center | **no theme styles** |
| · · · `reset_title` | label "Reset Settings" | 167, 63, 146 x 22 | content x content | text #6a6d6a, text_20 |
| · · `reset_buttons` | obj | 18, 108, 444 x 264 | 100% x content, flex row_wrap, start/start/start, pad 8, gap 16/0 | **no theme styles** |
| · · · `reset_all` | btn | 26, 116, 428 x 50 | 100% x 50 | background #181c18, border 1 #313431 |
| · · · · `reset_all_text` | label "WiFi and config reset" | 162, 133, 157 x 16 | content x content, centre +0,+0 | - |
| · · · `reset_wifi` | btn | 26, 182, 428 x 50 | 100% x 50 | background #181c18, border 1 #313431 |
| · · · · `reset_wifi_text` | label "WiFi reset" | 203, 199, 74 x 16 | content x content, centre +0,+0 | - |
| · · · `reset_config` | btn | 26, 248, 428 x 50 | 100% x 50 | background #181c18, border 1 #313431 |
| · · · · `reset_config_text` | label "Config reset" | 195, 265, 90 x 16 | content x content, centre +0,+0 | - |
| · · · `reset_restart` | btn | 26, 314, 428 x 50 | 100% x 50 | background #181c18, border 1 #313431 |
| · · · · `reset_restart_text` | label "Reset" | 220, 331, 41 x 16 | content x content, centre +0,+0 | - |

Each button acts at once, without a question: it does its work, shows its message (section 16) and restarts. Pressed: 2 px larger on each side and darkened (theme), in 80 ms.

| Button | Message |
|---|---|
| `WiFi and config reset` | `WiFi and config reset` [C] |
| `WiFi reset` | `WiFi reset` [C] |
| `Config reset` | `Config reset` |
| `Reset` (restart only) | empty |

**Ours** (`design-decisions.md` no. 82): the first three ask at the first tap: `Tap again to erase` in place of the text, or `Tap again to erase WiFi and all settings` while the settings cannot be opened (B144). A second tap on the same button acts if it begins at least 0.5 s after the question and ends within 5 s of it. The question goes after 5 s, with the menu button, with a tap on another of the three, and when the display is dimmed or dark. The last button is called `Restart` and acts at once.

## 16. Full-screen message
Shown for 3 s before a restart, after OK on the WiFi page and after each button of the reset page. It is not an LVGL page: the panel library writes directly, everything else disappears.

| Part | Value |
|---|---|
| Background | black, whole screen |
| Line 1 | the message, centred at x = 240, top at y = 200 |
| Line 2 | `Restarting...`, centred at x = 240, top at y = 226 |
| Font | LovyanGFX "Font4" (26 px high, base line 19, 1 bit, no smoothing), white. All 96 characters and widths equal to the library's file (1.3.2) [C] |
| Time | 3 s, then restart [E] |

The font belongs to the open library (`src/lgfx/Fonts/Font32rle.h`). Characters outside U+0020 to U+007F do not occur in the messages.
White on black follows from the library's defaults (`TextStyle`, base colour) [W]; no picture was taken [?].

## Defects in the original
The pictures show the original. Behaviour that we change is listed here, so that builder and tester know which differences are wanted.

| No. | Original | Ours | Evidence |
|---|---|---|---|
| S1 = **B86, Proven** | **The page changes the stored setpoint.** Showing the heating page rounds `roomSp` to a multiple of `RoomSpStep` and limits it to `RoomSpMin`..`RoomSpMax`, then stores it: 21.25 sent by Home Assistant becomes 21.5 at step 0.5. Same for `manualSetpoint` (limit CH max) and on the hot-water page for `dhwSp` (47.5 becomes 47; below 30 becomes 30). In mode off only the shown text changes. **It also happens while the screen is dimmed or dark**, because the page is still refreshed then | only a touch stores a value. The page shows the stored value as it is | [E]; cause [C 0x42015370]: moving the ring by program sends the same event as a finger. Checked independently with values by MQTT, WebSocket and `/hold`, dark screen included: stored, saved and used by the control; a hold of 16.3 is ended by it after 1 s and the old setpoint is lost. Values are limited where they arrive instead: `docs/design-decisions.md` no. 20 |
| S2 = **B88, Proven** | After a start with the target at the lowest value (heating 5.0, hot water 30) the page shows `00.0°C` until the value changes | show the value | [E]; the text is only written when the ring moves |
| S3 = **B89, Proven** | System info: the packet loss is not printed, it shifts the text. 0 %: line without a number; 3 %: `...87%E packet loss:`; 40 %: `...87%abled` | new line `BLE packet loss: 3%` | [E]; [C 0x42018fff] adds the number to the address of the text |
| S4 | WiFi tile: the name of the network | at most 32 characters of the name; it has no end mark if it has all 32 | - |
| S5 = **B132, Proven** | **The menu button of the sensor page stores a Bluetooth sensor that nobody chose.** With source Bluetooth it stores the line in the field, touched or not. If none is stored, that is the first address found: a look at the page is enough to use a neighbour's thermometer for the control | store only what the user chose | [E]: nothing stored, 3 addresses found, page opened, menu button tapped: the first one is stored. With a stored address it is line 1 and stays; an empty line is never stored |
| S6 = **B133, Proven** | While the lower brightness slider is held the slider lags behind the finger: as long as its value is below that of the upper slider, the screen counts as dimmed, and the page and LVGL run only in every 7th pass, every 350 to 490 ms at 50 to 70 ms per pass | run every pass while a finger is on the screen | [E]: LVGL draws at 40, 320, 600 and 880 ms with 40 ms per pass; with the upper slider in every pass. Finger moved by 4 px in every pass: brightness 255, 128 or 100, lower value 24 to 84: the value follows in every 7th pass; brightness 0 or 100, lower value above it: in every pass. Rule: [C 0x4201910c] |
| B58 | The first touch on a dark screen also presses the button under the finger | it only wakes the screen | [E]: 21.5 becomes 22.0 when the dark screen is touched at "+" |
| B59 | "Display off" is ignored if the off time is 0 | off | [C] |

**Decided** (`docs/design-decisions.md`, 24 to 26; the sections above still describe the original): the text "Heating" on the hot-water page (B114); the extra step on release after a long press (B115); long status lines cut at both ends (B116). An empty range of the ring divides by zero (B113). A temperature that is not known: `--°C` instead of `nan°C` (no. 74).

## Test data
`specs/vectors/05d-pages.json`, written by `tools/re/gen_vectors_05d.py`:

| Field | Meaning |
|---|---|
| `normal` | complete input of the normal state. Every state starts from it |
| `theme` | style sets of the theme, by number |
| `elements` | all elements, also hidden ones, in drawing order: `parent`, `kind`, `flags`, `box`, content (`text`, `value`, `min`, `max`, `image`, ...), `set` = styles set on the element per part and state, `theme` = theme styles in LVGL's order of search (first match wins), `resolved` = resulting values at rest |
| `states.<name>.input` | what differs from `normal`: `settings` by storage key, `values`, `flags`, link states, lists, `time` |
| `do` | touches after that. `tap` = 120 ms, then 400 ms pause; `press` = finger down (moves if already down) and time in ms; `lift` = finger up; `key` = key of a keyboard or tab. Positions are the centre of the named element or x, y |
| `settle_ms` | time until the picture; everything runs in steps of 40 ms |
| `elements`, `style_changes` | what is visible then, and styles that differ from the normal state |
| `stored`, `requests` | settings changed by the touches, scans or connections asked for |
| `mask` | areas that move all the time (turning icons); not compared |

`compare_screens.py` compares in RGB565 and reports per picture the share of equal pixels, the areas that differ and whether an area is only moved. Limits: **equal** (0 different pixels) with the imported
artwork; with free artwork the areas of replaced icons and digits go into the `--allow` file, everything else stays equal. States that show a defect of the list above differ on purpose.
Its self-test (`--self-test`) proves that a shift by 1 pixel, the smallest colour step and another text are found.

## Open questions
1. [?] The ring's touch area (132 px) is taken from LVGL's source, not run.
2. [?] Full-screen message (section 16): white on black is the library's default; no picture was taken. Texts and places come from the code.
3. [C] Messages of the two buttons that reset the WiFi: read from the code; the emulator run stopped before them.
4. [W] The last typed letter of the password stays readable for 1.5 s: LVGL's default; seen for at least 0.8 s.
5. S1 to S4 wait for the independent check.
