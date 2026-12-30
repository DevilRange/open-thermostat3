# F05 Burner protection
Requested on 2026-12-29. New feature: the original has nothing like it outside Hybrid. Contains F03 (restart margin), which is not built alone.
**Status: final rule, 2026-12-30, off by default. Tested only in two models of houses, never in a real one. A change of the numbers needs the test in `tests/system`.**

**Condition: no new bugs, more important than the protection itself. In doubt it steps aside; an open doubt keeps it out of a release.**

**Second requirement (2026-12-30): "we need to know when it acts and for how long and why"**, on the page, the screen and in Home Assistant. Section "When it acts, how long and why".

So F05 may do exactly one thing: replace "heat" by "no heating" for a limited time.
It never raises or changes a water setpoint, never asks for heat the control did not ask for, never touches hot water, the PID integral, other settings or the link. When in doubt it steps aside and the original's result goes through.

## Purpose
A home often needs less heat than the boiler's lowest power. Then the burner starts many times a day for a few minutes each: wear, noise, unburnt gas. The boiler stops itself because the water gets too hot, and the thermostat switches heating off and on
around its limit. F05 lets the burner **rest** after a short burn and, with the PID, waits until a little more heat is needed than at the switching limit (**margin**). The longer the last burn was, the less of both; after a burn of 20 min or more F05 does nothing. The margin is only for a room that hovers around its target, where **the control** ends every burn. As soon as the boiler has stopped by itself while heat was wanted, there is only the rest. Both end at once when the room gets noticeably too cool.
It hardly saves gas. "No cycling at all" is not the goal. Nothing is learned: only the length of the last burn counts, so it cannot creep towards on/off heating.

## The rule in short
The exact rules are under "Rules, once per control pass"; if the two ever differ, those count.
1. **How long was the last burn?** Up to 5 min: factor `f` = 1. From 20 min: 0. In between it falls evenly. Hot water, flames under 15 s and burns under 10 min just after hot water leave `f` as it was.
2. **Rest.** After the flame has gone out, heating rests for R x `f` (R = 20, 25 or 40 min). A rest that would be under 10 min is left out.
3. **Margin**, only with the PID and only if the control, not the boiler, ended every burn since it last began to want heat: heat starts when the PID asks for M x `f` more than its lower bound (M = 1, 2 or 3 K, at most half of its range).
4. **Comfort limit.** Rest and margin end as soon as the room is C = 0.15 K too cool. No rest begins from 0.10 K on.
5. **Raised target:** heat at once. **Hot water:** never touched.
6. **It steps aside** when in doubt (table below), and for 24 h when the room got 0.25 K too cool after two rests in a row.
7. **Hard limit**, written separately: never more than 60 min without heat, never more than 3 min in a room that is too cool.

| What happens | What F05 does |
|---|---|
| Start, restart | The first heat goes through. No rest and no margin until a burn that counts has ended. A day aside, the last pauses and the sums of 24 h are forgotten |
| Reduced start after several crashes | Nothing at all until the next full start; the page says so. The setting stays |
| Switched on | As after a start. Switched off: from that pass on the original's result, all state is gone |
| Another level | Acts at once, also on a rest that is running; a day aside goes on |
| Mode off, cooling, manual water temperature, Hybrid | Steps aside. Back in normal heating: as after a start; a day aside goes on |
| Boost, hold, away, a schedule point, remote target | Only the changed target counts. Higher: heat at once, a rest is over. Lower: the control switches off by itself, and that burn counts as ended by the control |
| Tap opened | Hot water as always. A rest runs on; a heating burn that the tap ends is followed by no rest |
| The boiler never reports its flame | Nothing at all, and the page says so |
| No answer, boiler fault, room temperature unknown | Steps aside until it is over, then as after a start |

## Settings
| Page text | Key (NVS and API) | Type | Values | Default |
|---|---|---|---|---|
| **Burner protection** | `burnerProt` | u8 | 0 Off, 1 Gentle, 2 Balanced, 3 Few starts | **0 = exactly the original** |
| Advanced: Rest after a burn | `bpRest` | u8 | 0 = as the level, 10 to 45 min; the longest rest, after a short burn (why not less: "Taking heat away") | 0 |
| Advanced: Heat again when the room is too cool by | `bpLimit` | float | 0 = 0.15 K, otherwise 0.1 to 0.5 K. More than 0.15 K: fewer starts, but the room may get more than 0.3 K colder than without F05; the help says so | 0 |

| Level | R, longest rest | M, largest margin (PID) | Text |
|---|---|---|---|
| Off | - | - | "As the original." |
| Gentle | 20 min | 1 K of water | "Short rests." |
| Balanced | 25 min | 2 K | "Longer rests." |
| Few starts | 40 min | 3 K | "Longest rests." |

**C, comfort limit: 0.15 K at every level.** Below the text of the level: "In simulated homes the burner started about 10 to 30 % less often. In almost all of them the coldest hours were at most 0.3 °C cooler."
**What the levels mean:** they differ where the control switches the burner off and on around the target, above all with a boiler that is much too strong. Where burns are long, F05 hardly acts and the levels are almost the same. That is intended.
**Where it brings little:** in the 33 small flats of the model, with a boiler that starts slowly, starts fell only from 7.5 to 7.4 a day.
**Why Few starts can save less than Balanced:** longer rests cool the room more, so F05 more often steps aside for a day ("A room that cools too fast"). In the model this shows only in the quicker of the two rooms; it cools faster than measured houses do.

Help: "For gas and oil boilers; leave it off with a heat pump. After a short burn heating rests for a while, so the burner starts less often. A few homes can get up to about 0.6 °C cooler for a while, or one or two starts a day more. Compare the starts of the last 24 hours."
**For the guide,** shortened out of the page (2026-12-30): Gentle and Balanced had about 10 to 25 % fewer starts, Few starts 10 to 30 %. After long burns nothing is held back. Heat comes back when the room is 0.15 °C too cool, and at once when the temperature is raised above the room's. Fewer starts, not less gas. Starts for hot water cannot be reduced.
The room gets a little cooler with a heating curve or constant temperature that only just suffices; up to 0.6 °C with a slow room sensor, a home that cools quickly or much water in the radiators. If pauses make the room too cool twice in a row, the protection leaves heating alone for a day and says so on the page. More starts instead of fewer are most likely in long frost.
**Off when delivered.** Nobody gets it without choosing a level, and this text stands directly below the choice.
Missing key = off, also in a restored backup. Values outside the range are refused (03a) and also limited where they are used. The original ignores the unknown keys.

## Where it sits: one module, one entry, one place
- One small class in `core/` with one function: inputs + own state + time in, "hold back: yes or no" out. No access to anything else.
- One call, in the control pass, directly after `flow` = limits(w) (spec 01, 4.7 and 4.8): **if it says yes, `flow` = 10**, the value the original uses for "no heating". Nothing else in the firmware reads the module, except the display part.
- With `burnerProt` = 0 the call is not made. The first pass that finds it 0 puts all state back to the start values, once; otherwise a rest from before could go on after switching off and on.
- Beside the answer it writes **notes** for the display part: kind of holding back, trigger with its numbers, what let heat through, time left. The rules and the hard limit never read them; a build without the notes decides bit for bit the same.

**Inputs:** now (ms); w before the limits; `flow` after them; `lower` and `cap` as F10, rule 1, gives them to the PID (`lower` = 10 without a PID floor); algorithm; `room_target`, `room_filtered`; `HysteresisBot`, `HysteresisTop`; flame, `ch_active`, `dhw_active`, `fault` from the confirmed ID 0 (spec 02) and its age; flame, `ch_active` and hot water of the latest accepted ID 0, confirmed or not (`last_status`); the conditions below. Not read: water temperature,
modulation, ID 14, any hot water value except the one bit.

**State** (RAM only, nothing stored):

| Name | Start value |
|---|---|
| `asking`: heat is let through | **1**, so the first heat after a start is never held back |
| `resting`, `rest_from` | **0**: a restart begins without a rest |
| `lit`, `lit_from`, `flame_last`, `burn_after_water`: the burn itself, from its lighting | 0 |
| `burning`, `burn_from`: the part of it that may be followed by a rest; a raised target starts it anew | 0 |
| `f`: how much of the rest applies, 0 to 1, from the last burn | 0 |
| `m`: how much of the margin applies, 0 to 1, from the last burn | **0**: while nobody knows who ended the last burn there is no margin |
| `cut_out`: the boiler has ended a burn by itself in this stretch of wanted heat; `heat_before`: heat in the last pass; `by_boiler`, `no_margin`: read when the flame goes off | 0 |
| `after_water`, `water_last` | 0 |
| `last_target`, `last_pass` | present values |
| `watch`, `watch_from`, `watch_target`, `bad`; `day`, `day_from`: a room that cools too fast, kept like the hard limit | 0 |
| hard limit, separate: `held_ms`, `gap_ms`, `cold_ms`, `aside_until`, `aside` | 0 |

