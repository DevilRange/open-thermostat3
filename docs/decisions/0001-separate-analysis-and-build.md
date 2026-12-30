# 0001 Separate analysis and build
Date: 2026-12-29. Status: accepted.

Analysis reads the original and writes behaviour specs. Build writes code from the specs only. Reason: the result is our own work and can
be published later, the specs double as documentation, and an independent parity test then checks both.
Cost: more writing, and questions go through a spec change.
