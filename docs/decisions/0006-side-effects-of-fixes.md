# 0006 Fixes must not have side effects
Date: 2026-12-29.

A fix is accepted only if it changes the behaviour in the faulty case and nowhere else. Tests of single modules cannot show that, so:

1. **Impact note** per fix: the exact condition in which it may act, which values it changes, and who reads them.
2. **Comparison in a whole-system simulation** (`tests/system/`): all of `core/` together with a model of room, boiler, sensors, clock and user. Two copies get the
   same input, one with all fixes off (= the original), one with the fix on. **Any difference while the condition of 1. has never been true is a failure.**
   After the condition was true, the runs must meet again within the time stated in the note, or the note says why not.
3. **Combinations:** every fix alone, every pair, and all together. If a combination fails, switching single fixes off shows which ones interact.
4. **Rules that always hold**, checked in every step of every run, whatever is combined:
   - mode Off never requests heat, except frost protection;
   - the setpoint is finite and within the limits; CH is on only with a setpoint above 10;
   - without a valid room value, link or outside value the output is the defined fallback, reached within its time limit;
   - no lock-out and no fallback lasts longer than its maximum;
   - OpenTherm messages keep flowing, also across the counter wrap and after a restart;
   - a cold room with everything healthy gets heat within a stated time (so that a fix does not make the house cold).
5. **Situations:** normal days, plus random sequences of restart, sensor loss and return, link loss, hot water, changes of mode, algorithm, limits and source,
   schedule and hold, clock jumps, summer time, counter wrap. A failing run is reduced to a short one and kept as a permanent test.
6. A later change to a fix or to shared code repeats all of this. The quick part runs in the gate, the long part before each merge and release.

Limits: the simulation knows only the boiler model we give it. Real boilers and hardware timing are covered by the bench tests (M4) and the season trial (M8).