## It steps aside
The state of the rules goes back to the start values and the original's result goes through, as long as one of these is true. **The hard limit keeps its numbers:** for it such a pass counts like any other (heat wanted = heat has passed; not wanted = gap), and its time aside goes on and runs out by the clock whatever line applies. Only `burnerProt` = 0 clears it too. Each line is one unit test. *Word*: what page and Home Assistant show; the first line that applies counts.

| Case | Condition | Word |
|---|---|---|
| Setting off, or level unknown | `burnerProt` not 1 to 3 | nothing is shown |
| Heating off, cooling mode, frost protection of Hybrid | `ch_enable` = 0 | `heating off` |
| Hybrid | algorithm 3 (has its own rules) | `Hybrid` |
| Calibration of the lowest power | running | `calibration` |
| Manual water temperature, fail-safe after a sensor failure | `manual` = 1 | `manual mode` |
| Link lost, or for more than 30 s no ID 0 answered with READ-ACK or WRITE-ACK | DATA-INVALID does not renew the bits, so it does not count. Before the first answer the time counts from the start. Once reached it stays until the next such answer, so a wrap of the clock cannot make old bits look fresh | `no answer from the boiler` |
| Boiler reports a fault | `fault` = 1 | `boiler fault` |
| Boiler can cool (then it is a heat pump) | ID 3 | `heat pump` |
| Room unknown, not a number, or outside -10 to 50 °C; target the same | checked each pass | `room temperature unknown` |
| Built-in sensor stands in (F01) | fallback active | `built-in sensor stands in` |
| Cold room | `room_filtered` < 10 °C | `cold room` |
| Early start of the schedule is warming up (optimum start) | pending; otherwise a rest would change the learned and stored warm-up time | `early start` |
| `lower` or `cap` not a finite number, or `lower` > `cap`; w not finite although `flow` > 10; with curve or constant temperature `HysteresisBot` or `HysteresisTop` not finite (check the values themselves: the larger of 0 and NaN can come out as 0) | w = NaN with `flow` = 10 is **not** this case: it is how PID and curve say "off" | `limits unknown` |
| Time jump: more than 10 s since the last pass | difference of the 32-bit clock, so a wrap is no jump | `time jump` |
| After 60 min held back, for 10 min | hard limit | `after the time limit` |
| After 3 min held back in a room that is too cool, for 60 min; only possible through a fault in the rules | hard limit | `after the safety limit` |
| The room got too cool after a pause, for 24 h | see "A room that cools too fast" | `room cools too fast` |

**A room that cools too fast.** Where a room loses its heat quickly, or a slow sensor reports it late, no comfort limit is early enough: the room goes on falling until the heat arrives. F05 then notices it afterwards and leaves that home alone for a day, instead of trying to be cleverer.
After every rest a **watch** looks for 30 min whether the room got too cool. Two bad ones in a row are needed, because one alone also comes from an opened window.

| Watch | When | `bad` |
|---|---|---|
| begins | in the pass in which a rest (rule 3) ends by time or because the room is too cool; not when a raised target ends it. Also if heat does not pass in that pass, because the wait for the margin follows or no heat is wanted | as it was |
| ends, **bad** | e reaches **C + 0.10 K, but at least 0.25 K**. With C = 0.15 K that is 0.25 K; with a `bpLimit` of 0.5 K it is 0.6 K, so F05 never steps aside from somebody's own choice | + 1 |
| ends, **good** | 30 min have passed, or the next rest begins | 0 |
| ends without a verdict | `room_target` changes, water = 1, or another line of the table applies (so also after the hard limit) | as it was |

The watch is looked at before rule 1, from the pass after its beginning, so the second bad one already lets heat through in its own pass. If several are true in one pass, "without a verdict" comes first, then "bad". e <= 0 does **not** end it: a slow sensor shows the fall only later. After a wait for the margin alone there is no watch: almost every start of heat follows one, so one opened window would count twice.
- **Begins** when `bad` reaches 2; `bad` is 0 again.
- **Lasts** 24 h by the clock of the control, whatever else happens; a changed target does not end it. It ends early only with `burnerProt` = 0, which means "try again" and also sets `bad` to 0. A restart forgets it, on the page and in Home Assistant too: then two more rests may get too cool before it is noticed again. The 24 h need no time of day. It is kept with the numbers of the hard limit, so other reasons for stepping aside do not clear it.
- **A window** opened after two rests in a row can cause it too. That is intended: a day like the original does no harm.

## Rules, once per control pass, in this order
- **heat** = `flow` > 10 (the original wants heat).
- **e**, how much too cool: `room_target` - `room_filtered`. With curve and constant temperature plus the largest of 0, `HysteresisBot` + 0.15 and `HysteresisTop` - 0.15. So the comfort limit follows the switching points of a user who has moved them up; with the points as delivered nothing changes. The price: where the water only just suffices, such a user gets less protection, never more starts than without F05 in the models.
- **water**, **flame**, **`ch_active`** = the bit, confirmed **or** in the latest accepted answer. Confirmed needs two equal answers, about 5 s: a short tap stands in one only, and a boiler that has just lit again must not have its heat taken away (some drop `ch_active` together with the flame).

1. **Hot water.** water = 1: `lit` = 0 and `burning` = 0 (hot water ends a heating burn, no rest follows, `f` and `m` stay as they were), `after_water` = 1, `water_last` = now. `after_water` = 0 when `water_last` is 10 min ago; apart from stepping aside nothing else clears it.
2. **Burn.** If heat = 1 and `heat_before` = 0, a new stretch of wanted heat begins: `cut_out` = 0. A rest or a wait of F05 is no end of a stretch, because heat is what the control wants. b = flame and `ch_active` and not water and `asking` = 1, still from the last pass: heat was let through in it. (Right after a start or after stepping aside that is the start value 1.)
   - b = 1: `flame_last` = now. If `lit` was 0: `lit` = 1, `lit_from` = now, `burn_after_water` = `after_water`. If `burning` was 0: `burning` = 1, `burn_from` = now.
   - First pass with b = 0 while `lit` = 1: `by_boiler` = `asking`, still from the last pass; `no_margin` = `by_boiler` or `cut_out`. If the flame comes back within 30 s, both are read anew at the next gap.
   - b = 0, `lit` = 1 and **`flame_last` is 30 s ago: this pass is the end of the burn.** It is found once, and **also when `burning` is 0** (a target raised after the flame went off). Until then F05 does not take the request away, and a flame that comes back goes on with the same burn. In this order:
     1. L = `flame_last` - `lit_from`, the length of the whole burn; a raised target in between does not shorten it. `lit` = 0. If `by_boiler`: `cut_out` = 1, however short the burn was.
     2. **`f` = 1 for L <= 5 min, 0 for L >= 20 min, (20 min - L) / 15 min in between. `m` = 0 if `no_margin`, otherwise `f`** ("Who ended the burn" below). Both stay as they were if L < 15 s, or if L < 10 min with `burn_after_water` (the water was hot from the tap, the room got almost nothing, so the burn says nothing about the demand).
     3. **No rest** if `burning` is 0, or `flame_last` - `burn_from` < 15 s, or L < 10 min with `burn_after_water`, or e >= C - 0.05 K (it would end almost at once), or **R x `f` < 10 min** (see "Taking heat away"). Otherwise `resting` = 1, `rest_from` = `flame_last`, `asking` = 0. In both cases `burning` = 0.
3. **End of a rest:** `resting` = 0 when now - `rest_from` >= R x `f`, or as soon as e >= C. `f` cannot change during a rest. R is the present setting, so a changed one acts at once.
4. **Raised target:** `room_target` more than 0.05 K above `last_target` (not "at least 0.1": as `float`, 52 of the 200 steps of 0.1 K between 10 and 30 °C are smaller than that) and e > 0.05 K: `resting` = 0, `burning` = 0, `asking` = 1. `burning` = 0 also with the flame on: otherwise a raise in the 30 s of rule 2, or just before the flame goes off, would be followed by a rest. `lit`, `lit_from`, `burn_after_water`, `f` and `m` are not touched: the raise takes a rest away, it does not shorten the burn.
5. heat = 0: `asking` = 0, answer **no** (there is nothing to hold back).
6. heat = 1, not `resting`, `asking` = 0: `asking` = 1 if the algorithm is not the PID, or w >= `lower` + min(M x `m`, (`cap` - `lower`) / 2), or e >= C.
7. Answer: **hold back = not `asking`.**

