# F15 What the second chip (STM32) runs
Source: the owner (2026-12-30): show which program the other chip runs. Facts: `specs/02-stm32-and-opentherm.md`.

## What the chip says about itself
- The STM32 answers a status request (ID 1) with ID 2: CPU version, program version, board revision, running time. The original asks once after its start and ignores the answer.
- Ours shows the answer on System, in the card of the boiler link: "Co-processor reports", with program version and board revision. Without an answer: "No answer".
- The names come from the maker's open component. Nobody has shown that they are right, so the page says "reports".
- An answer that does not have exactly 7 bytes is ignored.
- **Asked once after every start of the STM32's program**: after our start, after an update, after a pulse (F13). Not again and again: the program of the chip is not published, so nobody can say what the request does to a word that is on the line at that moment.
- If the question cannot be sent, it is sent in the next pass. If more than one answer comes, the last one is shown.
- Nothing is decided with these values. The answer is as old as the question, so a restart of the chip on its own is not seen.
- **The running time is not on the page.** Its unit is told nowhere, it would have to be counted on from the answer, and it could not show what a user would look for, a restart of the chip on its own. If it is in milliseconds, its 32 bits begin anew after 49.7 days. JSON has the number as the chip told it, for the check below.
- Page: switch `showChip` in `fixes.js`. JSON: `chipProgram`, `chipBoard`, `chipCpu`, `chipUptimeRaw` in `/system-status` and `/system-data`, `null` without an answer.
- **To try on a real device:** let the STM32 run for an hour or more after a power cut, then restart only the ESP32, with "Restart" on the page: the STM32 runs on. `chipUptimeRaw` in `/system-status` then tells the unit: about 3,600,000 for an hour in milliseconds, about 3,600 in seconds. A look right after a power cut proves nothing, because every unit begins near 0.
- **Size (compiler, not a device):** 624 bytes of program, 16 of internal memory, 16 of PSRAM (`house`, main 91b9e4b9 against 37f9e5e1).
