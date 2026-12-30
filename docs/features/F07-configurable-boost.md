# F07 Boost: how much warmer and for how long
Source: a request (2026-12-29): "I want that configurable (how higher and for how long)".

- **Original:** the page's Boost button always means +2.0 K for 60 minutes. The request `/hold` already accepts any `temp` and `minutes` (03b, 4.5; 03c), so only the defaults and the page change.
- **Ours, two settings:**

| Key | Meaning | Range | Step | Default |
|---|---|---|---|---|
| `boostDelta` | how much warmer, K | 0.5 to 5.0 | 0.5 | 2.0 |
| `boostMinutes` | for how long, min | 15 to 720 | 15 | 60 |

- **Missing key:** at the first start the default, so without a change everything is as in the original; restoring a backup without the two keys leaves them as they are, like every other setting. Values outside the range are refused like other settings (03a).
- **Used by:** the button on Home, and every boost request that leaves `temp` or `minutes` out. A request with its own values still gets exactly those. The page leaves `minutes` out instead of sending 60.
- **Unchanged rules:** limit `roomSpMin`..`roomSpMax`; pressing again ends it; what is put back at the end; refused in mode cool; goes on after a restart; survives an unknown clock.
- **During a running boost** a changed setting acts from the next one on; the running one keeps its temperature and end.
- **Page:** the button shows the real values ("+1.5° · 45 min", "+2° · 1 h", "+3° · 1 h 30 min"). If the room limit cuts it, it shows what will really happen. The two fields sit with the room temperature settings:
  "Boost: warmer by" and "Boost: duration", help "Used by the Boost button on Home." °F: shown and entered as a difference in °F (factor 1.8, no 32), stored in K.
- **Not included:** the hot-water boost (60 °C for 60 min) is a hygiene function with fixed values and stays as it is.
- **Budget:** two values in the settings, no work while running. **Interactions to test:** F05 (a raised target starts heating without delay), schedule point during the boost, Hybrid (optimum start pauses
  during a hold, as now), boost on top of away or vacation, `roomSpMax` below target + delta, backup from and to the original, two pages open at the same time.
- Status (2026-12-30): built; rule and settings were reviewed.
  "Interactions to test", one by one through the whole device program, with Boost asked for by MQTT: `tests/device/cases/boost_together_test.cpp` (schedule point and early start during a boost, on top of Away and Vacation and
  the other way round, a second boost, a new target, Hybrid, changed settings, upper limit, power cut). Backup of the original: `settings_fixes_test.cpp`, "F07: ...". The one with F05 comes with F05. Not tested: a boost while Hybrid
  sees an open window.