**Who ended the burn.** The margin applies only if the boiler has not ended any burn itself since the control last began to want heat. When the flame goes off: did **the pass before** still let heat through (`flow` > 10 was sent)? Yes: the **boiler** ended the burn. No: the **control**. The display part decides `burn_ended_by` by the same rule.

| Case | Counts as |
|---|---|
| The boiler cuts out, because the water is too hot or for a reason of its own | boiler: no margin, also not after later burns of this stretch |
| The boiler cuts out, lights again while heat is still wanted, and the control ends that second burn | no margin: the first one decides |
| The control switches heat off, whatever the reason (room warm enough, target lowered by hand, end of a hold or a boost, a schedule point), and the boiler never stopped by itself in this stretch | control: margin M x `f` |
| Heat off and flame off first seen in the same pass, or the flame seen going out before heat is switched off | boiler. The status word reaches us up to 5 s late, so within these seconds it can also be read as the control; both are harmless |
| A rest or a wait of F05 between two burns | the same stretch goes on, `cut_out` stays |
| Raised target, a boost, or a change between manual and schedule while heat is wanted | the same stretch goes on, `cut_out` stays. If the control wanted no heat in between, a new one begins |
| Hot water takes over in the middle of a burn | nobody: rule 1 ends the burn, `f`, `m` and `cut_out` stay as they were, the stretch goes on. The heating burn after it is a new one, with the exception for burns after hot water |
| Mode switched off, boiler fault, link lost, or any other line of "It steps aside", during or after a burn | unknown: start values, no margin |
| The boiler never reports its flame | unknown for good: no margin and no rest, F05 does nothing |
| Restart, or burner protection switched on, during or after a burn | unknown: no margin. If the flame still burns, the end of this burn is read as usual, with the length seen since then |

**Why no margin once the boiler has stopped by itself:** with the margin the next heating begins in a slightly cooler room, so the control switches off a little later, and the boiler fits in one more short burn from water that has cooled. In one house the margin alone made up to 3 more starts a day this way in one model and 2 in the other, and the room got colder too. Looking only at the last burn was tried and is not enough: after a cut-out the boiler often lights once more, and the control ends that short burn. Without any margin a home whose boiler is much too strong gains nothing, because there the control ends almost every burn.

**Exactly, for the tests:** times in whole ms. R x `f` is rounded down to whole ms and is worked out in 64 bits (45 min x 15 min in ms does not fit into 32). At L = 5:00.000 `f` is 1, at 20:00.000 it is 0. `m` comes before the smaller of the two in rule 6. Rule 4 and the hard limit use the plain e; the hard limit knows nothing of `f` and `m`.

**Where 5 and 20 min come from:** up to 5 min is what F05 is there to prevent, so these burns get the whole rest. In the liveliest room of the models burns after a rest last 15 to 20 min; if those still got a rest, one rest would lead to the next, and a large house on a cold day had more starts than without F05. A fixed limit instead of the slope ("no rest after X min") was tried: X 20 and
X 30 gave more starts in two large houses; X 15 did not and cost about as much as the slope, but there one second more or less of burning decides between the whole rest and none. A slope from 10 to 20 min gave more starts in one house. The margin has the same factor because it did the same harm after burns of 60 to 110 min.

**What happens to `f`.** `m` changes and stays together with it: it is 0 if the boiler has stopped by itself in this stretch of wanted heat, otherwise `f`. Each line is one test, once ended by the control and once by the boiler:

| Case | `f` afterwards | Rest |
|---|---|---|
| Burn of 4 min / 12:30 / 25 min | 1 / 0.5 / 0 | whole / Few starts 20 min, Balanced 12:30, Gentle exactly 10 min / none |
| Burn of 12:31, 14:01 or 16:16 | 0.499 / 0.399 / 0.249 | none with Gentle / Balanced / Few starts (1 s less than 12:30, 14:00 and 16:15: a rest of 10 min) |
| Flame of 10 s after a burn of 30 min | 0, as it was | none |
| Burn of 40 s | 1 | whole |
| Burn of 30 min, target raised in the middle | 0 | none |
| Burn of 30 min, raised 20 s before the flame goes off, 5 s before, or 10 s after | 0 | none |
| Burn of 4 min, raised 2 min before its end, or 20 s before | 1 | whole |
| Burn of 4 min, raised 10 s before its end, or 10 s after | 1 | none |
| Heating burn of 25 min ended by hot water, `f` was 1 | 1, as it was | none |
| Burn of 6 min that began 2 min after hot water, `f` was 0 | 0, as it was | none |
| Burn of 25 min that began 2 min after hot water | 0 | none |
| Flame off for 20 s in the middle of 25 min | 0 (one burn) | none |
| Switched on, stepping aside over, or restarted with the flame on, which then burns 3 more min | 1: only the part seen counts | whole. Up to one rest too many, accepted instead of one more state |
| `burnerProt` = 0, or stepping aside | 0, start value | none |
| Rest ended early by e >= C or a raised target | as it was | - |
| The boiler never reports its flame | 0 | none, and no margin |

**Why 30 s in rule 2** (one rule instead of three exceptions): a boiler that puts the flame out before it reports hot water, a tap of a few seconds, and a flame that is lit again after some seconds all look like the end of a burn at first.

**Hard limit, written separately, works on the answer only** and knows none of the state above:
- `held_ms` adds up the time held back, `cold_ms` the part of it with e >= C. Each pass that would hold back first adds the time since the last pass, then the limit is checked: with passes of 1 s heat is held back for exactly 60:00 or 3:00 at most. Both go to 0 when heat has passed. `held_ms` also when no heat has been wanted for 30 min, otherwise minutes from the morning would cut a pause in the afternoon short. `cold_ms` not: it is the guard against faults.
- `gap_ms`: time without heat wanted since the last pass held back. If heat is wanted again and still held back after less than 2 min, the gap is added to `held_ms`. So the 60 min run by the clock through short gaps, and the end that is shown cannot slip. Hot water does not stop them either.
- `held_ms` > 60 min or `cold_ms` > 3 min: the answer becomes **no**, the state of the rules and `held_ms`, `gap_ms`, `cold_ms` go to the start values, and F05 steps aside: **10 min after the 60 min, 60 min after the 3 min.** If both are reached in the same pass, 60.
- The 60 min are also the normal end of a wait for the margin, at times of low demand. A whole hour aside would leave the burner alone just when it cycles most. The 3 min can only be reached through a fault in the rules, because rules 3 and 6 end at once at e >= C.

So: no rest longer than R, none planned for less than 10 min, none after a burn of 20 min or more; no holding back longer than 60 min; none at all when the room is C too cool, after a raised target, after a restart.

### Taking heat away and giving it back
Some boilers forget their own waiting time as soon as the request for heat drops, even for 10 s. Heat taken away for a moment would then make the burner light sooner than without F05. So a request that is being served is only taken away by a rest, that is, when the burner has gone off by itself 30 s before. The wait for the margin takes nothing away: it
begins only after the control itself has switched off. **So a rest that would come out shorter than 10 min is left out:** the request stays, and the boiler's own waiting time does the work. That means a rest after burns of up to 12:30 min (Gentle), 14:00 min (Balanced) and 16:15 min (Few starts); with `bpRest` = 10 only after burns of up to 5 min.
A rest gives heat back early only here:

| Heat comes back because | Shortest | Why it is right |
|---|---|---|
| the rest is over | 10 min | not before the boiler's usual waiting time is over. Tried with boilers that wait 10 min and forget it: with rests of 5 min 6 of 40 houses had more starts than without F05 (heating curve: 11), with 10 min none |
| room too cool (e >= C) | about 2.5 min in the model | the room goes first. Without the 0.05 K in rule 2 it was 1 s, and in 60 houses with constant water temperature 210 rests ended so within 10 min; now none |
| target raised | any | somebody wants heat now |
| stepped aside, switched off | any | in doubt the original goes through |

### Where 0.15 K comes from
The sensor reports late, so the room goes on falling after heat has come back. The limit of 0.3 K for the real air therefore needs a lower number in the rule. Tried in the model, with Gentle still at 15 min: 0.12 K cost up to 1 start a day and did not help the coldest house (0.346 instead of 0.335 K below "off"); an earlier watch (0.20 instead of 0.25 K) changed hardly anything. Looking 5 min ahead was tried and left out.

