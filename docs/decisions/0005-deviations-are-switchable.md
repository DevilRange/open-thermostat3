# 0005 Deviations from the original can be switched off
Date: 2026-12-29. Status: accepted.

We fix proven faults of the original (decision 0003), but the test vectors record what the original does, faults included. So that every vector can
be used, each deviation in `core/` is one named `bool` in `ot3::Deviations`, passed in when a module is constructed.

- Default: all on. The firmware always uses the default; there is no setting for it.
- Parity tests run with all off and must match **every** vector bit for bit. Then each deviation is switched on alone and has its own tests.
- One deviation = one place in the code. Its comment names the entry in the spec.

## Addition (2026-12-29): a fix that acts in several places
Normally a switch is asked in one place. A few fixes need more. Allowed if all places are listed in the comment of the switch, they ask the same named function or value instead of
repeating the condition, and the side-effect test of decision 0006 covers every place.
