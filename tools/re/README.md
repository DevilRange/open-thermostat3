# Tools for comparing with the original firmware
They run the original firmware 3.0.0 in an emulator on a PC and record how it behaves: the numbers in `specs/vectors/` come from there. Each file says at its top what it does.
Neither building nor `tools/check/check.sh` needs anything from this folder.

**The original firmware is not included.** It belongs to its maker. Whoever wants to run these tools reads it from their own thermostat and puts it at `reference/firmware/3.0.0-stock.bin`; that folder is never committed.
`setup.sh` fetches only free tools (Java, Ghidra, capstone, esptool), no firmware.