### What it brings, and where it does not
All simulated: 100 invented houses, each with two rooms ("quick" from the standards, cools faster than measured homes do; "slow" with more heat in walls and furniture), PID, no taps, 20 days in the house's own climate (mean outside -3 to 11 °C), a boiler that needs 5.5 min from lighting to its highest heating power, the room sensors of the test plan. Starts a day; "coldest" = how much colder the coldest 5 % of the hours are in the worst house.

| Weather, room | Off | Gentle | Balanced | Few starts | Coldest, worst house |
|---|---|---|---|---|---|
| Own climate, quick | 26.7 | 23.7 | 24.1 | 24.5 | 0.27 K; house 93: 0.45 K |
| Own climate, slow | 29.5 | 22.7 | 21.6 | 20.9 | 0.25 K |
| 200 fresh houses, own climate, quick | 27.1 | 22.7 | 23.2 | 24.3 | 0.27 K |
| 200 fresh houses, own climate, slow | 30.2 | 23.5 | 22.3 | 20.7 | 0.27 K; fresh house 67: 0.57 K |
| Steady 11 °C, quick | 13.5 | 12.5 | 12.4 | 12.4 | 0.24 K |
| Steady 11 °C, slow | 14.0 | 12.4 | 12.0 | 11.2 | 0.17 K |
| Steady -2 °C, quick | 32.0 | 27.7 | 28.9 | 29.3 | 0.27 K; house 93: 0.49 K |
| Steady -2 °C, slow | 36.4 | 26.9 | 25.5 | 24.3 | 0.26 K |
| Fast sensors (0 to 15 min), quick | 27.8 | 25.8 | 25.8 | 26.0 | 0.14 K |
| Fast sensors, slow | 30.6 | 24.2 | 23.4 | 23.8 | 0.23 K |
| 33 small flats, quick | 7.5 | 7.4 | 7.4 | 7.4 | 0.03 K |

- **More starts than without it, own climate:** every house above +0.2 a day over 20 days was run again over 80 days. Two stay above it: house 69 (slow room, radio thermometer with 3.5 min lag, a boiler that lights again 30 s after a cut-out) with +0.15 / +0.12 / +0.39 at the three levels, and with the fast sensors house 76 (quick room, 10 min lag) with +0.23 / +0.31 / +0.05. The others were chance: 25, 38, 53, 65, 73 and, with the fast sensors, 24, 69 and 85 have at most +0.13.
- **Named condition, a room that cools quickly together with a slow sensor** (falls 1.8 K or more in the first hour without heat at 15 K difference to outside, sensor lag 20 min or more: 6 of the 100 quick rooms): such a room may get up to about 0.5 K cooler. Of the six only house 93 did (1.80 K, 23 min): 0.45 K in its own climate, 0.50 K over 80 days at -2 °C.
- **Stress case, 80 days at a steady -2 °C:** there a few homes can get about one start a day more. House 55 (quick room) +0.25 / +0.98 / +0.83 a day at the three levels, house 100 (slow room) +0.30 / +0.61 / +1.14, house 98 (slow room) +0.46 / +0.36 / +0.36. Over 80 days of their own climate house 55 has fewer at every level (31.6 to between 31.1 and 31.3) and house 100 too (27.9 to between 25.4 and 26.5); house 98 stays as it was (16.7). The average of all houses falls clearly in the cold too.
- **200 fresh houses**, seeds 7f78c691 + 1 to 200, from the commit that fixed the rule before they were drawn. The rule was not changed afterwards. Every house above +0.2 over 20 days was run again over 80 days.
- **Limits missed by 2 of these 200, accepted.** The limits were: in the house's own climate at most +0.2 starts a day, for rare kinds of houses +0.5; at most 0.3 K colder, for rare kinds 0.5 K. Over 80 days:
  - Fresh house 37 has more starts. Quick room: 15.2 without F05, +1.60 / +0.24 / +1.33 a day at the three levels. Slow room: 14.5, +0.39 / -0.33 / -0.45. Kind: the boiler's lowest power (3.1 kW) is close to what the house needs (about 3.4 kW at its mean of 4 °C outside), small radiators, sensor lag 8 min.
  - Fresh house 67 gets colder: slow room, Few starts, 0.57 K (Gentle 0.04, Balanced 0.13), with 21 instead of 51 starts a day. Kind: a slow sensor (22 min) together with much water in the radiators (146 l). It does not cool fast (0.6 K in the first hour).
  - Of the others one is above +0.2: fresh house 179, quick room, Few starts, +0.23. None is more than 0.3 K colder, also not the 20 to which the named condition applies.
  - How narrow this is: with 2 or 6 °C outside instead of 4 °C house 37 is at most +0.20 above. House 67 stays 0.45 to 0.54 K colder at -1 and 3 °C.
  - The same 200 at a steady -2 °C, 20 days: quick room 34.7 -> 28.7 / 29.4 / 31.0, slow room 39.7 -> 29.3 / 27.4 / 25.7. Worst house for starts: fresh house 1, slow room, +0.91 / +0.35 / +0.35 over 80 days. Coldest: fresh house 67, 0.41 K.
- **Heating curve and constant temperature**, a brief check with 40 houses, own climate, 20 days: no house has more than 0.1 starts a day more, and none is more than 0.11 K colder on average or 0.09 K in the coldest hours. It saves less there: curve 16.8 -> 16.6 / 16.6 / 16.7 (quick) and 22.7 -> 20.9 / 20.7 / 21.0 (slow), constant temperature 13.5 -> 13.3 / 13.3 / 13.4 and 17.0 -> 15.8 / 15.7 / 15.9.
- **Boiler with a slow start**, 16.5 min from lighting to its highest heating power, the 100 houses, 20 days: quick 26.5 -> 23.5 / 23.7 / 24.3, slow 29.3 -> 22.7 / 21.7 / 20.7. Single houses up to +0.5 a day, not run again over 80 days. Coldest 0.28 K, house 93 0.45 K.
- **Taps**, mean of 16 sequences of 5 days, only the eight houses that stood out (55, 69, 76, 93, 98, 100, fresh 37 and 67): at most +0.03 a day.
- **Not run with the final rule:** taps in all other houses, flats with opened windows, raised targets apart from the daily one, the coldest hours with taps, everything on a real boiler.

## Hot water
F05 reads one bit, `dhw_active`, and changes nothing of hot water. What the thermostat sends for hot water does not depend on `flow` (checked in our code: `requests.cpp`, `ot_requests.cpp`, `ot_schedule.cpp`, `ot_setpoint_writers.cpp`).

| Word | With and without F05 |
|---|---|
| ID 0, high byte: bit 1 (hot water on), 2 (cooling), 3 (outside compensation), 4, 5 (summer) | the same |
| ID 0, high byte: **bit 0 (heating)** and the parity bit 31 | may differ |
| **ID 1**, data and parity | may differ: 10 instead of `flow` |
| ID 56 (hot water setpoint, also 60 °C during a legionella run or boost), and whether it is written, read or left out | the same |
| All other words; number, order and times of all words; start and end of the weekly legionella run | the same |

**Test:** the same recorded boiler answers, room values and settings into two copies, F05 off and on. Compare the words sent, with bit 8 and bit 31 of ID 0 and bits 0 to 15 and 31 of ID 1 masked out: **bit for bit the same**, during a rest, during a wait for the margin, at the moment both
begin and end, with hot water on and off, during a legionella run and a hot water boost, for a combi boiler and one with a tank.

| Case | Behaviour |
|---|---|
| Tap opened during a rest | hot water as always; the rest goes on running |
| Tap opened during a heating burn | no rest. Heat stays requested, the boiler goes on by itself afterwards |
| Short burns in the 10 min after hot water | no rest. Later burns count normally, so cycling cannot come back |
| Flame goes off up to 30 s before the hot water bit | no rest, rule 2 |
| Flame stays on some seconds after the bit | a burn after hot water; the real one after it is still exempt |
| Target raised during a burn after hot water | the burn stays one after hot water, counted from its lighting |
| Tap of a few seconds during a burn | the bit stands in at least one answer: no rest |
| Tap of 1 to 2 s, so short that no answer has the bit (answers come every 2.5 s) | a known limit: if the boiler does not light again within 30 s, it is taken for the end of a burn. One rest, ended by e >= C or R x `f`. The status word shows nothing of such a tap |
| Boiler that lights again by itself about 30 s after each cut-out | a known limit: in 1 of 20 rests the flame had just been lit (under 2 s) when heat was taken away. Waiting 90 s instead was tried: such boilers then never get a rest (30 houses: 24 instead of 15 starts a day). For the same reason a boiler that always lights again in under 30 s gets none: as without F05 |
| Tank being loaded, 20 to 45 min | the rest runs on; the room may cool, then e >= C lets heat through at once |
| Boiler keeps its hot water plate warm (flame without the bit) | no burn while `ch_active` is 0 or we do not ask for heat; otherwise at most one rest |

