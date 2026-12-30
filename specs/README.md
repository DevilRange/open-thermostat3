# Specs

| No. | Area | Target | Status |
|---|---|---|---|
| 01 | Heating control: PID, on/off, curve, limits, CH enable, sensor failure | P1 | ready for Build |
| 02 | STM32 link and OpenTherm traffic | P1 | reviewed, ready for Build |
| 03 | Settings, schedule, hold, HTTP/WebSocket API, MQTT | P2 | ready for Build |
| 04 | Hybrid algorithm | P1 | reviewed, ready for Build |
| 05 | System: hardware, tasks, boot, storage layout, sensors, display | P2/P3 | reviewed, ready for Build |

Layout of a spec: Purpose, Inputs and outputs, State, Behaviour, Timing, Constants, Test vectors, Differences between versions (if known),
Open questions.

**Evidence tags.** [E] executed in the emulator, [C] read in the machine code (with the address), [W] from the vendor's web page or a public source, [D] seen on a real
device, [?] assumption, repeated under "Open questions". Outside facts cite a source ID (V.., P..) from `docs/sources.md`; K numbers are user reports in
`docs/research/known-bugs.md`, B numbers confirmed bugs in `docs/original-bugs.md`, S1 to S6 the safety rules in `docs/architecture.md`.
