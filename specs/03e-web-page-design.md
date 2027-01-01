# 03e Web page: design and behaviour

Firmware 3.0.0. Source: the page files in the stock image (V27) [W], read and run in a browser against `tools/web/mock_thermostat.py`; every number below is from those files, not
from pictures. Everything is [W] unless marked otherwise. What the answers mean: 03c, 04b, 03b. Licences: `third_party/README.md`.
Our departures are collected in section 9; **the other sections already describe our page**, with the original's behaviour named where it differs.

## 1. Purpose
Show the state and change every setting from a phone or computer in the home network, without internet, app or account.

## 2. Inputs and outputs
- In: JSON answers (03c, 4), status messages over the WebSocket (03c, 4.7), the browser's colour scheme, width and clock, `localStorage` `dl_theme`, `sessionStorage` `dl_hphint`.
- Out: POST requests, WebSocket texts, both listed per action in section 6; `localStorage` and `sessionStorage` as above.
- Language: English only. No library, no framework, no font file, nothing loaded from another computer.
- Size of the original: 212,000 bytes, 70,676 bytes packed with gzip in the image. Ours must not be larger packed.

| Address | Page | Window title | Back arrow to | Tab marked |
|---|---|---|---|---|
| `/` | Home | `Home · NAME` | none | Home |
| `/dhw` | Hot water | `Hot water · NAME` | `/` | Hot water |
| `/schedule` | Schedule | `Schedule · NAME` | `/` | Menu |
| `/heating`, also `/config` | Heating | `Heating · NAME` | `/` | Menu |
| `/sensor` | Room sensor | `Room sensor · NAME` | `/` | Menu |
| `/connect` | Connectivity | `Connectivity · NAME` | `/` | Menu |
| `/system` | System | `System · NAME` | `/` | Menu |
| `/fwupdate` | Firmware update | `Firmware update · NAME` | `/system` | Menu |
| `/algo` | Hybrid algorithm | `Hybrid algorithm · NAME` | `/` | Menu |
| `/login` | Sign in | `Sign in · NAME` | no head, no tab bar | - |
| `/` of the set-up access point | Wi-Fi setup | `Wi-Fi setup · NAME` | no head, no tab bar | - |

