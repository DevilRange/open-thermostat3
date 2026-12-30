# 0008 Identical by default
Date: 2026-12-29. Byte for byte is the ideal, functionally the same is the requirement.

**Everything is recreated as in 3.0.0 unless one of these holds. Nobody departs from it on their own judgement.**
1. It is a confirmed bug (decision 0003).
2. It cannot be the same: missing licence, or it needs the vendor's servers. Then as close as possible.
3. It was decided otherwise on purpose (F01 to F13).
4. It was an oversight, decided by the procedure of decision 0010.

Bytes: same ESP-IDF, library versions, compiler and settings as the original; where a library function is not byte-identical, the reason is looked for.
Improvements are switchable and off by default, so that a fresh installation behaves like the original apart from fixed bugs.

## Departures that were looked at again
| Item | Now |
|---|---|
| Own upper limit of 80 °C for the flow setpoint (S2) | removed: as the original, the lowest of user maximum and the boiler's own limits |
| Update of the STM32 chip from the web page left out | built. Use it only on a test bench, because no copy of the chip's original software exists |
| DIYLESS account, app, remote access, telemetry | needs the vendor's servers (rule 2). The remote connection can also use a broker of the user's own; that is left out too (2026-12-30): the local MQTT with F09 does the same from inside the house, and from outside Home Assistant or a VPN does it without a second connection to protect and its memory. Left out |
| Wi-Fi set-up with Espressif's phone app | left out (2026-12-30): the set-up page and the thermostat's screen do the same, and it is not known whether it works in the original |