## Boilers that report less
- **Never a flame, or never `ch_active`:** F05 does nothing, because it can see neither the length nor the end of a burn. Page: "Your boiler does not report its flame, so the burner protection cannot work."
- **Never the hot water bit:** a tap of 15 s or more while heat is requested counts as a heating burn, if the boiler reports flame and `ch_active` during it. A rest can follow: no heating for up to R x `f` after the tap, earlier when the room is C too cool or the target is raised. In a model (with the rules before `f`) with 51 taps a day a rest followed up to a quarter of them, and the room was at most 0.3 K cooler on average. If the boiler lights again within about 30 s after a tap, a flame of 1 to 3 s can be cut off; that was rare.
- **Flame stuck at 1:** a burn never ends, F05 does nothing. **Flickering:** gaps under 30 s are bridged, burns under 15 s ignored, else a rest of at most R. Both stay inside the hard limit.

## When it acts, how long and why
Page, screen and MQTT (2026-12-30).

**One source.** A small display part in `core/` reads the notes and the same bits once per pass, after the module. It makes one report; page, screen, MQTT and log get copies of it and only turn it into their words, so they cannot contradict each other. The control never reads it. RAM only: a restart
empties it (Home Assistant keeps its own history). Times are whole seconds since the start in a counter of their own, so neither the wrap of the millisecond clock nor a clock that is set later can make an old entry wrong; each place adds them to its own clock.

**A pause** begins with the first pass in which heat is held back. It ends when heat passes again, when no heat has been wanted for 2 min, or when F05 steps aside or is switched off. Its length is the time heat was really held back. A rest that runs into a wait for the margin is one pause.
- Shown, counted and logged everywhere once it is longer than **30 s**. So a flickering demand never appears. Its reason and numbers are fixed at that moment: a wait that begins while a burn is not yet over (rule 2) becomes a rest after 30 s at the latest, and `f` has its new value by then. After that `f` does not change until the pause is over.
- A rest in a warm room holds nothing back: no pause, the state is `ready`.
- Hot water during a pause changes nothing in the display: heating rests, even while the burner heats tap water. So the texts say "heating rests", not "burner rests".

