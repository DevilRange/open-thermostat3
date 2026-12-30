# 0010 Oversights are decided objectively
Date: 2026-12-29. Refines 0008 (identical by default) and 0003 (verdicts).

**Step 1: is it an oversight?** We stay with the original unless we are pretty sure that it was one. Signs that count:
- it contradicts the vendor's own page text, manual, release notes or another part of the same firmware;
- the vendor changed it later, or answered a report about it that way;
- the code clearly tries to do something else than it does (dead branch, wrong variable, value never read);
- no sensible purpose can be named, after seriously looking for one.
"We would have done it differently" does not count. In doubt: as the original.

**Step 2: what is best?** Only for oversights with more than one sensible fix. Someone who wrote neither the fix nor the spec decides, in this order:
1. safety (S1 to S6); 2. the vendor's intent; 3. what a user expects and understands without a manual; 4. logic and consistency with the rest of the firmware;
5. smallest change to the original.
Each decision states the options, the reasons, the strongest argument against it, and how sure it is.

**Record:** `docs/design-decisions.md`. Adding or dropping whole functions is not decided this way.
