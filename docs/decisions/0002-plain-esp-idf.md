# 0002 Plain ESP-IDF, not ESPHome
Date: 2026-12-29. Status: accepted.

The original is a plain ESP-IDF 5.5 application. Task timing, storage and interfaces are easiest to match on the same base,
and with the same version (v5.5.5) and settings the library code can match closely too. The vendor's
ESPHome component for this board has no licence and includes code derived from a non-commercial licence, so it is reading material for
Analysis, not a base. The STM32 keeps its own firmware; the ESP32 image does not contain it.