**The one time** (`until`). Every headline names the latest moment at which the pause ends as things stand now, never only the end of the rest when more waiting may follow. It is computed once, in the display part; page, screen, Home Assistant and log show this number and compute none of their own.
- Without the PID, or with the PID at or above its margin during a rest: the end of the rest (`until_is` = `end of rest`).
- PID below its margin, or `waiting`: the hard limit (`until_is` = `time limit`).
- Against jumping to and fro: below the margin it changes at once to the hard limit; back to the end of the rest only after 2 min without a break at or above it. At the start of a pause the present value counts.
- It may become earlier at any time. **Later only for two reasons:** the PID falls below its margin during a rest, or a setting behind it is changed, also during a short gap in the demand (level, `bpRest`, PID floor, `chMax` or the boiler's limit, algorithm). It never goes beyond 60 min after the start of the pause, and is earlier if minutes from a pause less than 30 min before still count.
- **Hot water does not move it:** both clocks run on while a tap is open. But it is the end of the pause, not the moment of the flame: with a tap open, or during the boiler's own waiting time, the flame comes later. So the texts say how long heating *rests*, not when it burns, and "Now" says so.

### The report
Minutes are made from sums of seconds: `burn_minutes` and `burn_average_minutes` rounded down, `held_minutes`, `last_minutes` and `paused_minutes` to the nearest, at least 1 if there was a pause. The words are fixed, the same everywhere, and stay as they are once released (automations compare them). A place that does not know a word leaves that part out.

| Field | Content |
|---|---|
| `phase` | `ready`, `resting` (rest after a burn), `waiting` (for the margin), `stepped aside` |
| `since` | start of the whole pause, also when a rest has turned into waiting; while stepped aside, the moment from which it has stood aside without a break, whatever the reason was in between. Page only: Home Assistant keeps its own times |
| `reason` | why the pause began: `last burn` or `low demand`. It stays when a rest turns into waiting; the texts for the present follow `phase`, the list of pauses follows `reason` |
| `burn_minutes`, `burn_ended_by` | with `last burn`: its length, from the display part's own count of burns, which also runs while F05 steps aside (`burn_from` of rule 2 would begin only after that); `boiler` (in the first pass after `flame_last` the last pass had still sent `flow` > 10) or `thermostat` |
| `asks_c`, `starts_at_c` | PID only: what it asks for, and `lower` + the margin of rule 6 with `m` in it, from which heat starts. `asks_c` is the present value on the page; in the list of pauses and in Home Assistant the one at the start of the pause |
| `room_limit_c` | the room temperature at which e = C, rounded down to 0.1: below it heat comes back at once. Counted in whole tenths; as `float` it would be 0.1 too low in 77 of 1005 pairs of target and C |
| `until`, `until_is` | **the one time**, see above; `end of rest` or `time limit` |
| `rest_until` | end of the rest, `rest_from` + R x `f`, for the detail text only |
| `stepped_aside_because` | word of the table "It steps aside" |
| `aside_until` | only with `room cools too fast`: its beginning + 24 h. A field of its own, because `until` belongs to a pause everywhere (its tests, the second entity in Home Assistant). `since` is then the beginning of the day aside: no other reason can stand directly before it |
| `hint` | why many starts may remain, see below |
| `last_end`, `last_minutes` | how the last pause ended, and its length |
| `pauses_24h`, `paused_minutes_24h`, `heating_starts_24h`, `burn_average_minutes_24h`, `hours` | 24 slots of an hour, renewed once an hour; `hours`: how many are filled since the start. The running hour is not in them. A pause or burn counts when it is over, in the hour in which it ends |

| `last_end` | When | Page |
|---|---|---|
| `rest over` | R has passed | "rest over" |
| `enough demand` | the margin is reached | "enough heat needed" |
| `room too cool` | e >= C | "room too cool" |
| `target raised` | rule 4 | "temperature raised" |
| `no demand` | no heat wanted for 2 min | "no more heat needed" |
| `time limit` | 60 min | "time limit reached" |
| `safety limit` | 3 min at e >= C; only possible through a fault in the rules | "safety limit, please report this" |
| `stepped aside` | with the word of the case | "stepped aside: boiler fault" |
| `switched off` | setting | "switched off" |

If several are true in one pass, the first of these counts: `target raised`, `room too cool`, `rest over`, `enough demand`. (A rest that is over at e >= C below the margin would not have let heat through by itself.) If a rest ends unseen in a gap of the demand: without the PID its own reason; with the PID what rule 6 finds when heat is wanted again.

| `hint` | Condition | Page: warning at the top of the Heating page |
|---|---|---|
| `target raised often` | at least 6 pauses, more than half ended by `target raised` | "The temperature is raised very often, perhaps by an automation. Heating then starts at once." |
| `no flame reported` | 2 h of requested heat since the start, never a flame or never `ch_active` | "Your boiler does not report its flame, so the burner protection cannot work." |

Two more hints ("the water limit is too low", "the water is not warm enough") were left out of this version: they looked at how many pauses end by `room too cool`, and in the model houses without any fault got one on 20 of 1,500 days. A wrong warning is worse than none.
**Heating starts** and burns: heating only; those that begin within 10 min after hot water are left out. The display part finds them as rule 2 does (30 s bridged, hot water ends one), with "the last pass sent `flow` > 10" for "let through", and with marks of its own: neither stepping aside nor a raised target (rule 4) cuts a burn in two. A burn counts when it is over, with its length, from 15 s on. So starts = burns.
Starts and burns are also counted while F05 is off. The Heating page shows them then too, and only them (lead, 2026-12-30), so that one can compare; screen, Home Assistant and log say nothing.

### Web page
- Fields: times are whole seconds from now; a field that does not apply is missing, never `null`.
  Settings `burnerProt`, `bpRest`, `bpLimit` in `/config-state` and `/save-config`, like every setting.

| Where | Fields |
|---|---|
| `/system-status`, object `burnerProtectionNow`, only while F05 is on | always `phase`; with `hint` also that |
| ... during a pause | `since_s`, `until_left_s`, `until_is`, `rest_left_s` (only while `resting`), `reason`, `burn_minutes`, `burn_ended_by`, `asks_c`, `starts_at_c`, `room_limit_c` |
| ... while stepped aside | `since_s`, `stepped_aside_because`; with `room cools too fast` also `aside_left_s` |
| GET `/burner-protection`: `now` | the same object |
| `day` | `hours`, `pauses`, `paused_minutes`, `heating_starts`, `burn_average_minutes` (missing without a burn): the values of the last row of the report |
| `events`, up to 10, newest first | `ago_s` (since the **start** of the pause), `held_minutes`, `reason`, `burn_minutes`, `burn_ended_by`, `asks_c`, `starts_at_c`, `end` (word of `last_end`), `case` (only with `stepped aside`: the word of the table "It steps aside") |

- `/burner-protection` is new. The Heating page alone reads it, every 8 s. With F05 off (saved value) the answer has only `day` with `hours`, `heating_starts` and `burn_average_minutes`. In a reduced start it is `{}`: nothing is counted then, and a 0 would be wrong.
- In the first 30 s of a pause and during a rest that holds nothing back `phase` is `ready`; in a gap of the demand under 2 min the pause and its phase stay.
- **Home**, only during a pause: one row like that of the hot water, below the quick actions, leading to the setting. It disappears by itself when its time has run out without a new answer. The dial keeps "Idle".

| | Text |
|---|---|
| resting, `time limit` | **"Heating rests till 15:05 at the latest"**, below: **"Burner protection · last burn 6 min. Heats earlier below 21.7°"** |
| resting, `end of rest` | **"Heating rests till 14:30"**, below the same |
| waiting | **"Heating waits till 15:05 at the latest"**, below: **"Burner protection · low demand, starts when more heat is needed"** |

- **Heating**, section "Burner protection" after "Boiler limits": the choice; row "Now"; row "Last 24 hours"; closed list "Last pauses"; "Advanced" with `bpRest` and `bpLimit`. Directly below the choice, always to be seen: the sentences for all levels and the help. With the setting off only these, the starts of the last 24 hours and "Advanced". With Hybrid on the page, one line instead of all: "Hybrid protects the burner by itself."

| "Now" | Sentence |
|---|---|
| Resting, `time limit` | "Since 14:05, until 15:05 at the latest. Reason: the last burn lasted 6 min, the boiler stopped it. The rest ends at 14:30, then heating starts as soon as the PID asks for 39 °C (now 38.2). Earlier below 21.7 °C or when you raise the temperature. An open tap can delay the flame." |
| Resting, `end of rest` | "Since 14:05, until 14:30. Reason: the last burn lasted 6 min, the boiler stopped it. Earlier below 21.7 °C or when you raise the temperature. An open tap can delay the flame." |
| Waiting | "Since 14:05, until 15:05 at the latest. Reason: the PID asks for 38.2 °C, heating starts at 39 °C. Earlier below 21.7 °C or when you raise the temperature. An open tap can delay the flame." |
| Ready | "Nothing is held back now." (A rest may be running unseen in a warm room, and a wait needs no burn before it.) |
| Stepped aside | "Since 14:05 heating works as without it. Reason: the boiler reports a fault." The sentences are below |
| Stepped aside, `room cools too fast` | "Since 14:05, until tomorrow 14:05, heating works as without it. Reason: this room cools too fast for pauses." |
| Reduced start (decision 68): the answer is `{}` and `/system-status` has `reducedStart` | **"Off"**: "The thermostat has crashed several times and goes without burner protection for up to 42 min; then it tries again." No row for the last 24 hours, no list of pauses; the stored choice stays as it is |
| Stepped aside, `Hybrid` | "Since 14:05 heating works as without it. Reason: Hybrid protects the burner by itself." Seen only while Hybrid is in use and another algorithm is chosen on the page, but not saved; otherwise the one line above stands instead of the section |

- Reasons for stepping aside, in the order of the table "It steps aside": "heating is off or not controlled by the room temperature" · (`Hybrid`: see the table) · "the boiler's lowest power is being measured" · "the water temperature is set by hand" · "the boiler does not answer" ·
  "the boiler reports a fault" · "the boiler can cool, so it is a heat pump, which protects itself" · "the room temperature is not known" · "the built-in sensor stands in for the chosen one" · "the room is below 10 °C" · "the schedule is warming up early" ·
  "the water limits are not known yet" · "the thermostat was busy" · "heating was held back long enough, so it is left alone for 10 minutes" · "heating was held back although the room was too cool. It is left alone for an hour. Please report this" · (`room cools too fast`: see the table).
- "Last 24 hours": "5 pauses · 96 min", below "4 heating starts, 17 min each on average. Starts for hot water are not counted here and cannot be reduced." Before 24 h are full: "Last 5 hours", "Last hour"; with `hours` 0 instead of the numbers: "The first numbers come one hour after the start." Without a burn: "No heating starts."
- "Last pauses": "14:05 · 25 min", "Burn of 6 min, stopped by the boiler", "rest over"; with the date if not today. `burn_minutes` 0 (a burn of 15 to 59 s) is "under 1 min", here, on Home and under "Now". Empty: "No pauses since the last start.", during the first pause "No other pauses since the last start."
- Clock: that of the thermostat, else that of the phone; a shown time changes only if the new one differs by more than 30 s. °C and 24 h as everywhere on page and screen (there is no setting for °F or 12 h); all times and temperatures go through the page's one function for each.

### Screen of the thermostat
Heating page, mode heat, only where the line would say `idle`; errors and `heating` go first. No new page, no reaction to a tap.

| | Status line (colour of `idle`) | Small line above it, text_14 `#6a6d6a`, centre +0,-112 |
|---|---|---|
| resting | **`resting, at most 51 min`** | **`burner protection: last burn 6 min`** (`< 1 min`; from 100 min on only `burner protection`) |
| waiting | `waiting, at most 35 min` | `burner protection: low demand` (the numbers are on the page; a water temperature beside the room's would only confuse) |

The minutes are those to `until`, in both lines of the table. Minutes instead of times, rounded up, never 0: works without a clock. Once the time is over the screen shows no pause, like the page, also while the phase stays in a gap of the demand. All fit into the ring (measured: at most 258 of 266 px). Both lines come from `heating_status()`. The small line is created at the first pause and hidden afterwards: a hidden element from the start would break the comparison with the original in all states. `View` gets
`PauseView {kind; minutes_left; last_burn_min (16 bit)}`.

### Home Assistant
- State message (03d 4.3): the object `burnerProtectionNow` behind `scheduleEnabled`, only while F05 is on. It holds the report with `rest_until` and `until` as UTC times (`null` without a pause or a clock) and no value that runs: `asks_c` as it was at the start of the pause, times sent anew only if they move by more than 30 s, whole minutes.
  So the recorder gets a row at a change, not every 5 s.
- Two entities, a list of their own behind the original's 71 (number and order of those stay), group `climate`, `expire_after` as the others:

| | Sensor `burnerProt`, "Burner protection" | Sensor `burnerProtEnd`, "Heating pause ends at the latest": `until` |
|---|---|---|
| Class | `enum`: `ready`, `resting`, `waiting`, `stepped aside`. Its history is the coloured timeline | `timestamp`; "unknown" without a pause (the word `None` is taken without a warning [HA's source, 2026-12-30]) |
| Attributes | all other fields of the report | - |
| Other | no `state_class`, no category | no category |

- Example during a rest: state **`resting`**; attributes **`reason: last burn`, `burn_minutes: 6`, `burn_ended_by: boiler`, `room_limit_c: 21.7`, `until`, `until_is: time limit`, `rest_until`**. Attributes are not converted to °F, so their names carry the unit; clock format and time zone are Home Assistant's.
- Once `until` is over, the phase is `ready` with both times `null`, as on page and screen, also while the core's phase stays in a gap of the demand (`control::is_paused`).
- Templates bear a missing object (`default({})`). The inner key is not called `state`: Home Assistant blocks that name for attributes [its source].
- **Switched off:** both entities are withdrawn with an empty retained message, in that pass and after every later connection while it is off. For this one stored flag "was announced once" (`burnerTold` in the partition `nvs1`), written only when it changes. Never switched on: no flag, nothing is sent.
  The flag is in the flash **before** the first announcement goes out, because after a power cut in between F05 can be off again (its setting is saved seconds later), and then nobody would know of the two entities. If it cannot be stored, they are not announced; the state message has the object all the same, and it is tried again every 10 min.
  It is erased 60 s after the broker took both empty messages, on the same connection and with F05 still off; the broker has answered a later ping by then. Until then they are sent again after every login.
  **It survives "Reset settings", the one exception to "a reset is as new"**, and goes only when MQTT has withdrawn the two entities: otherwise nobody would withdraw them any more, and Home Assistant would keep them as dead ones.
  Automations that use the two entities find nothing while F05 is off; say so in the manual.
- The original's `action`, setpoint and all other values: unchanged. Nothing in `~/otlog`.
- `room cools too fast`: state `stepped aside`, attributes `stepped_aside_because` and `aside_until` (UTC time, `null` without a clock, as with the times of a pause; missing with every other reason). "Since when" is the time of the change of state, which Home Assistant keeps itself. The entity "Heating pause ends at the latest" stays `unknown`, because there is no pause. The screen shows nothing of it (decided 2026-12-30): heating then works like the original.

### Log
Serial console, one line when a pause begins to be shown, one when it is over and one when a day aside begins. A rest that turns into waiting has no line of its own. The minutes of the first are those to `until`, those of the second `held_minutes`.

| | Line |
|---|---|
| begins with a rest | "Burner protection: heating rests, at most 60 min (last burn 6 min, ended by the boiler)"; `burn_minutes` 0: "last burn under 1 min" |
| begins with waiting | "Burner protection: heating waits, at most 35 min (low demand)" |
| over | "Burner protection: heating again after 18 min (room too cool)", in brackets the word of `last_end` |
| over, `no demand` and `stepped aside`, where heating may stay off | "Burner protection: pause over after 18 min (no demand)", "Burner protection: pause over after 18 min (stepped aside: boiler fault)" |
| a day aside begins | "Burner protection: left alone for 24 h, the room got 0.4 K too cool after a pause" |

### Tests
1. **While F05 is off:** page, screen and all messages equal to the original (existing comparisons and vectors); only the choice in the settings is there.
2. **One table for all places:** one recorded run for every phase, reason, end, case and hint; page text, screen text, state message and log must name the same one with the same numbers. A word without a text fails the test.
3. **True times:** a rest never lasts longer than `rest_until` said, a pause never longer than `until` said, also with hot water and with short gaps in the demand in it. `until` moves later only if the PID has fallen below its margin or a setting has changed since the last pass held back. Page, screen, state message and log show the same `until`. The sum of all pauses equals the passes with "hold back".
4. **Notes change nothing:** decisions with and without them bit-identical over the random runs.
5. No clock, clock set or corrected during a pause, change to summer time, wrap of the millisecond clock, 50 days without a pause, list full, restart during a pause, switched off during a pause with the broker away.

**Tried already, all of it with the rules before `f` (second version);** the random passes have to be repeated with the present ones. With the designer's reference program, not the firmware: 48 million random passes. No decision changed by the notes; every end above reached (`safety limit` only with deliberately broken rules); no wrong start, length or sum; no rest or pause longer than announced. Four faults planted on purpose were found; one of them only after it was made less rare, so the test in `tests/` needs long burns too.
The one time, over the same number of passes with settings changed at random (5194 pauses with hot water in them): it moved later 737 times because the PID fell below its margin, 14 times after a changed setting, never otherwise; no pause was longer than announced. Three more planted faults were found: gaps not counted, the old headline (always the end of the rest), hot water stopping the hard limit.
After an independent check (rules rewritten from this text) four things changed: 10 instead of 60 min aside after the time limit, old minutes forgotten after 30 min, no rest within 0.05 K of the comfort limit, `bpRest` from 10 min. With the final rules, 48 million passes for the times and 80 million for the rules and limits: nothing wrong, no time later than announced. Six more planted faults were found.
House model, before and after: 60 houses 15.3 and 15.0 starts a day, burns under 5 min 4.6 and 4.3; small flat 4.1 and 4.1; heating curve 17.2 and 17.3. An independent model gave a larger gain.
**Can a chain of pauses keep the room too cool?** Share of any 3 hours held back while the room is below its target, worst case, before and after: 60 houses 92 and 92 %, small flat 46 and 54 %. The room was then 0.04 and 0.00 K below on average. While more than 0.1 K below: 59 and 48 %, small flat 0 and 0 %. Time more than 0.1 K too cool: 155 and 155 min a day, small flat 17 and 17.
The high share comes from rests after very short burns, not from the time limit. What bounds it is the comfort limit. With very weak PID gains (Kp 5, Ki 0.002) and a window opened every day the small flat is more than 0.1 K too cool for 144 instead of 123 min a day; its coldest 5 % of the hours are 0.01 K cooler. 20 min aside gave the same, so it stays at 10.
After the critic the rules 1 to 3 of that version became rules 1 and 2 (numbers and all points: study, section 8). Tried with a boiler whose truth is known: 60 million passes, 72,900 taps in every phase of a pause, a burn and in between, half of them with a flame that outlives the bit by 0 to 20 s; 22,400 raised targets, many of them just after the flame went off; half of the boilers drop `ch_active` with the flame. No rest after a tap that any answer
showed, none after a short burn within 10 min of hot water, no running flame taken away (this boiler lights again after 65 s at the earliest; sooner, and after a tap that no answer showed, see the known limits under "Hot water"), no rest missing, no end of a rest moved by a tap, no rest after a raised target unless the flame had burned for 15 s since. Without the 30 s, the 10 min, the hot water bit of any answer or the raise that ends a burn, the test fails. Flame and `ch_active` of any answer show only with a boiler that lights again within 50 s: without them fresh flames are taken away 2 to 4 times as often.
The random passes for times (48 million) and limits (80 million) were repeated with short taps and raised targets: nothing wrong.
In the larger houses with a floor the shown time still moves later in about 19 of 100 pauses, because the demand really falls during the rest.
In the house model with Balanced the small flat would show about 6 pauses a day, 100 min together, half of them under 16 min, four of five `waiting`; larger houses about 13 a day, mostly `resting`. So `waiting` needs texts as clear as `resting`.

## Interactions
| Together with | Verdict | Test |
|---|---|---|
| PID floor (F10) | `lower` comes from there. "At or below the floor = off" (F10, rule 3) makes the PID want "off", also without a floor. F10 keeps at least 5 K up to `cap`, so the margin is always possible (Few starts: at least 2.5 K when `m` is 1). A changed floor acts in the same pass; a rest goes on | floor 0, 37, just below `cap`; change during a rest and a wait |
| `chMin` | only lifts water that is really requested. The margin counts from the PID floor, not from `chMin`. Holding back gives 10 after the limits, so it is not lifted to `chMin`. Without a floor and with `chMin` 40 it works as well (model: 59 to 21 starts in 60 houses, 11 to 4 in the small flat). Counting from `chMin` was tried: no fewer starts, but up to 52 instead of 12 min without heat | `chMin` 0, 40, above the floor, above `cap` |
| Hybrid, its anti-cycling, low-load pulsing, learning | not used there | bit-identical with F05 on |
| Schedule | a higher target heats at once; a lower one: the algorithm switches off itself | schedule point during a rest and a wait |
| Optimum start | steps aside, so the learned warm-up time stays the original's | the same recorded room into both copies: learned value identical. Not in a simulated house: there the room enters the early start differently |
| The boiler's own waiting time | see "Taking heat away"; F05 does not read or shorten it | boilers with 3 and 10 min, remembering and forgetting it: PID, no house with more starts than without F05. Heating curve: at most 1 of 40 (in the model Few starts had one, the other levels none) |
| Boost F07, hold, away, vacation, remote override (IDs 9, 100) | seen only as a change of `room_target` | each start and end during a rest |
| Target changed all the time by an automation | each rise ends the rest: little effect. A limit, not a fault | target +0.5 K for 10 of every 20 min |
| Open window F06, summer cut-off by outside temperature | exist only in Hybrid. Bit 5 of ID 0 does not depend on `flow` | words, as above |
| F01 | steps aside while the fallback is active | switch over and back during a rest |
| F04 | none | - |
| Legionella, hot water boost | none, see "Hot water" | words, as above |
| Cooling | mode cool has `ch_enable` 0: steps aside; a boiler that can cool: never used | mode changes during a rest |
| Wrap of the millisecond clock (49.7 days) | only differences; `resting`, `burning` and `after_water` are cleared when over, so no old time can come alive again | wrap during rest, wait, burn, aside |
| Health check of the boiler (spec 02) | counts only during heating burns; "no heating" is not a fault to it. Fewer burns can mean fewer than 60 samples in an hour, then it judges nothing | 180 days: same verdicts or none |
| Dead boiler, link watch | goes by answers, not by flame. All words go on during a rest | link lost and back during a rest |
| Saved PID integral | not touched; it follows the room as always | number of writes not higher |
| Home Assistant, screen | `action` is "idle" as whenever the control itself is off (heating bit and flame are off). An own automation of the user that warns about "no heating" would see longer pauses: said in the manual | texts, values |

## Side effects (decision 0006)
**Condition:** F05 on, not stepped aside, heat wanted, and `resting` or `asking` = 0. **Changes:** `flow` = 10, so bit 0 of ID 0 and ID 1. **Read by:** boiler; screen, page, API, MQTT ("water setpoint", action, CH setpoint); history.

## Budget (replaces the line of F03)
| Feature | Processor | Memory | Bus, radio, storage | Verdict |
|---|---|---|---|---|
| F05 burner protection | about 30 comparisons per second, display part about 10 more | control 88 bytes; display part 600 (10 pauses, 24 hours and the running one of 12 bytes each, the present pause); a copy of 216 for each reader, so about 1.5 KB together with four readers (page, screen, MQTT, log); only the control part in internal memory, the rest in PSRAM (about 660 bytes of the internal limit are left); fixed, no allocation; code about 6 KB in `core/`, 1.2 KB of it the words. Measured with the chip's compiler (-Os) on 2026-12-30 on the final rule, before the review of the code | three settings and one flag, written only when changed. Only while on: about 450 bytes more per MQTT state message (longest then 2,770 of 4,096), two announcements. Page 2 to 3 KB (113.9 of 125 KB used) | negligible |

## Test plan
1. **Off is the original:** build without F05 against F05 off: bit-identical over all recorded vectors and the long random runs. The same after switching on and off again in the middle of a burn, a rest and a wait: from the next pass on the result is what the original gives with the same integral and room.
2. **Unit tests:** each rule, each line of "It steps aside", "Hot water", "Interactions"; the critic's cases, `tests/unit/burner_protection_cases_test.cpp`; every line of the tables "What happens to `f`" and "Who ended the burn"; target raised 5 s before, 0, 3, 10 and 31 s after the flame goes off: nothing held back after the raise; raised 20 s before the end of a burn of 4 min: a rest. e at C - 0.05 K and C, just below and above. A room that cools too fast: every line of the table of the watch; bad, good, bad: no day aside; bad, no verdict, bad: a day aside; `bpLimit` 0.1 and 0.5; another level during the day (it goes on); the wrap of the clock during the 24 h.
3. **Random attack on the module:** random and impossible inputs, millions of passes. Always: never "yes" without heat wanted; never "yes" at e >= C or in the pass of a raised target; no rest begins at e >= C - 0.05 K; limits kept. A boiler with known truth, taps of 1 to 10 s and long ones in every phase, flame outliving the bit by 0 to 20 s, gaps of the flame up to 12 s: no rest after a tap that any answer showed, none after a short burn within 10 min of hot water, no running flame taken away, no rest missing, no end of a rest moved by a tap; no rest after a burn of 20 min or more, none planned for less than 10 min, none longer than R x `f`; `f` as the known truth of the boiler gives it, also with raised targets at every moment of a burn and in the 30 s after it. Faults planted on purpose must be found: L counted from the raise, `f` missed when `burning` is 0, `f` or `m` changed by hot water, the ending read one pass too late, a margin after a burn that the boiler ended or after the short one that follows it, `cut_out` cleared by a rest, the product in 32 bits. Raised target: all 200 steps of 0.1 K from 10 to 30 °C are seen, no step down is.
4. **Hard limit on its own:** the rules replaced by "always hold back": still never more than 60 min, never more than 3 min at e >= C, and then at least 10 and 60 min of free heat. A changed limit (61 min, 4 min) or time aside must make this test fail.
5. **`tests/system`**, long part, all algorithms, houses from 35 to 320 W/K, hot water patterns "none", "few", "normal", "heavy" (60 draws a day), "tank" (all invented), four kinds of boiler timing, short taps, a flame that outlives the bit, re-ignition, a `ch_active` that drops with the flame, `HysteresisTop` up to 1.5 with water that only just suffices. The rule "a cold room gets heat" of `tests/system` stays on; with F05 on it gets F05's limits (e < C, 60 min):

| Measure | Pass if (Balanced against the original) |
|---|---|
| Hot water | starts, times and words the same as in "Hot water" |
| Starts for heating, PID | mean over all houses lower than off at **every** level; the figure is reported. ("At least halved" was the aim of the second version. With such a boiler and the room sensors below the final rule saves about a tenth to a quarter) |
| Burns under 5, 10 and 15 min | all three fall |
| Water follows the demand (PID, houses in which the water limit suffices) | at most 3 points less of the time; average water at most 5 K warmer; no drift over 180 days |
| **Mean** room temperature | PID: at most 0.1 K colder in any house. Curve and constant: at most 0.3 K, also with one or both switching points moved up (the coldest 5 % alone hide a loss) |
| Coldest 5 % of the hours | at most 0.3 K colder in any house with the PID gains as delivered and `bpLimit` 0, at **every** level. C limits the holding back, not the room; weak gains (Kp 5, Ki 0.002) are measured and reported on their own. Accepted exceptions, "What it brings": a room that cools quickly together with a slow sensor, up to 0.5 K; a slow sensor together with much water in the radiators, up to 0.6 K |
| Starts for heating, **every single house, every level**, against F05 off | in the house's own climate without taps at most 0.2 a day more; a house above that over 20 days is run over 80 days, and those count. Of 100 houses up to 3 may miss this or the 0.3 K, by at most 0.5 starts a day and 0.5 K. Accepted beyond that: the two kinds under "Limits missed" (1 of 200 each, up to +1.6 starts a day and 0.6 K). Every house above a limit is listed with its kind. With taps (mean of 16 sequences of 5 days, the same taps for both) at most 0.5 more |
| Stress case, steady -2 °C | a single house may have about one start a day more, if the mean of all houses falls |
| Boilers for these two lines | lowest power for 2.5 min after lighting, then 180 s up to the highest heating power; flame 15 s after the request. Among them some that forget their waiting time when the request drops |
| Room sensors for these two lines | see "Room sensors" below. The room is the real air, not the value of the sensor |
| Heat back after a draw that interrupted heating | on average at most 3 min later |
| Warm-up after a setback | on average at most 5 min longer |
| Gas | mean not higher |

   **Room sensors.** A sensor follows the room late (first-order lag, given as its time constant). Drawn for each house: two thirds built into a wall thermostat, 15 to 25 min, read once a minute; one third a small radio thermometer, 3 to 15 min, a value every 1 to 6 min; both in steps of 0.1 K. Where these come from:
   - **Built in:** nine wall thermostats measured in two laboratories, 15 to 22 min: [NBS Building Science Series 150](https://nvlpubs.nist.gov/nistpubs/Legacy/BSS/nbsbuildingscience150.pdf) (1983, four mechanical ones, air at 0.15 m/s) and a [manuscript from Purdue University](https://www.purdue.edu/engineering/cairesearchgroup/wp-content/uploads/2025/09/Part-1-Stability_analysis_of_load_based_testing_methodology_for_residential_air_conditioners_and_heat_pumps.pdf) (2025, five with a display, air speed not named). Up to 25 min is a margin of our own.
   - **Radio:** makers' figures only: 11 and 15 min for two models of the [RuuviTag](https://ruuvi.com/sensor-step-time-or-sensor-measurement-delay/); the 3 min are worked out from the [data sheet of the HOBO MX1101](https://core.instrumart.com/assets/HOBO-MX1101-Datasheet.pdf) and hold in moving air. How often they send is an assumption.

6. **Display:** see "When it acts, how long and why".
7. **Real boiler:** at least two weeks off and two weeks Balanced in similar weather, with the starts for heating and hot water counted separately.

## Later ideas, not in this version
- **Start band:** in the first 10 min of a burn a setpoint up to 5 K higher. Clearly fewer short burns with curve and constant temperature, nothing with the PID. Left out: it is the only part that raises the water temperature, and it reads a sensor that hot water disturbs.

## Open
- First level to try: Balanced.
- Home Assistant: one try with a real one (entities appear, disappear and come back, coloured history).