NAME is `Open Thermostat 3` (original: the vendor's product name). **Title in the head** = the first part of the window title, except on Home: "Thermostat". Every page: UTF-8, `lang="en"`, view as wide as the device, theme colour #F7F9FA in light and #11161B in dark mode, tab picture.

## 3. Style values
Colours are given as light / dark. "x at 12 %" = colour x with 12 % opacity. "a + 28 % b" = mixed in the OKLab colour space (`color-mix(in oklab, ...)`), 72 % a and 28 % b.

| Name | Value | Name | Value |
|---|---|---|---|
| background | #F7F9FA / #11161B | blue, main colour, water | #0CA1EA |
| surface | #FFFFFF / #1E242B | dark blue (links, marked tab) | blue + 28 % black |
| surface 2 | #EEF1F4 / #252C34 | pressed blue | blue + 12 % black |
| border | #E1E6EB / #2C343D | heat | #F5821E |
| text | #11161B / #F7F9FA | strong heat | #E8590C |
| quiet text | #4B5560 / #9AA6B2 | manual | #12A594 |
| idle, off | #9AA6B2 | good | #1FA85A |
| dial track | border at 45 % | warning | #F5A623 |
| dial knob | #FFFFFF | danger | #E5484D |

| Item | Value |
|---|---|
| Font | Inter, then the system's interface font (`system-ui, -apple-system, "Segoe UI", Roboto, sans-serif`); no file is sent |
| Fixed-width font | `ui-monospace, "Cascadia Code", "SF Mono", Menlo, Consolas, monospace` |
| Base | 16 px, line height 1.5 for every text unless named otherwise, letter spacing 0 unless named; no margins; borders count into sizes (`border-box`) |
| Corner radius | small 8, middle 12, large 16, pill 999 px |
| Shadow 1 / 2 / 3, light | 0 1 2 #101828 at 6 % / 0 4 12 at 10 % / 0 12 32 at 16 % |
| Shadow 1 / 2 / 3, **only when Dark is chosen by hand** | 0 1 2 black at 40 % / 0 6 18 at 45 % / 0 16 40 at 55 %. With Auto on a dark computer the light shadows stay (as the original) |
| Movement | 120 ms (hover, press), 200 ms (dialogs, messages), 320 ms (dial); curve `cubic-bezier(.2, 0, 0, 1)`. All 0 if the browser asks for less movement |
| Focus frame | 2 px blue, 2 px outside the element, only with keyboard focus; 0 px outside for fields |
| Change of page | the browser's own cross-fade between two pages (`@view-transition`), not with less movement |
| Tabular figures | for every number that changes |

### 3.1 Page frame
- Content column in the middle: at most **480 px**, from a window width of 48 rem (768 px) **520 px**. The only difference between phone and computer; the tab bar's contents get the same width.
- Head: sticks to the top, surface, 1 px border below, padding 12 px 14 px, gap 10 px: back arrow (round button 38 px, surface 2, icon `arrow-left` 20 px, name "Back"), title 16 px bold
  (one line, cut with "…"), on Home and Hot water at the right the connection pill.
- Main part: padding 16 px, below 88 px (room for the tab bar) plus the phone's safe area. Login: below 24 px. Pages with the tab bar have the same 88 px as scroll padding at the bottom, so that a focused field does not stop behind the bar.
- Tab bar: fixed at the bottom, surface, 1 px border above. Three equal tabs, padding 8 px 0 10 px, at least 44 px high: icon 22 px, 3 px gap, word 11 px semibold (600). Colour quiet text;
  the marked tab dark blue. Tabs: Home (`thermometer`), Hot water (`droplets`), Menu (`menu`). Menu opens the dialog of 5.2 and does not change the mark.
- Connection pill: 12 px semibold, padding 5 px 11 px, gap 7 px, dot 7 px. "Connecting" at first and "Offline": quiet text on surface 2; "Online": good on good at 12 %.
- Order on top: tab bar and head 100, messages 9999.

### 3.2 Building blocks
| Block | Look |
|---|---|
| Section title | 12 px semibold, capitals, letter spacing .05 em, quiet; margin 22 px 2 px 10 px |
| Card | surface, 1 px border, radius 16, contents cut at the corners; 12 px between two cards in a row |
| Row | at least 50 px high, padding 9 px 16 px, gap 12 px, 1 px border above except the first of a card or opened section |
| Row label | takes the free width, 14 px semibold; hint below 12 px normal quiet |
| Row value | 13 px quiet, right-aligned, may break anywhere |
| Row, wrapped | label on a line of its own, value or buttons below, value left-aligned |
| Row, stacked | column with gap 6 px, padding 12 px 16 px; label with help button at the right end, field below in full width. A hint takes a line of its own |
| Row, link | the whole row is a link; hover: surface + 3 % text; at the right `chevron-right` 16 px, quiet |
| Help button | circle 20 px, surface 2, 1 px border, "?" 11 px bold quiet, line height 1; pushed to the right, before the field. Name "Help: LABEL". Hover: text colour, quiet border |
| Unit | 13 px quiet, after the field |
| Number field | 64 x 38 px (wide: 92 px), padding 7 px 8 px, centred, 14 px, tabular figures, surface 2, 1 px border, radius 8. The browser's own arrows stay and move the number about 7 px to the left |
| Text field, password, list in a stacked row | full width, 44 px high, padding 0 12 px, 14 px, surface 2, 1 px border, radius 8. List: own arrow 14 px (`chevron-down`, #6B7682) 10 px from the right, padding right 32 px |
| List in a row | 38 px high, 13 px, padding 0 30 px 0 12 px, at most 60 % wide, same arrow 9 px from the right |
| Password field | text field with 44 px free at the right for a button 36 x 36, 4 px from the top and right: icon `eye` 18 px, `eye-off` while shown; name "Show password" / "Hide password" (the second only on Login) |
| Switch | 40 x 22 px, border colour with an inner line of 1 px (text at 12 %, only while off); knob white, 18 px, 2 px from the edge, shadow 0 1 2 black at 30 %; on: good, knob moved by 18 px. Clickable height 44 px; the row grows with it to 62 px |
| Check box | 22 x 22, radius 7, border 1.5 px, surface; on: blue with white check 14 px |
| Radio button | 20 px inner circle, border 2 px, surface; on: border and inner dot (10 px) blue; gap to the text 10 px, 14 px, at least 44 px high. Description below 12 px quiet. Circle on phone and computer 24 px with its border. A group is one Tab stop (the chosen option, else the first); down and right, up and left choose the next or previous one at once, round at both ends; Enter, Space, Home, End do nothing |
| Button | at least 44 px high, padding 12 px 18 px, 15.2 px semibold, radius 8, gap 8 px; pressed: size 98 %; blocked: 50 % opacity |
| Button, small | at least 36 px high, padding 8 px 14 px, 13 px, pill shape |
| Button colours | main: white on blue, hover pressed blue. Second: text on surface 2 with 1 px border (only this kind has one, so "Discard" is 2 px wider than "Save"), hover + 6 % text. Danger: danger on danger at 12 %, hover 20 % |
| Icon box | 34 x 34, radius 9, surface 2, icon 18 px; heat or water colour where named |
| Opened section ("Advanced") | line of at least 44 px, padding 9 px 16 px, 1 px border above, 13 px semibold quiet, `chevron-down` 16 px at the right, turned by 180° while open; hover: text colour. Closed at first; a page does not remember it |
| Text under a card | 12 px quiet, margin 8 px 2 px 0 |
| Segmented choice | pill on surface 2 with 1 px border, padding 3 px, gap 2 px; parts 14 px semibold quiet, padding 7 px 16 px; marked: surface, text colour, shadow 1 |
| Stepper | pill on surface 2 with 1 px border, padding 3 px, gap 2 px; round buttons 38 px (surface, shadow 1, "−" and "+" 20 px, normal weight, line height 1, names "Decrease" and "Increase") in the browser's own font for buttons (no font is set on them; Arial in the reference pictures); value 15 px bold, at least 60 px wide plus padding 0 4 px (68 px). At a limit the button is transparent, 40 %. The value takes the focus: arrow up and right one step more, down and left one less, Home and End the limits |
| Progress bar | 6 px high, surface 2, filled part blue, moves in 0.4 s |
| Status card and row | card with rows of at least 40 px, 13 px, padding 4 px 20 px, 1 px border between; label quiet at the left, value semibold at the right, in front of it a dot 8 px (gap 6 px) if the row has a tone |
| Tones of a status row | ok: dot good, value good + 30 % text. heat, water, manual: dot in that colour. idle, off: dot idle. fault: dot danger, row danger at 8 %, label and value danger + 22 % text, bold |
| Banner | radius 12, padding 12 px 14 px, gap 10 px, 13.5 px, text colour; icon 18 px; optional button at the right; optional close button 32 px with `x` 16 px, name "Dismiss" |
| Tones of a banner | danger: icon danger, danger at 10 %, border danger at 32 %. warning: icon #8A5A00, warning at 12 %, border at 34 %. info: icon dark blue, blue at 10 %, border at 30 %. Icons `alert-triangle`, `alert-triangle`, `info`. On a dark page the warning icon keeps its colour |
| Message | at the bottom middle, 84 px above the edge, width 92 % of the window, at most 420 px; surface, 1 px border, **left border 3 px** (blue; success good; error danger), radius 12, shadow 2, padding 12 px 14 px, 13.5 px. Comes from 8 px below. 3 s, errors 5 s. At most three, 8 px apart; the oldest goes first |
| Dialog | one kind for all (menu, help, question, presets, copy day). In the middle, 24 rem wide but at most 92 % of the window, **plus** 1 px border on each side (386 px), at most 85 % high (contents scroll), opens from 8 px below and 98 % size, surface, radius 16, shadow 3; around it #080C12 at 55 %. Head: padding 16 px 16 px 12 px, title 18 px semibold, line height 1.3, close button 36 px with `x` 20 px, moved 4 px up and right, name "Close". Text 14 px quiet, padding 0 16 px 4 px (16 px below without buttons). Buttons at the right, gap 8 px, padding 14 px 16 px 16 px. Closes with x, Esc, click outside |
| Save bar | 20 px below the last card, not fixed: two buttons of equal width, gap 10 px: "Discard" (second), "Save changes" (main). Only visible while something is changed |
| Flash | a changed row shines from blue at 18 % to nothing in 1.6 s |
| Foot line (Home, Hot water, Login) | 11 px fixed-width, centred, quiet, padding 18 px 0 4 px |

### 3.3 Names and roles for screen readers
The comparison checks these, and its steps find the controls by them.

| Part | Role and name |
|---|---|
| Row with number field | field named "LABEL HINT" ("Dim after 0 = never dim"), without a hint only "LABEL"; the help button is not part of it |
| Stacked row with text field, password or list | field named "LABEL Help: LABEL": the help button stands inside the label. Without a help button "LABEL" (time zone, all fields of Login and Wi-Fi setup) |
| Switch | "LABEL" alone, without the hint; on or off. Switch, check box and the value of a stepper are own elements with a role, not the browser's controls |
| Radio button | "TITLE DESCRIPTION", inside a radio group |
| Link and link row | all its texts in order: "Hot water On · 60°", "Firmware update Install a new version from a file" |
| File field | "Firmware image A .bin file of up to 64 KB" |
| Tab bar; segmented choice | tab list with tabs, one selected. Tab bar in the original: one Tab stop, the marked tab; arrows open the next one, Enter does nothing. Ours: each tab is a stop and opens with Enter (W29) |
| Opened section | native `details` and `summary`, name = its title |
| Dialog | name = its title; close button "Close" |
| Banner | danger: alert, otherwise status. Close button "Dismiss" |
| Message | error: alert, otherwise status |
| Status card, status row | list, list item |
| Home | groups "Quick actions" (buttons "Boost +2° · 1 h", "Boost 42 min left"; the active one is pressed) and "Boiler telemetry" (the four tiles) |
| Hot water | group "Operating mode" only |
| Schedule | switch "Weekly schedule", list "Time zone", group "Day of week" (buttons "Mon 4 pts", "Thu –"; the chosen one is pressed), per point: time field "Time", stepper value "Temperature" (spin button, takes the focus) with "Decrease" and "Increase", "Delete setpoint" |
| Heating | curve editor "Heating curve editor" (role application), its handles are sliders 20 to 80 with the names in 6.10 |
| Room sensor | a found device is a button with all its texts: "a4:c1:38:... 20.7°C · 46% · batt 77% · -61 dBm", behind it "Selected" when chosen |
| Hybrid | preview: picture "Heating curve preview" |
| Icons | hidden from screen readers everywhere |
| Menu | the line of the page shown is marked as the current page |

## 4. Dial
Used on Home (heating) and Hot water. All positions in a drawing of 240 x 240 units, middle (120, 120). Width: at most 308 px, centred, 10 px above and 6 px below. Angles clockwise from the top.

| Part | Geometry and look |
|---|---|
| Track | radius 100, from 225° over 270° to 135°; 5 wide, round ends, dial track colour |
| Filled arc | same circle from 225° to the target; 6 wide, active colour. Glow: a shadow without offset in the active colour, blur 8 px x g, **always drawn, also with g = 0** (blur 0 px: the soft edge of the line becomes stronger). g = burner modulation (0..1) while heating, 0.5 while cooling, otherwise 0; on Hot water always 0 (no modulation is known there) |
| Marks | from radius 104 to 111, 2 wide, round ends, track colour at 70 %, from the minimum in equal steps. Step: span / 6 rounded to 1, 2, 5 or 10 times a power of ten (limits 1.5, 3, 7): 5..30 gives 5, 10..80 gives 10. No difference between marks before and behind the target |
| End values | centred at (80, 209) and (160, 209), 11 semibold quiet: "5°", "30°" |
| Current value | dot radius 2.4 on the ring, quiet text colour, at the room temperature (manual: flow temperature), limited to the ring |
| Knob | circle radius 8.5 on the ring, white, border 2.5 in the active colour, two shadows **one after the other**, the second made from circle and first shadow together: first 0 1 px, blur 3 px, #101820 at 22 %, then the glow (blur 6 px x g, always drawn). With g = 0 this colours the first shadow in the active colour, so the halo is orange, not grey. The area that reacts is 48 px wide |
| Keyboard focus | a blurred blue spot (68 %) of radius 7.2 inside the knob, no frame. Shown as the browser decides for focus by keyboard (`:focus-visible`); a press on the dial gives it the focus by script. So: after Tab yes; press on the ring as the first action on the page yes; after "+" or a mode button and then the ring no. Blur 2 px; grows from 20 % to full size and fades in within 320 ms (at once with less movement) |

Text in the middle, stacked and centred in the area with padding 17 % above, 12 % at the sides, 23 % below (of the width), gap 2 px:
1. label: 12 px semibold capitals, letter spacing .1 em, quiet, 7 px below;
2. value: 26 % of the smaller side, 24 to 52.8 px, weight 650, letter spacing -.02 em, line height .92, active colour; "°" behind it 9 %, 13.6 to 20.8 px, semibold, 70 %, .2 em lower, **letter spacing 0**, line height .92;
3. "Now" line: 9 %, 13.6 to 18.4 px, semibold quiet, 7 px above; dot 6 px in front (5 px gap) while the current value is on the ring;
4. status: 12 px semibold quiet, **letter spacing .01 em**, 5 px above, `flame` filled 12 px in the active colour in front while heating (cooling: `snowflake`);
5. with an error instead of 4: `alert-triangle` 13 px and the text, 12 px bold danger.
The status symbol is drawn **filled only, without its line** (12 px, active colour). The flame becomes a solid flame; of the snowflake only the four arrow tips remain as small triangles (fault B106).
Empty lines keep a height of 1.2 lines.
Before the first message with less movement: the full arc does not pulse and has full opacity.

| Mode | Label | Value | "Now" line | Status | Active colour |
|---|---|---|---|---|---|
| before the first message | Thermostat | — | | Connecting… | idle; the arc is full and pulses between 30 and 65 % every 1.6 s |
| `heat` | Heating | target, one decimal | Now 20.4° (with source, 6.1) | Heating / Idle | heat |
| `cool` | Cooling | target | Now | Cooling / Idle | water |
| `manual` | Boiler | water target | Flow 41.3°; without a value "Flow setpoint" | Heating · manual / Manual | manual |
| `off` | Off | Off | Now 20.4° | | idle; no arc, no knob, no dot; end values stay |
| `water` | Hot Water | target | Now 48.0° as above | Heating water / Idle | water |
| any with `c_error`, on Home only | as above | | | the error | danger, not in `off` |
| locked (offline, B91) | as above | — | | Offline | idle; whole dial grey, 65 % |

`c_action` counts only if it fits the mode: `heating` in `heat`, `manual`, `water`; `cooling` in `cool`. Any other pair looks like idle (status, symbol, glow, spoken text).
The Hot water dial never shows an error, also not `OT conn loss`.

Below the dial (14 px higher than its edge), one line, gap 8 px, at least 48 px high: "−" (name "Lower target"), mode buttons, "+" (name "Raise target"). Round buttons 48 px, 24 px sign with normal weight and line height 1 in the browser's own font for buttons (as the stepper; the text box is 27 px high with Arial), surface,
1 px border, shadow 1; pressed 90 %. In `off`, locked and without data they are not shown. Mode buttons: pill on surface 2, 1 px border, padding 3 px, gap 3 px; each 44 x 40 px, icon 20 px quiet;
the current mode on surface with shadow 1 in the active colour. Names: `heat` "Auto (room temp)" (`flame`), `cool` "Cool (room temp)" (`snowflake`), `manual` "Manual (boiler temp)" (`hand`),
`off` "Off" (`power`), `water` "Hot water" (`droplets`). Below, 8 px: the next change, 12 px quiet, only in `heat` (6.1); the line keeps its height when empty.

**Use.** Mouse: a press anywhere on the drawing sets the target to that angle at once, then drag. A press **on the knob** changes nothing until it moves. Finger: only the knob moves it, so that the page can be scrolled over the dial:
a round HTML element of 48 x 48 px lies over the middle of the knob, moves with it and has `touch-action: none` (browsers ignore that property on shapes inside an SVG; then the page scrolls and the drag is cancelled). In the gap at the bottom
the nearer end counts. The value snaps to steps counted from the minimum. While dragging only the display follows; **one** message is sent on release (also if the value is the old one).
"−" and "+": one step. Arrow up and right, down and left: one step; Page up and down: a tenth of the span; Home and End: limits. Each sends at once, held keys too, but **nothing is sent if the value stays the same**, for example at a limit.
A phone vibrates 8 ms at each change of the value, not at the release. Pressing the current mode does nothing.
**Target and limits per mode.** The dial keeps a target of its own per mode, so a change of mode shows the old one at once. Before a mode has got one: `manual` 60.0, the others the room target. The limits of `manual` (first 10 to 80) are kept
apart from those of the other modes (first 5 to 30); a message changes those of its own mode. The target is always shown and used **held inside the limits**, whatever the thermostat says. A field missing in a message leaves the old value.
**Screen reader:** a slider named "Heating temperature", "Boiler flow temperature" (`manual`) or "Hot water temperature" with limits and target as numbers and this text: "Target 21.0 degrees" ("Boiler flow 48.0 degrees" in `manual`),
then ", heating" while heating (nothing for cooling) and then ", ERROR" with an error; "Off" in `off`, "No data, connecting" before the first message, "Locked, offline" when locked. In these three cases the slider is disabled and cannot get the
focus. The same text stands in an invisible, politely read line that follows **every** change of it, also from the thermostat and while dragging. The mode buttons are a group "Operating mode", the current one is pressed; the error text is an alert.
**From the server:** limits, step, mode and state apply at once, the target only if the last own change (each step of a drag counts), in whatever mode, is more than **2.5 s** old.
**Very narrow** (dial area up to 250 px): paddings 15 %, 8 %, 21 %; value 22 %, "°" 8 %, "Now" 10 px, label 9 px; status line and end values hidden; the mode buttons move below "−" and "+", 38 x 38 px, the round buttons 44 px.

## 5. Common behaviour

### 5.1 Requests
- Reads ask for JSON. Settings are sent as POST with a JSON text; the answer's text is not shown.
- **401** on any page but Login: the browser goes to `/login`. Any other status outside 200 to 299 is an error "HTTP 500".
- A settings page first loads all its values. If that fails: head, tab bar and a danger banner "Failed to load settings — HTTP 500" (Schedule: "Failed to load — ..."), nothing else.
- **Repeated reads** (table in 7): the next one starts the given time after the last answer or error; errors are silent and the old values stay. In a hidden tab they stop; back in the tab they start at once.
- **WebSocket** `/ws`, on Home and Hot water: after a loss again every 5 s, and at once when the tab comes back. Broken messages are ignored. The pill follows its state.

### 5.2 Menu dialog
Title "Menu". Lines of at least 50 px, padding 8 px 4 px, gap 12 px, icon box, name 14 px semibold, `chevron-right` 16 px in the text colour (not quiet as in 3.2); hover surface 2: Schedule (`calendar`, `/schedule`), Heating (`flame`, `/heating`),
Room sensor (`thermometer`, `/sensor`), Connectivity (`wifi`, `/connect`), System (`settings`, `/system`), Firmware update (`refresh-cw`, `/fwupdate`). The line of the page shown has its icon in dark blue on blue at 12 %.

### 5.3 Settings pages
- A field is *changed* if its value differs from the loaded one; a number is read first, so "30.0" is the same as 30, and an empty field is a change (sent as `null`). Whatever else on the page needs an empty number (curve, band message, conditions) takes the loaded value. A password is changed if something is typed. While any field is changed, the save bar is visible.
- Rows with a condition appear and disappear at once with the value on the page, saved or not. A changed field that is hidden again is still saved.
- **Save changes:** only the changed fields, grouped by address, one POST per group after the other; `with` in section 6 names fields that always go along. The button is blocked meanwhile. Then message "Saved" (success).
  On an error: "Save failed — HTTP 500" (error); everything stays changed. `/save-config` of the original always answers 200; ours answers 400 for broken JSON, for a password that is too long and for fields that were left out; the page shows the text (03a 4.5).
- **Discard** puts the loaded values back. No question. Leaving the page loses changes without a question.
- Stored password: empty field with the placeholder "••••••••  (unchanged)" (two spaces).
- "?" opens a dialog titled with the field's label and the help text of section 8, line breaks kept.
- **Question before an action:** dialog with title, text, "Cancel" (second) and the action's button (danger). Closing it in any way means no.

### 5.4 Theme
"Light", "Dark", "Auto" on System apply at once and are kept in this browser only (`dl_theme`; Auto removes the entry). Every page sets the colours before anything is drawn, so nothing flashes.

### 5.5 Formats
`n1` = rounded to one decimal, a half always upwards (20.45 gives 20.5, -0.25 gives -0.2), without ",0" ("21", "4.2"); no number: "–" (n-dash). The dial alone always shows one decimal. Decimal point, no thousands sign, as sent by the thermostat. Units stand directly
behind the value on tiles and status rows ("4.2°C"), with a space where the texts below show one.

## 6. Pages
In this section: **Title** = section title; "quoted" = exact text; [says: ...] = what a sentence tells the user: its words are our own and stand in `firmware/web/js/texts*.js`; fields as *label* (hint) [`API field`, kind, range/step, unit, condition]. Numbers have the size of 3.2. POST goes to `/save-config` unless named.

### 6.1 Home
From top to bottom:
1. Danger banner, only with an error (`c_error` not empty): the original writes "Boiler fault: ERROR"; for the words see B93.
2. Dial, modes heat, manual, off; heat, cool, manual, off if `c_cool_avail`. Before the first message: limits 5 to 30, step 0.5.
3. Quick actions, only in mode heat and once a message with `holdMode` has come; margin 4 px 0 16 px, three equal buttons, gap 8 px, at least 64 px high, padding 9 px 4 px 7 px, surface, 1 px border, radius 12, contents centred
   with 2 px gap: icon 18 px in its colour, name 12.5 px semibold, line 10.5 px quiet. Pressed 98 %, blocked 50 %.

   | Button | Icon, colour | Line | Sends (POST `/hold`) |
   |---|---|---|---|
   | Boost | `zap`, heat | +2° · 1 h | `{"mode": "boost", "minutes": 60}` |
   | Away | `footprints`, manual | 16° | `{"mode": "away", "temp": 16}` |
   | Vacation | `plane`, water | 10° | `{"mode": "vacation", "temp": 10}` |

   The active one: border at 60 %, background at 10 %, line in its colour + 30 % text, semibold; line: "42 min left" (below 90 min, at least 1), "5 h left" (below 48 h), "3 d left", "ending…" after the end,
   "On" without an end; pressing it sends `{"mode": "off"}`. The texts are renewed every 30 s. All three are blocked while offline; during a request only the pressed one, until the answer or the next status message. Error: message "Hold request failed".
4. Four tiles, equal width, gap 8 px, margin 12 px 0 20 px; surface, 1 px border, radius 12, padding 10 px 8 px, centred; name 10 px semibold capitals quiet, letter spacing .05 em; value 18 px bold, 3 px below; unit 11 px semibold
   quiet. "–" without a unit until the first status answer, afterwards "–" with its unit for an unknown value.

   | Tile | Value | Unit |
   |---|---|---|
   | Flow | `n1` of the measured flow (`chTemp`) | ° |
   | Flame | whole number of `relModLevel` while `flameOn`, otherwise 0; in strong heat while `flameOn` | % |
   | Pressure | `n1` of `chWaterPressure` | bar |
   | Outside | `n1` of the outside temperature in use (`outsideTemp`) | ° |

   Pale (45 % opacity, flame value in the normal colour): tiles whose value comes from the boiler, while `otStatus` is "No connection" (B105, decision 58). "Outside" only with source 1, 3 or 6 (3 uses the boiler's value, decision 65), or while the source is not known.
5. Link card to `/dhw`, 20 px below it: icon box `droplets` in water colour, "Hot water", below "Off", "On · 60°" or "Heating · 60°", `chevron-right`.
6. **Boiler & OpenTherm**, status card:
   - "Hold", only during a hold: "Boost 23° · until 19:02" (another day: "Jan 16, 19:02", day and short month in the order and language of the browser: "16 Jan, 19:02", "16. Jan., 19:02"); without an end "Vacation 10° · On". Tone heat, manual or water.
   - "OpenTherm": `otStatus`; ok if "OK", otherwise fault.
   - "Room sensor": `sensorType`, and " · " + `sensorState` if that is not "OK"; ok or fault.
   - "CH setpoint": "PID · 47.5°": `heatingAlgorithm` as PID, Weather curve, Constant, Hybrid; the value is `chTarget`, or "off" if it is 10 or less.
7. Foot line "NAME · fw 3.0.0 · served locally" (our own version).

Line below the dial: during a hold "Boost · 23° until 19:02" ("until cancelled" without an end), otherwise with the schedule on "Auto · 21.5° at 17:00", "... at 06:30 tomorrow", "... at 06:30 Friday": the next
point later than this minute, searched over eight days. Ours (B176): the point the thermostat names (`nextPointTime`, `nextPointSetpoint`, 03c 4.3), nothing if it names none; without these fields the search of the original. Ours (B37), while the message has `holdLeft`: the time left in all three places, counted down by the page: button "42 min left", "Hold" row "Boost 23° · 42 min left", this line "Boost · 23° · 42 min left". "Now" line: " · BT", " · Remote", " · Ext" behind the value for Bluetooth, MQTT, External.
Sends by WebSocket: `c_target=21.5`, `c_mode=heat` (`cool`, `manual`, `off`). Limits of the dial: `c_min`, `c_max` of the message, step `c_step`.
Reads: `/system-status` repeatedly; `/config-state`, `/sensor-config-state`, `/schedule-state` once, errors ignored.

### 6.2 Hot water
Dial with modes water, off; 30 to 80 (ours: `w_min` to `w_max` of the message, B146), step 1, 55 before the first message. **Status**: "Water temperature" (`n1`°), "State": "Off" (off), "Heating" (water), "Idle" (idle). Foot line as Home.
Sends `w_target=61`, `w_mode=water`, `w_mode=off`. Reads nothing but the WebSocket.

### 6.3 Schedule

Ours, not the original: below a point outside "Room dial min" and "max" a hint says what it counts as (`../docs/design-decisions.md`, no. 86). Without an answer to `/config-state` there is none.
1. Card: "Weekly schedule" [says: sets the room target at the times below] switch; "Time zone": stacked list of 461 names from our table.
2. Seven day buttons, equal, gap 6 px, margin 14 px 0 12 px, at least 40 px high, surface, 1 px border, radius 8, 13 px semibold quiet: Mon to Sun, below 10 px normal "4 pts" (also "1 pts") or "–"; the chosen one white on blue. Monday first; Monday is chosen whenever the page loads, also after saving.
3. Card with the day's points, sorted by time. Row at least 56 px, padding 8 px 12 px 8 px 16 px, gap 10 px: the browser's time field (38 px high, padding 0 10 px, 14 px, look of the number field), stepper 5 to 30, step 0.5, "°";
   at the right a button 36 px with `trash` 17 px, quiet, hover danger on danger at 10 %, name "Delete setpoint". Empty: centred 13.5 px quiet, padding 22 px 16 px: [says: nothing planned for this day, the target stays as it was; a setpoint can be added below]
4. Two second buttons of equal width, 12 px below, gap 10 px: "Add setpoint", "Copy day to…".
5. Save bar with "Discard" and "Save schedule".

"Add setpoint" opens a dialog with lines like the menu (links for screen readers, not buttons), without arrow: Wake 06:30 · 21°, Away 09:00 · 17°, Comfort 17:00 · 21.5°, Sleep 22:30 · 16° (icon `flame` in heat colour from 19.5° up, otherwise `clock`;
second line 12 px quiet) and "Custom setpoint" (`plus`): 20° at 06:00 or the next free half hour. A choice adds the point and closes the dialog.
"Copy day to…" opens the dialog "Copy day to": the seven days with check boxes (lines of 44 px, gap 10 px) and the main button "Copy": the chosen days get exact copies; the day itself is left alone; the marks are cleared.
Changed = the whole state differs from the loaded one. **Save** sends `/save-schedule`: `{"skd_en": true, "skd": "<days as JSON text>", "tz_id": 353, "tz": "<rule>"}`; days `mo` to `su`, each a list of `{"t": "06:30", "v": 21}`;
without a known zone the last two are left out. Ours sends `skd_en` and `skd` only if they were changed, and asks if the week was changed elsewhere too (`../docs/design-decisions.md`, no. 73). Zones are numbered from 1 in the order of the table (1 the first name, 353 Europe/Amsterdam).
A number without a zone (0, 462) shows an empty list; a save then leaves `tz_id` and `tz` out. Then "Schedule saved" and the browser loads the page again at once, so the message is seen only for a moment (W22). Error: "Save failed — ...".
Stored text that is no JSON, or a day that is no list: counts as empty, without a message. A point without a time is shown with an empty time field, without a value as 0°; both are counted in "2 pts".

### 6.4 Heating
Loads `/config-state` and `/system-data`.
Warning banner on top while the curve is chosen on the page and the source chosen there has no value (as "Source status"; judged only at each answer, also after a new choice; W28): [says: no outside temperature, which the heating curve needs, so heating is off until there is one] (sources 1, 6; others: 9.2 D2; source 3: decision 65, heating goes on as at 0 °C).

**Heating algorithm**
- *Algorithm* [`heatingAlgorithm`, radio, stacked]: 3 "Hybrid" [says: recommended, weather curve with few short burns]; 0 "PID" [room temperature only, the default] (ours: PID first and recommended, `../docs/design-decisions.md`, no. 89); 1 "Heating curve" [by the weather, the room switches]; 2 "Constant boiler temperature" [one water temperature, the room switches]
- "Flow demand now": value "49 °C" if `chTarget` > 10.5, otherwise "none"; hint "Boiler water now 44.1° · heating" or "... · satisfied / off"; before the first answer hint "Live from the boiler", value "–"
- link "Hybrid settings" ("Governor, calibration, KPIs — dedicated page") to `/algo` [algorithm 3]
- quiet text 12.5 px [says: the present curve gives **66 °C** at −10 °C outside; on the Hybrid page use Quick setup, then enter it as *Flow at −10 °C outside*, because "Apply" overwrites that field] [3 chosen, 1 loaded or saved, slope in the field below 0]; value: offset - 10 x slope from the fields, 28 to 85. Stays after saving until the next change of a field
- *Proportional gain (Kp)* [`pidKp`, 0..99/0.1, algorithm 0]; *Integral gain (Ki)* [`pidKi`, 0..1/0.001, 0]
- "Quick tuning" [says: enters both gains, saving is up to the user] [0]: small second buttons "Gentle" (10, 0.003), "Classic" (30, 0.01); changed rows flash. Ours has "Standard" (20, 0.005, PID floor 25) before them
- *Curve offset* [`curveOffset`, 20..80/0.5, °C, 1]; *Curve slope* [`curveSlope`, step 0.1, 1]; curve editor (6.10) [1]
- *Boiler flow temperature* [`curveOffset`, 20..80, °C, 2]; the same setting as the offset, both fields follow each other
- *Stop heating at* (Relative to room target) [`hysteresisTop`, -10..10/0.1, °C, 1 or 2, with the next]; *Resume heating at* (Relative to room target) [`hysteresisBot`, same]. If the first is below the second after a change: error message [says: heating would switch on and off all the time, the first has to be higher]; saving stays possible. The message comes when one of the two fields is left with a changed value, not for other fields
- Advanced: *PID integral term (live)* [`pidIntegral`, step 0.1, 0]. With another algorithm the section is empty but stays (as the original)

**Boiler limits:** *CH setpoint max* (0 = no limit) [`chMax`, 0..80, °C, with `chMin`]; *CH setpoint min* (0 = disabled) [`chMin`, 0..80, °C, with `chMax`]; *Max modulation* [`maxRelModLevel`, 0..100, %, POST `/save-max-mod-level`, always both fields].
Advanced: *Re-send modulation cap every loop* [`loopMaxRelModLevel`, switch, same POST]; *Room dial step* [`roomSpStep`, 0.1..1/0.1, °C]; *Room dial min*, *Room dial max* [`roomSpMin`, `roomSpMax`, 5..30, °C].

**Weather · outside temperature** [algorithm 1 or 3]:
- *Outside temperature source* [`outsideSource`, stacked list]: 0 "OneWire sensor", 1 "OpenTherm outside sensor", 2 "MQTT / REST (pushed)", 4 "WeatherAPI.com", 5 "OpenWeatherMap", 6 "Auto (validated OpenTherm sensor)"
- "Source status": value "4.2°C" or "No data"; hint "OneWire probe", "OpenTherm ID27", "MQTT / REST", "WeatherAPI.com", "OpenWeatherMap", "OpenTherm ID27 (auto)". Follows the choice on the page, saved or not, at the next answer (`/config-thermostat-state`, 8 s after the last). The value stands there only if the source is connected: `onewireConnected`, `mqttOutConnected`, `weatherapiConnected`, `openWeatherMapConnected`; for 1 and 6 `outsideOtTemp` not `null`. A stored source that is not in the list shows as "OneWire probe". Ours (decision 65): a stored 3 stays in the list as "DIYLESS cloud weather (not available)" until another source is saved; hint "OpenTherm ID27 (auto)" as for 6, with the value of `outsideTemp` or "No data"; any other number: nothing chosen, hint "Unknown source", "No data". Ours (B11): for 1 and 6, while one of them is stored, also `outsideTemp`, because 0.0 from a boiler without a sensor is no value
- *WeatherAPI.com key* [`weatherApiKey`, text, 4]; *OpenWeatherMap key* [`openWeatherMapApiKey`, text, 5]; *Use “feels like” temperature* [`useFeelsLikeTemp`, switch, 4 or 5]; *Latitude*, *Longitude* [`locationLat`, `locationLng`, wide, step 0.0001, 4 or 5]. Ours, second line at both keys (decision 64): "The key and your location are sent to the service unencrypted."
- Advanced: *Outside sensor offset* [`extSensorOffset`, -6.3..6.3/0.05, °C]

### 6.5 Room sensor

Ours, not the original (no. 85 there): while "External" is chosen the offset is called "Wired sensor offset", and "Advanced" with the two "Fault" settings is there only while the wired sensor measures the room or the outside.
Loads `/sensor-config-state` and `/config-state`.
**Temperature source**
- *Measure room temperature with* [radio, stacked]: `BuiltIn` "Built-in sensor (AHT20)", `External` "External sensor (via co-processor)", `Bluetooth` "Bluetooth thermometer (BLE)", `MQTT` "MQTT / REST — pushed from outside". POST `/save-sensor-config`: `{"mode": "Bluetooth", "selectedDevice": "a4:c1:38:..."}`. The address goes back exactly as the scan gave it (lower case; the thermostat compares letter by letter, 05b). The recorded pictures show capitals: test data of the simulator
- [Bluetooth] "Paired thermometer": address or "None"; row with the small second button "Scan for thermometers"; list
- [MQTT] "How to push the temperature", 12.5 px quiet, line height 1.6: [three lines: the MQTT topic `TOPIC`; REST `POST http://‹device-ip›/api/set` with `{"roomTemp": 21.5}`; a value counts for 15 minutes]; TOPIC from `mqttSensorTopic`; code parts in the browser's fixed-width font

**Scan:** POST `/start-scan`; the button says "Scanning…" and is blocked; progress bar and "Listening…" or "2 found" (12.5 px quiet). `/last-scan-results` every second (4 s limit each) until `scanning` is false, at most 36 s; the bar reaches 100 % at 31 s. The click empties the list and shows bar and "Listening…" at once, before the answer to the start.
Each device: line of at least 54 px, padding 8 px 16 px: address 12.5 px fixed-width semibold, below 12 px quiet "20.7°C · 46% · batt 77% · -61 dBm"; a click marks it "Selected" (12 px semibold good) and counts as a change. A line comes with the answer that names it first, can be clicked and saved while the scan runs, and stays until the next scan, also if contact is lost; "2 found" counts the lines. "Selected" is only on a clicked line, not on the paired thermometer. At the end "Scan again" if there is a line, otherwise the old label. None found, 13 px quiet:
[says: found none; check the battery, come closer, scan again] or, without contact, [the thermostat stopped answering; check its power and Wi-Fi, scan again].
If the start is refused but a scan is running, the page joins it; otherwise the message "Scan failed to start".

**Calibration:** *Built-in sensor offset* [`intSensorOffset`, -6.3..6.3/0.05, °C].
**Sensor failure:** *Keep heating on sensor failure* [`heatOnSensorFailure`, switch]; *Fallback CH setpoint* [`sensorFailureSp`, 0..80, °C, switch on]. Advanced: *Fault: change threshold* [`sensorFaultChangeThreshold`, 0..10/0.1, °C]; *Fault: readings to tolerate* [`sensorFaultCountIgnore`, 0..10; original 0..100].

### 6.6 Connectivity
Loads `/config-state`; `/wifi-state` once (4 s limit).
**Wi-Fi:** "Network": name or "Not configured" (also if `/wifi-state` fails), hint "-58 dBm · strong" (from -60 strong, -70 good, -80 weak, below very weak; none without a value or with 0); "Address" (wrapped): "192.0.2.23 · HOST.local", only the part that is known, or "–"; "…" while loading.
Opened section "Trouble connecting?": "Forget this network" (danger colour) [says: deletes the Wi-Fi data, opens the setup hotspot], small danger button "Forget…". Question: "Forget this network?", [says: restart, own Wi-Fi "AP", these pages out of reach until it is connected to a network again, heating pauses only for the restart], "Forget network". Without `apSsid` the name is "the thermostat setup hotspot". Then POST `/reset-wifi`; error "Request failed — HTTP 500"; otherwise the page's contents become:
section "Wi-Fi reset": "Restarting…"; 13 px quiet, line height 1.7: [three numbered steps: the restart takes about 20 s; choose the Wi-Fi **AP**; the setup page appears, otherwise **http://192.168.4.1**. The original also names a status LED, which no spec knows]; "Status" (wrapped) "Restarting…".
After 8 s the page asks every 3 s, up to 75 s, whether the old address still answers. Yes: [not reset, still in this network], and for 8 s the same as an error. No: [no longer in this network, look for "AP"], at the end [finished, connect to "AP"].

**Local MQTT broker**, text below [says: for Home Assistant and other systems at home; no address = MQTT off]: *Broker address* [`mqttAddress`, text, placeholder "e.g. 192.168.1.10 or homeassistant.local"]; *Port* [`mqttPort`, wide, 1..65535]; *Username* [`mqttUser`, text]; *Password* [`mqttPassword`, password, stored if `mqttHasPassword`].
Advanced: *Use SSL/TLS* [`mqttUseTls`, switch]; *Connection timeout* [`mqttConnectionTimeout`, wide, from 0, ms]; *HA state period* [`mqttHaStatePeriod`, 1..255, s]; *Unique topics (add MAC)* [`mqttUseUniqueTopics`, switch]; *OpenTherm frame publishing* [`otMqttPub`, stacked list: Disabled, Plain text, JSON, Plain text + timestamps, JSON + timestamps = 0..4].
**Time**, only an opened section "Advanced": *SNTP server 1*, *2*, *3* [`sntpServer1..3`, text, placeholders "blank = pool.ntp.org", "blank = time.nist.gov", "blank = time.google.com"].
**Debug:** *OpenTherm serial log* [`otSerialOut`, switch].

### 6.7 System
Loads `/config-state` and `/system-data`; `/system-status` repeatedly.
- **Status:** "Live refresh" [says: new values every 2 s] switch, on at first, not stored; off ends the reads after one more at once; on reads at once, then 2 s after each answer (one loop, also after quick switching). Status rows: "Firmware"; "Uptime" ("3 d 4 h", "4 h 5 min", "12 min", "40 s"); ours: "Last restart" with the text of `restartReason`, only while it is sent (after a crash, a watchdog or low voltage), in no colour because it is over; "Device time"; "Wi-Fi signal" "-58 dBm" (`wifiRssi`; "– dBm" without a connection, then the field is missing), ok above -70, otherwise idle; "Free memory" "112 KB · low 74 KB · frag 39%", fault if the lowest is below 20; "Storage (NVS)" (no tone, also with `FAILED`).
- Ours, not the original (F13): last in "OpenTherm" the line "Co-processor", only while the STM32 does not answer (fault) or after it was restarted for that; texts in decision 60, part 4.
- Ours, not the original (no. 87 there): in "OpenTherm" the line "Exhaust temperature" with the raw number and the place of the switch, only while `exhaustNeedsSwitch` is sent (03c).
- **Room sensor:** "Status" (ok; "Waiting..." idle; otherwise fault), "Source" ("Built-in", otherwise the name), "Last reading" "3 s ago", from a minute on like "Uptime" ("1 h 30 min ago"), and for Bluetooth "Signal (BLE)", "Battery (BLE)" ("2820 mV · 77%"), "Packet loss (BLE)". Ours (F04), last: "Built-in sensor" "23.4°C" (`SensorInt`), only while it is sent.
- **OpenTherm:** "Link" (ok, otherwise fault), "Boiler member ID", "Boiler max setpoint" "80°C", "CH pressure" "1.6 bar", "Outside (OT)" "4.2°C", "Fault code" (fault only if it is not 0 while `otStatus` is "Fault"), "Frame errors". Advanced: *Member ID override* [`memberId`, 0..255, POST `/save-member-id`].
- **Access lock**, below [says: if the password is lost, `prefs set webAuthEn false` on the USB serial console]: *Protect this interface* [hint: the pages open only with the password] [`webAuthEn`, switch]; *Device password* [`webAuthPass`, password, stored if `webAuthHasPass`, switch on]; small second button "Sign out on this browser" [switch on]: POST `/logout`, then `/login`.
  Ours, not the original (B111, decision 29): a password of more than 241 bytes in UTF-8, `"` and `\` counted twice, gets the error "The password is too long (241 bytes at most)" at the field, and nothing is sent.
- **Appearance:** "Theme", segmented Light, Dark, Auto.
- **Display:** *Brightness* [`dispActBrightness`, 0..255]; *Dimmed brightness* [`dispDimBrightness`, 0..255]; *Dim after* (0 = never dim) [`dispDimTimeout`, 0..255, s]; *Screen off after* (0 = always on) [`dispOffTimeout`, 0..255, s].
- **Maintenance:** link "Firmware update" (ours: "Install a new version from a file"); "Configuration backup" [says: all settings in one JSON file, which contains passwords; wrapped] with "Download" (`/download-config`, saved as `thermostat-config.json`) and "Restore…"; "Restart" with "Restart…"; link "Wi-Fi network" [says where it is] to `/connect`; "Reset all settings" in danger colour [says: defaults, except for Wi-Fi] with the danger button "Reset…". All buttons small.

| Action | Question: title, text, button | Sends | Then |
|---|---|---|---|
| Restore | "Restore configuration?", [says: the settings in "FILE" replace the present ones, others stay (03a, 4.9), no restart], "Restore" | `/upload-config`, the text of the file unchanged | "Configuration restored" or "Restore failed — " with the browser's words for a text that is no JSON, "HTTP 500" (the text of the answer is ignored) or "Failed to fetch"; over 65536 bytes: a message that names the limit of 64 KB, no question |
| Restart | "Restart the thermostat?", [says: heating pauses for a moment and goes on with the same settings; the pages are back after about 20 s], "Restart" | `/restart` | "Restarting…"; after 6 s ask `/system-status` (2.5 s limit) with pauses of 2 s, up to 40 times; any answer, also 500, loads the page again; after 40 nothing happens, without a message |
| Reset | "Reset all settings?", [says: defaults for everything, also schedule, passwords and learned values (03a, 4.9); Wi-Fi stays; lost without a backup], "Reset settings" | `/reset-config` | "Settings reset" |

Errors of the last two: "Request failed", without a reason. Success messages 3 s, errors 5 s.

### 6.8 Hybrid algorithm
Loads `/algo-state` (04b) for the settings, reads it at once a second time for the status and then 5 s after each answer; an action does not cause a read of its own. A missing `active` counts as active.
Warning banner with the small second button "Heating settings" (to `/heating`) while Hybrid does not run: [says: “PID” controls the boiler, these settings do nothing until Hybrid is chosen under Heating] (names PID, Heating curve, Constant temperature); if Hybrid is chosen but manual mode is on, without button: [says: in Manual the user sets the water temperature; Hybrid goes on with Auto]
Info banner with the same button if it runs without outside value: [says: no outside temperature, until then by the room temperature only]. Info banner with close button (kept closed for this browser session) if `hpLikely`, the appliance type in the field on the page (saved or not) is 0 or 1 and `ffAbsent` is false (`toutEff` keeps its last value after a loss); judged at each answer:
[says: the boiler can cool or allows at most 60 °C, like a heat pump; if it is one, use that profile] with "Review": chooses "Heat pump" in Quick setup, scrolls there, flashes the row "Apply profile".

**Right now** (status rows): "Hybrid control": "Active" (ok), "Paused — manual override" or "Off — PID selected" (fault); "Boiler water target" "47.5 °C", "–" only while Hybrid does not run (10 is shown as "10 °C"); "Room temperature" "20.4° now · 21° target"; "Room correction" "+1.3 K"; "Outside (used by curve)" "4.1 °C" or "not available";
"Status": "Normal" (ok) or, joined with " · " (manual): Calibrating, Coasting down (setback), Paused — warm enough outside, Condensing guard, Open window detected, Catch-up boost, Low-load pulsing, Hot-water boost (`calibrating coasting heatLimited condGuard openWindow reachAssist pwmId14Hold dhwBoost`).
Opened section "Diagnostics": "Curve flow (before trim)", "Outside (attenuated)" (°C); "Duty · degree-minutes" "64% · -12 K·min"; "Burner starts (lifetime)" "4210 · 1853 h"; "Boiler reports" "24 kW · min 15%" or "–"; "Capability map"; "Controller state".
**Last 24 h:** "Burner starts"; "Burning time" "312 min"; "Average burn" "34.7 min"; "Room error (RMS)" "±0.2 K"; "Condensing share" "91%". Below [the good signs: few and long burns, room error below 0.3 K, high condensing share].

**Quick setup**, below [says: choose what you have; Apply enters values and marks the changes; they count once saved]: stacked lists with help, not settings: *Heat source* (0 "Condensing gas boiler", 1 "Non-condensing / oil boiler", 2 "Heat pump", 3 "Hybrid heat pump"),
*Heat emitters* ("Radiators", "Underfloor heating", "Mixed (radiators + underfloor)", "Fan coils"), *Building weight* ("Light (timber / apartment)", "Medium", "Heavy (masonry, thick walls)"); "Apply profile" [says: enters suitable values below] with the small main button "Apply".
At first: source = `applType`; emitter whose exponent below is nearest to `emitExp`; weight light up to 18 h, medium up to 30 h.
Apply fills the fields, opens their sections, flashes changed rows; message (success) [how many settings changed, "1 setting" or "12 settings"; save to use them] or (info) "Settings already match this profile".

| Source | `minBurnSec minOffSec maxCyclesH dmRelease rampLimit condTarget boilerFloor` | largest `flowAtDesign trimAuth kpBase` | least `maxPreheatMin` |
|---|---|---|---|
| 0 | 180 300 6 30 2 52 0 | - | 180 |
| 1 | 180 300 6 30 2 0 50 | - | 180 |
| 2 | 600 600 3 60 0.5 0 0 | 45 5 2 | 300 |
| 3 | 600 600 3 60 0.5 52 0 | 50 6 2 | 240 |

| Emitter | `emitExp flowAtDesign trimAuth kpBase emitterCap maxPreheatMin` | also |
|---|---|---|
| Radiators | 1.3 60 10 3 0 180 | |
| Underfloor | 1.1 40 5 2 50 300 | `minBurnSec` at least 300, `rampLimit` at most 1, `condTarget` at most 50 |
| Mixed | 1.2 50 8 2.5 0 240 | |
| Fan coils | 1 55 8 2.5 0 180 | |

Where both tables name a field, the smaller value counts, for `minBurnSec` and `maxPreheatMin` the larger; `condTarget` 0 stays 0. `applType` = source; `bldTimeConstH` 15, 25, 40.

**Comfort & heating curve:** curve preview (6.10); *Flow at −10 °C outside* (Sets the whole weather curve) [`flowAtDesign`, 28..85, °C]; *Room trim authority* [`trimAuth`, 0..15, K]; *Self-learning curve* (Refines the curve each night) [`adaptCurve`, switch]; *Quick setback* [`quickSetback`, switch]; *Be warm by schedule (optimum start)* [`optStart`, switch]; *Preheat cap* [`maxPreheatMin`, 30..360, min, `optStart` on].
Advanced: *Emitter exponent* [`emitExp`, 1..1.4/0.05]; *Outside-temp filter* [`outFilterH`, 0.5..6/0.5, h]; *Building time constant* [`bldTimeConstH`, 5..60, h]; *Heating limit delta* (0 = off) [`heatLimitD`, 0..8, K]; *Gain base* [`kpBase`, 1..5/0.5].
**Cycling protection:** *Minimum burn time* [`minBurnSec`, 60..900, s]; *Minimum off time* [`minOffSec`, 60..900, s]; *Max starts per hour* [`maxCyclesH`, 2..12]; *Low-load pulsing* [`pwmLowLoad`, switch]. Advanced: *Degree-minutes release* [`dmRelease`, 0..120, K·min]; *Flow ramp limit* [`rampLimit`, 0.3..3/0.1, K/min].
**Appliance & safety:** *Appliance type* [`applType`, stacked list, names of Heat source, the last "Hybrid"]; *Frost protection* [`frostProt`, switch]; *Frost threshold* [`frostTemp`, 2..10, °C, protection on]. Advanced: *Condensing guard target* (0 = off) [`condTarget`, 0..58, °C]; *Non-condensing burn floor* (0 = off) [`boilerFloor`, 0..60, °C]; *Emitter safety cap* (UFH screed · 0 = off) [`emitterCap`, 0..60, °C].
**Hot water:** *Weekly hot-water sanitation* (Cylinder systems only) [`legionellaEn`, switch]; [on:] *Boost day* [`legionellaDay`, list in the row, Sunday = 0 to Saturday]; "Run the boost now" [60 °C, 60 minutes, once] with "Run…".
**Service:** "OPV calibration" [says: finds the water temperature at the lowest power, up to 20 minutes; running: the boiler works at its lowest power; without message 14: not possible with this boiler, button blocked] with "Start…", while running "Cancel" (danger); "Reset learned state" in danger colour [says: Hybrid forgets what it learned] with "Reset…" (danger).

| Action (POST `/algo-action`) | Question | Message |
|---|---|---|
| `{"action": "calibrate"}` | "Start OPV calibration?", [says: up to 20 minutes at the lowest power, setpoint 65 °C or a lower limit; less heat for a cold room; a warm one is heated too, also with heating off (04b, 4.4)], "Start" | Calibration started |
| `cancel` | none | Calibration cancelled |
| `legionella` | [asks whether to heat the hot water to 60 °C now], [says: the setpoint is 60 °C for one hour; only useful with a tank], "Run boost" | Boost started |
| `reset` | "Reset learned state?", [says: curve correction, calibration, warm-up time and progress of the gentle start are learned again; the user's settings stay], "Reset" | Learned state reset |

Error: "Action failed".

### 6.9 Firmware update, Login, Wi-Fi setup
**Firmware update.** Card: "Installed version", value. **Installing**, only while `/ota-progress` says so: a card of two rows: progress bar with "42%" (held inside 0 to 100, "Starting…" at 0); 12.5 px quiet [says: leave the power on, it restarts by itself]
`run:P:ID` shows it and asks again after 1.5 s; `done`: 100 %, "Restarting…", [says: installed, the page opens again when the thermostat answers], reload after 8 s; `fail`: 0 %, "Failed", [says: the version from before runs, the update can be repeated], and if it was seen running an error that says the same;
anything else hides it. No answer: again after 3 s. The page is asked once at the start.
**STM32 co-processor:** "Firmware image" [hint: a .bin file up to 64 KB] (here the hint stands beside the label, takes the rest of the row and is centred to it), the browser's file field in the look of a text field; "Flash the co-processor" with the small second button "Upload…", blocked from "Flash" to the answer. Without a file: "Choose a firmware file first"; over 64 KB: "File exceeds 64 KB". Question: "Flash the STM32 co-processor?", [says: no control of the boiler until this is done; leave the power on], "Flash".
POST `/fw-upload-stm` with the file; hint "Uploading…", then the answer's text or "Done", message "Co-processor flashed"; error "Upload failed — " with the text of the answer, "HTTP 500" if it is empty. Ours: 401 goes to Login, as everywhere (the original shows the error).

**Login.** Column of at most 360 px in the middle, 12 % of the window height from the top, gap 18 px: word mark 22 px, weight 800, letter spacing -.02 em, second half blue; 14 px quiet centred "This thermostat is protected." / "Enter the device password."; danger banner after an error; "Device password" (13 px semibold, 6 px above the field), password field, main button "Sign in" in full width, 14 px below;
foot line [says: password lost: `prefs set webAuthEn false` on the USB serial console]. The field has the focus and must not be empty (the browser's own hint, no request). The eye button is the one of the settings pages, 4 px from the top of the box around field and button, but here this box is an inline element, whose top is that of its font box: 13.5 px below the field's top at density 2, 14.5 px at density 1. POST `/login` `{"password": "..."}`; success: `/`. 401: "Wrong password — try again"; 429: [too many wrong passwords, try again in 30 s] (`Retry-After`, 60 without it); any other answer: also "Wrong password — try again" (W25); a new attempt first hides the banner; no answer: "Device unreachable — check your connection". After an error the text in the field is marked.

**Wi-Fi setup** (line heights are the font's own everywhere, "normal"; the two fields use the browser's own font for fields, Arial in the reference pictures) stands alone: one file with its own style, because the phone loads it without internet. Colours as section 3, but surface dark #1A2129, text dark #F2F5F7, quiet #5B6672 / #9AA6B2, pressed blue #0B6FA4; good #137333 on #E6F4EA / #4ADE80 on #12291B, error #C5221F on #FCE8E6 / #F87171 on #2C1517.
Page padding 24 px 16 px; font without Inter. Card at most 400 px wide, 6 % of the height below the top, padding 26 px 22 px, border 1 px, radius 16, shadow 0 6 18 at 10 %: word mark 20 px; 13 px quiet "Thermostat · Wi-Fi setup" (once known "HOST · Wi-Fi setup"), margin 2 px 0 18 px; "Connect to your network" 16 px bold, 12 px below; button "Scan for networks" (surface 2, border);
list 10 px below, at most 220 px high, border, radius 8, lines with padding 11 px 12 px, 14 px, signal "-48 dBm" 12 px quiet; a click fills in the name and goes to the password; "No networks found". "Network name (SSID)" (at most 32), "Password" (at most 63), a form: Enter in a field works like "Connect", an empty name is stopped by the browser's own hint. Label 13 px semibold, margin 14 px 0 6 px, field 44 px, 15 px, radius 8. Button "Connect", blue, 15 px semibold, at least 44 px. Both buttons: 12 px above, padding 12 px, 55 % while blocked.
Messages below in a box (13.5 px, line height 1.5, padding 11 px 12 px, radius 8, 14 px above). Spinning ring 13 px, 2 px in the border colour, top quarter blue, one turn in 0.6 s (1.5 s with less movement), 7 px to the text, 2 px below the base line; the same inside the blue buttons.
Scan: the button is blocked and shows "Scanning..." with ring, the old list goes, the box of messages stays as it is; GET `/api/scan`; error "Scan failed: the thermostat could not scan just now — try again in a moment". Connect: "Connecting..." and "Applying credentials...", POST `/api/configure` `{"ssid", "password"}`; refused: "Error: ..."; no answer: "Request failed: ..."; otherwise "Connecting to **NAME**..." and `/api/status` every 1.5 s:
`connected`: next page, with a link only for an address that the answer names (`ip`, `host`); `failed`: its reason or "Could not connect"; after 41 times "Still connecting. If the thermostat does not appear on your network, re-check the password." Connected (without word mark and host line): "Connected" (24 px bold), "Your thermostat joined **NAME**.", links "Open 192.0.2.23" (blue) and "Open HOST.local" (surface 2, border 1 px, weight 500): margin 10 px 0, padding 13 px 14 px, radius 9, 15 px;
13 px quiet with ring "Looking for the thermostat on **NAME** — this page will open it automatically. You can also use a link above."; POST `/api/done`; then both addresses in turn, 2.5 s each with 1.5 s pause, up to 81 times; the first that answers is opened; otherwise "Could not reach the thermostat automatically. Once this browser is back on **NAME**, use a link above."

### 6.10 Curve editor and curve preview
Both stand in a card row with padding 12 px 16 px and use the full width. Grid lines 1 in the border colour, numbers 9 units, quiet, tabular. The curve 2.5 wide in heat colour, round ends, limits dashed 3-3 in quiet text.

| | Curve editor (Heating) | Preview (Hybrid) |
|---|---|---|
| Drawing | 320 x 190, plot area x 26..312, y 8..172 | 300 x 152, plot area x 26..288, y 10..136 |
| x: outside, warm at the left | 20..-30 °C, lines every 10, numbers at y 185 | 20..-20 °C, lines every 10, numbers at y 147 |
| y: flow | 20..80 °C, lines every 20, numbers right-aligned at x 22, 3 below the line | 20..90 °C, lines at 30, 50, 70, 90, numbers the same |
| Line | offset + slope x outside, held between max(20, CH min) and min(80, CH max); 0 counts as no limit; a point every 1 K | sp + (F - sp) x q^(1/e); q = (sp - outside) / max(sp + 10, 1), held in 0..1.2; sp room target (21 if unknown), F the larger of flow at -10 °C and sp + 5, e emitter exponent; a point every 1 K |
| Dashed lines | the two limits, always drawn, also at 20 and 80; the drawing is cut off at its edge | none |
| Blue dot, radius 4 | target now (`chTarget`) at `outsideTemp` | design point (-10 °C, F) |
| Strong heat dot, radius 4 | measured flow (`chTemp`) at `outsideTemp` | now: `toutEff`, `tsetFF`, only while Hybrid runs with an outside value |
| Text below | 11.5 px quiet, 6 px above [says: drag the circles; across: outside, cold on the right; up: water; °C] | 11 px quiet, 2 px above [names the axes and the two dots: at −10 °C, and now], dots in their colours |

Dots are drawn only with both values. Held inside the plot area are all dots of the editor, in the preview only "now"; the line and the design point of the preview go on above 90 °C.
The preview takes F and e from the fields. It is drawn when the page is built, while typing in one of the two fields and at each answer of `/algo-state`; "Apply" and "Discard" show only with the next answer. Empty or 0 in a field: drawn with 55 °C and 1.25.
**Editor handles** (as 3.0.1.alpha, `design-decisions.md` 22): circles of radius 7, white, border 2.5 heat (3.5 on hover), movable up, down **and sideways** by mouse or finger. lo = max(20, CH min), hi = min(80, CH max); line(x) = offset + slope x x, **not** held inside lo and hi.
- Places at first: warm handle at 15 °C outside, cold handle at -25 °C. Shown, if the slope is negative: warm at the smaller of its place and the outside temperature where the line meets lo, cold at the larger of its place and where the line meets hi;
  if the two would then be 0.5 K or less apart, at their own places. Height: line(x) held inside lo and hi.
- Before each drag or key press the shown places become their own. The moved handle goes to (x, y): x a whole degree, for the warm one from the cold one + 5 to 20, for the cold one from -30 to the warm one - 5; y held inside lo and hi,
  for the warm one not above line(x of the other), for the cold one not below it. New line through (x, y) and (x of the other, line(x of the other)); slope rounded to 0.01, offset to 0.1; both fields change with it.
- Keys: up and down 1 K of flow, starting from line(x); left 1 °C warmer outside, right 1 °C colder.
- Check: offset 54, slope -1.2, CH max 65, one press: up on warm gives 54.4 / -1.16, up on cold no change, down on cold 53.4 / -1.16.
- Names: "Flow at 15 degrees outside", "Flow at minus 25 degrees outside", with the place where the handle stands (at most one decimal).

Both follow typing in the fields at once and are renewed with every repeated read.

## 7. Timing and constants

| What | Value |
|---|---|
| `/system-status` | 5 s on Home, 2 s on System |
| `/config-thermostat-state` (Heating), `/algo-state` (Hybrid) | 8 s, 5 s |
| Scan results | 1 s, at most 36 s, limit 4 s per answer |
| `/ota-progress` | 1.5 s while running, 3 s after no answer |
| WebSocket again after a loss | 5 s |
| Own target wins over the server's | 2.5 s |
| Messages; error; Wi-Fi reset failed | 3 s; 5 s; 8 s |
| After restart; after Wi-Fi reset | first question after 6 s, then every 2 s, 40 times; after 8 s, then every 3 s until 75 s |
| Limits of files | backup and STM32 image 64 KB each |

## 8. Help texts
In our own words (the original's are longer and partly wrong, B98). `/` starts a new line. Field = API field; `wz...` = the three lists of Quick setup.

| Field | Text |
|---|---|
| `heatingAlgorithm` | How warm the heating water is. / Hybrid: by the weather, corrected by the room. Has its own page. / PID: by the room temperature only. / Heating curve: by the weather. Needs an outside temperature. / Constant boiler temperature: always the same. / Default: PID. |
| `pidKp` | How many degrees the water setpoint rises per degree that the room is too cold. Too high: overshoot and short burns. / Usual: 10 (underfloor, well insulated) to 30 (radiators). / Default: 30. |
| `pidKi` | How fast a lasting difference to the target is made up for. / Usual: 0.003 (gentle) to 0.01 (classic). / Default: 0.01. |
| `curveOffset` | Water setpoint at 0 °C outside: setpoint = offset + slope × outside temperature. / Range: 20–80 °C. Default: 54 °C. |
| `curveSlope` | Change of the water setpoint per degree outside. Usually negative: colder outside, warmer water. 0 = always the same. / Default: −1.2 (radiators); underfloor −0.6 to −0.8. |
| `constFlow` | Water setpoint whenever the room needs heat. Shares its storage with the offset of the heating curve. / Range: 20–80 °C. Default: 54 °C. |
| `hysteresisTop` | Heating stops when the room is this much above its target. Must be higher than the value for resuming. / Range: −10 to 10 °C. Default: 0.15 °C. |
| `hysteresisBot` | Heating starts again when the room is this far from its target; negative = below it. / Range: −10 to 10 °C. Default: −0.15 °C. |
| `pidIntegral` | The part of the PID that has built up over time and makes up for a lasting difference. It survives a restart. Normally leave it alone. |
| `chMax` | The water setpoint never goes above this, whatever the algorithm says. Set it for underfloor heating without its own mixing valve (for example 45 °C): too hot water can damage the floor. / Range: 0–80 °C, 0 = no limit. Default: 0. |
| `chMin` | While heating, the water setpoint never goes below this. Values below 10 °C count as 0. / Range: 0–80 °C, 0 = off. Default: 0. |
| `maxRelModLevel` | Highest burner power the boiler may use (OpenTherm message 14). / Range: 0–100 %. Default: 100 %. |
| `loopMaxRelModLevel` | Sends the limit again all the time, for boilers that forget it. / Default: on. |
| `roomSpStep` | Step of the room dial on the Home page. / Range: 0.1–1 °C. Default: 0.5 °C. |
| `roomSpMin` | Lowest value of the room dial on the Home page. / Range: 5–30 °C. Default: 5 °C. |
| `roomSpMax` | Highest value of the room dial on the Home page. / Range: 5–30 °C. Default: 30 °C. |
| `outsideSource` | For Heating curve and Hybrid. / OneWire: a sensor wired to the thermostat. / OpenTherm: the boiler (message 27). / MQTT / REST: your home automation, at least every 15 minutes. / WeatherAPI, OpenWeatherMap: need a key and your location. / Auto: the boiler, once its value has proven usable. / Default: Auto. |
| `weatherApiKey` | Your key for weatherapi.com. |
| `openWeatherMapApiKey` | Your key for OpenWeatherMap. |
| `useFeelsLikeTemp` | Uses the “feels like” temperature of the weather service instead of the measured one. / Default: off. |
| `locationLat` | Place for the weather service. A map app shows the coordinates. |
| `locationLng` | Place for the weather service. A map app shows the coordinates. |
| `extSensorOffset` | Added to the outside temperature of the boiler or of the wired sensor. / Range: −6.3 to 6.3 °C. Default: 0. |
| `sensorMode` | Built-in: the sensor in the thermostat. / External: a sensor wired to it. / Bluetooth: a thermometer such as the Xiaomi LYWSD03MMC. / MQTT / REST: your home automation, at least every 15 minutes. |
| `intSensorOffset` | Added to the temperature of the built-in sensor if it always reads too high or too low. / Range: −6.3 to 6.3 °C in steps of 0.05. Default: 0. |
| `heatOnSensorFailure` | Goes on heating with a fixed water temperature if the room sensor fails. Off: heating stops. / Default: off. |
| `sensorFailureSp` | Water setpoint while the room sensor has failed. / Range: 1–80 °C. Default: 45 °C. |
| `sensorFaultChangeThreshold` | Largest believable change between two readings. A bigger jump counts as a bad reading. / Range: 0–10 °C. Default: 1.5 °C. |
| `sensorFaultCountIgnore` | How many bad readings in a row are accepted before the sensor counts as failed. / Range: 0–10. Default: 3. |
| `mqttAddress` | Name or address of your MQTT broker, for example the one of Home Assistant. Empty = MQTT off. |
| `mqttPort` | Port of the broker. / Range: 1–65535. Default: 1883. |
| `mqttUser` | User name for the broker, if it asks for one. |
| `mqttPassword` | Password for the broker. An empty field keeps the stored one. |
| `mqttUseTls` | Encrypted connection to the broker. / Default: off. |
| `mqttConnectionTimeout` | How long the thermostat waits for the broker. Up to 1000 ms counts as 10 s, which is what the original always waits. / Default: 200 ms, so 10 s. |
| `mqttHaStatePeriod` | Time from one report to Home Assistant to the next. / Range: 1–255 s. Default: 5 s. |
| `mqttUseUniqueTopics` | Puts the device's address into every topic, so that two thermostats can share one broker. After a change, everything that uses the old topics has to be adapted. / Default: on. |
| `otMqttPub` | Sends every OpenTherm message to the topic ~/otlog, for troubleshooting. / Default: Disabled. |
| `sntpServer1` | Own time server. Empty = pool.ntp.org. |
| `sntpServer2` | Second time server. Empty = time.nist.gov. |
| `sntpServer3` | Third time server. Empty = time.google.com. |
| `otSerialOut` | Writes every OpenTherm message to the USB serial console in the format of the OpenTherm Gateway, for troubleshooting. / Default: off. |
| `memberId` | The number with which the thermostat introduces itself to the boiler. Change it only if the boiler requires it. / Range: 0–255. Default: 255. |
| `webAuthEn` | Also for the addresses under /api, where programs send the password as a Bearer token. / A sign-in ends after 7 days without use, after 30 days or with a restart. / Password lost: type prefs set webAuthEn false on the USB serial console. / Default: off. |
| `webAuthPass` | Opens these pages. The thermostat keeps only a salted hash of it. A new one signs out every browser. |
| `dispActBrightness` | Brightness of the screen in use. / Range: 0–255. Default: 255. |
| `dispDimBrightness` | Brightness after the time for dimming. / Range: 0–255. Default: 150. |
| `dispDimTimeout` | Time without a touch until the screen dims. / Range: 1–255 s, 0 = never. Default: 30 s. |
| `dispOffTimeout` | Time without a touch until the screen goes off. / Range: 1–255 s, 0 = never. Default: 60 s. |
| `wzAppl` | Sets burn times, ramp and condensing guard. / Condensing gas boiler: normal times, guard on. / Non-condensing or oil: guard off, at least 50 °C. / Heat pump: runs of 10 minutes, ramp 0.5 K/min. / Hybrid heat pump: the same, guard on. |
| `wzEmit` | Sets the shape of the curve and the limits of the water temperature. / Radiators: exponent 1.3, 60 °C at −10 °C outside. / Underfloor: 1.1, 40 °C, never above 50 °C. / Mixed: 1.2, 50 °C. / Fan coils: 1.0, 55 °C. |
| `wzBld` | How long the building keeps its heat. / Light (timber, apartment): 15 h. / Medium: 25 h. / Heavy (masonry, thick walls): 40 h. |
| `flowAtDesign` | Higher: warmer radiators, faster warm-up, less efficient. / Usual: radiators 35–85 °C, underfloor 28–50, heat pump 30–60. Default: 55 °C. |
| `trimAuth` | How far the room temperature may move the water setpoint away from the curve, up or down. 0 = the curve alone. / Range: 0–15 K. Usual: radiators 10, underfloor and heat pump 5. Default: 8 K. |
| `adaptCurve` | Once a night, at 03:00, moves “Flow at −10 °C outside” by at most 1 K if the room correction was needed often. Settles in two to four weeks. / Default: on. |
| `quickSetback` | When the target drops by 1 K or more, heating stops at once and the room cools down by itself. / Default: on. |
| `optStart` | Starts early enough that the room is warm at the time in the schedule. The thermostat learns how long that takes. Changing the target meanwhile cancels it. / Default: on. |
| `maxPreheatMin` | Earliest start before the time in the schedule. / Range: 30–360 min. Default: 180 min. |
| `emitExp` | Shape of the curve. Radiators 1.3, mixed 1.2, underfloor 1.1, fan coils 1.0. / Range: 1.0–1.4. Default: 1.25. |
| `outFilterH` | Smooths the outside temperature for the curve over this time. / Range: 0.5–6 h. Default: 2 h. |
| `bldTimeConstH` | How slowly the building follows the outside temperature; used for the heating limit. / Range: 5–60 h. Default: 25 h. |
| `heatLimitD` | No heating while the smoothed outside temperature is above the room target minus this value. A cold room or frost overrules it. / Range: 0–8 K, 0 = off. Default: 3 K. |
| `kpBase` | Strength of the room correction. / Range: 1–5. Usual: radiators 3, underfloor and heat pump 2. Default: 2.5. |
| `minBurnSec` | Once lit, the burner stays on at least this long. The main protection against short burns. / Range: 60–900 s. Default: 180 s (underfloor 300, heat pump 600). |
| `minOffSec` | The burner stays off at least this long. The next start also waits for the degree-minutes. / Range: 60–900 s. Default: 300 s (heat pump 600). |
| `maxCyclesH` | Most burner starts in an hour. Also sets the rhythm of low-load pulsing. / Range: 2–12. Default: 6 (heat pump 3). |
| `pwmLowLoad` | When the house needs less than the boiler's lowest power: a few long burns instead of many short ones. Starts by itself once the boiler is known; better after an OPV calibration. / Default: on. |
| `dmRelease` | After a stop, the next start waits until this much heat is missing (degrees × minutes). Most important for heat pumps. / Range: 0–120 K·min. Default: 30 (heat pump 60). |
| `rampLimit` | How fast the water setpoint may rise. Helps condensing and protects heat pumps. Boilers may go faster if the room is more than 2 K too cold. In the first 48 h of heating: at most 1 K/min. / Range: 0.3–3 K/min. Default: 1.5. |
| `applType` | Chooses the protection: condensing guard (gas), lowest burn temperature (non-condensing, oil), or long times and a slow ramp (heat pump, hybrid). |
| `frostProt` | Heats with at least 35 °C water when the room falls below the threshold, even in mode Off. / Default: on. |
| `frostTemp` | Room temperature below which the frost protection heats. / Range: 2–10 °C. Default: 6 °C. |
| `condTarget` | While the returning water (message 28) is warmer than this and the room is near its target, the setpoint is lowered a little so that the boiler condenses. / Range: 45–58 °C, 0 = off. Default: 52 °C (underfloor 50). |
| `boilerFloor` | For non-condensing and oil boilers: during long burns the setpoint does not go below this, against condensate in the boiler. / Range: 45–60 °C, 0 = off. Default: 0; non-condensing 50. |
| `emitterCap` | Last limit of the water temperature, after everything else. Protects the screed of underfloor heating. / Range: 35–60 °C, 0 = off. Default: 0; underfloor 50. |
| `legionellaEn` | Heats the hot water to 60 °C for one hour once a week. Only for boilers with a tank that may reach 60 °C; not needed with instant hot water. / Default: off. |
| `legionellaDay` | The weekly run starts on this day at 02:00. / Default: Sunday. |

## 9. Differences from the original

### 9.1 Out of scope, closed up
| Part | Original | Ours |
|---|---|---|
| Connectivity, section for the vendor's remote control (`/auth/*`, four fields of an own remote broker) | link to an account | left out |
| Connectivity, "Anonymous telemetry" (`telemetryEn`) | switch, on | left out, nothing is sent; the section is called "Debug" instead of "Privacy · debug" |
| Heating, outside source 3, the vendor's weather service | works through its server | not in the list, not in the help, never asked. A stored 3 stays stored and uses the boiler's value; it stands in the list as not available until another source is saved (6.4, decision 65) |
| Firmware update, "Check for updates", version list, `/do-fwupdate` | list and files from the vendor's server | row and list left out; the rest stays (section 12, 1) |
| Vendor's name in titles, foot line, word mark, tab picture | vendor's brand | "Open Thermostat 3", word mark "Open**Thermostat**" in the same two colours, own tab picture (assets file) |

Names that describe the device stay (`design-decisions.md`, 15): host, topics, setup hotspot.

### 9.2 Bugs corrected on the page
| Bug | Original | Ours |
|---|---|---|
| B44 | tile Outside: boiler's value (`outsideTemperature`), 0 or old with another source | value in use (`outsideTemp`) |
| B45 | tile Flow and row CH setpoint: upper limit (`boilerUpper`) | tile measured flow (`chTemp`), row `chTarget` or "off", as the vendor in 3.0.1.alpha |
| B46 | any code but 0 is red | red only while `otStatus` is "Fault"; the number stays visible |
| B47 | text says 15 min, firmware 2 min | the text stays, the firmware changes (`design-decisions.md`, 6) |
| B48 | two sensor settings without effect | they work; "readings to tolerate" 0..10 |
| B98 | the help names wrong defaults, and `~/ot` as the topic of "OpenTherm frame publishing" | the real defaults, and `~/otlog`, the topic that the original sends to as well (03d, contradictions in vendor texts) |
| B176 | next change of the schedule: own search, times compared as text | the point the control waits for (6.1) |
| B11 | Source status: 0.0 of a boiler without a sensor stands there as a value | value in use (6.4) |
| D2 | the curve's banner also for sources that go on heating | the banner says what the curve works with, by `curveOutsideState` (03c, 3c-9). `last`: "No new outside temperature. Heating goes on with the last value, 4.5 °C."; `assumed`: "Outside temperature unknown. Heating goes on as at 0 °C."; `none`: "Waiting for the first outside temperature.", with source 1 or 6 the original's sentence. With source 1 or 6 `last` and `assumed` go on: "After a power cut or a restart, heating stays off until the boiler sends a value again." With a stored 3, on Heating only, then "The stored source does not exist here, choose another one." The same sentence stands on Home, from `/system-status`. Only while the heating curve is the stored algorithm; without the fields as before |

B44 and B45 need `chTemp`, `chTarget`, `outsideTemp` in `/system-status` (3.0.1.alpha has the first two there); in 3.0.0 they are only in `/config-thermostat-state`.

Sections 3 to 8 already contain: names of networks are text, B97 (load again after reset and restore), B98 (help), B104 (curve handles, 6.10). The other corrections: `docs/original-bugs.md` and `docs/design-decisions.md`.

## 10. Test vectors
`tools/web/page_cases.py`: 137 states, each on phone (390 x 844, double resolution) and computer (1280 x 900), light and dark. `compare_pages.py` compares picture, texts with place, size, weight and colour, controls with name and state, title, and every request in order.
The reference `expected/` (recordings of the original, not in this repository) is the original with the changes of 9.1, the confirmed rows of 9.2 and the texts of section 8; `expected-free/` is the same with the free icons.
Aim: the private build equals `expected/`, the public build equals `expected-free/`, both without any difference.
Browser clock 2026-01-14 18:20:10 Amsterdam.

## 11. Differences between versions
- 1.x to 2.3: another page, built with Bootstrap and a ready-made dial. Not looked at further.
- 3.0.1.alpha, page files compared: B45 corrected; thermostat's clock for schedule and holds (W08); tiles pale without boiler (W20); hold error with the reason from the thermostat; hot water dial takes `w_min`, `w_max` from the messages; curve handles also move sideways (W19); latitude and longitude limited; map to pick the place (needs the vendor's server). Everything else is the same, the setup page completely.

## 12. Open questions
1. How our own firmware is updated from the page. The original's place is the row "Check for updates"; ours needs a source for the files. Not decided, because it means publishing or a new function (a file upload like the one for the STM32).
2. Settled on 2026-12-30: words of the banner for the outside sources that go on heating (9.2, D2).
3. The page was run in Chrome only. Other browsers draw time fields, file fields and lists in their own way, in the original too.
