# F06 Switch for Hybrid's open window detection
Source: requests of users (design-decisions.md, no. 31); **agreed on 2026-12-29.**

- **Original:** Hybrid pauses heating for up to 30 minutes when the room cools down suddenly (spec 04, 4.8); it cannot be switched off.
- **Ours:** setting `openWindowEn`, bool, **default on**; a missing key means on, also in a restored backup. On = nothing changes.
- **Off:** 4.8 is skipped, and `winUntil`, `winRoom` and `winCount` are cleared, so a running pause ends at once and nothing old acts when it is switched on again.
- **Page:** Hybrid, "Comfort & heating curve", below "Quick setback"; texts in design-decisions.md, no. 31. Not on the thermostat's screen.
- **Budget:** one bool in the settings, one comparison per pass; no bus, no radio.
- **Side effects to test:** on = bit-identical to the version without the switch; switched off during a pause; switched off and on again; restore of a backup of the original without the key;
  a backup of ours read by the original (unknown key is ignored); PID, curve and on/off unaffected.
- Status (2026-12-30): built; control, setting and web page are on main. The control part was read on 2026-12-29 together with Hybrid's second part (aa0ff92f): with all corrections
  switched off, 15.4 million random calls gave the same as before; nothing found in F06.
