# F03 Heating on again a few degrees above the floor
Source: a review of the control.

**Status: not recommended alone any more (2026-12-29); continued as a part of F05 (burner protection).** Do not build it separately.

- **Rule:** the PID switches off at the floor as now, and on again only when its result is at least floor + X.
- **Why not alone:** the margin only acts when the PID itself has switched off; when the boiler stops by its own cut-out, it does nothing. A rest after each burn, whoever ended it, does most of the work, and both together do best:

| PID, CH min 40, mean of 20 random houses | Starts per day |
|---|---|
| nothing | 53.5 |
| margin alone, 5 K | 41.8 |
| fixed rest alone, 30 min | 19.0 |
| margin (6 K) and fixed rest, 35 min | 12.7 |

Rough model, not our code; to be confirmed in `tests/system`. The size of the margin, the rest and the tests are settled in F05.
