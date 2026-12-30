# 05a Hardware, start-up, tasks and network

Firmware 3.0.0 (stock image; addresses are for it). Evidence tags as in `specs/README.md`: [E] run in the emulator, [C] read in the machine code
with address, [W] vendor page or public source (IDs in `docs/sources.md`), [D] seen on a device, [?] assumption, repeated in section 11.
Sensors are 05b, the screen 05c, library versions and build options `docs/research/build-recipe.md`. The STM32 link and its update are spec 02.

## 1. Purpose

Everything around the control logic: which pin does what, how the chip is set up, in which order things start, which tasks run, what guards them,
how an update is confirmed or undone, how the unit gets a network, a name and the time, and the USB console.

## 2. Hardware as the firmware uses it

### 2.1 One board type
All pins are constants. Nothing in the image chooses between boards at build or run time; only the touch controller is detected (05c). [C]
The display is driven by the **RGB interface** of the LCD_CAM unit. The texts of IDF's i80 driver are in the image because LovyanGFX creates an i80
bus just to have IDF switch on the peripheral, and then programs the registers for RGB itself (0x42046388, the only caller of 0x420989a0). [C]

### 2.2 Pins

| GPIO | Use | Notes |
|---|---|---|
| 21, 4, 5, 45 | display PCLK, VSYNC, HSYNC, DE | [C] 0x420147d8, same as V07 |
| 6, 7, 15, 16, 8 | blue, low bit first | [C] |
| 0, 9, 14, 47, 48, 3 | green | [C] |
| 39, 40, 41, 42, 2 | red | [C] |
| 1 | display SPI chip select | driven high in `setup()` just before the UART is set up [C] 0x42010ad8; low during every panel command list (05e, section 4) |
| 12, 11 | display SPI clock and data during set-up, afterwards **UART1 TX (12) and RX (11)** to the STM32 | [C]; the display needs them again at every wake. **Nothing in the code orders the two uses** (05e section 3) |
| 43 | display reset, active low | low 2 ms, high, wait 120 ms [C] |
| 46 | backlight PWM, LEDC channel 7, 2000 Hz | [C] |
| 17, 18 | I2C port 0 SDA, SCL: AHT20 and touch | 400 kHz, glitch filter 7, internal pull-ups on [C] 0x420132e8 |
| 10 | touch interrupt; also selects the GT911 address during reset | [C] |
| 38 | touch reset | [C] |
| 13 | STM32 reset, open drain | [C], spec 02 |
| 44 | STM32 BOOT0 | [C], spec 02 |
| 19, 20 | USB console (USB Serial/JTAG) | [?] pins are fixed by the chip, not named in the code |

Pin 12 is the ESP's output to the STM32, 11 its input (spec 02 found the same).

### 2.3 Chip set-up

| Item | Value | Evidence |
|---|---|---|
| Flash | 8 MB, DIO, 80 MHz | [C] image header |
| PSRAM | octal, 80 MHz; code and constants are copied to it and run from there | [C] texts that exist only with these options, see build recipe |
| CPU clock | 240 MHz, minimum = maximum, so no frequency scaling | [C] 0x4200efcc |
| Light sleep | automatic when idle, unless the setting "sleep disable" is on; can be changed at run time | [C] 0x4200efcc |
| Locks against light sleep | `display` while the screen is on, `console-rx` for 60 s after each byte received on the console (05e, section 10), `stm32-tx` and `stm32-rx` around UART traffic | [C] |
| Pins kept in their state in light sleep | 1, 17, 18; also 11, 12 (UART set-up) and 43 (display task) | [C] 0x42010ad8 [E] 05e |
| Secure boot, flash encryption | off | [C] |
| Chip revision accepted | up to 0.99 | [C] image header |

**What identifies the parts:** nothing. There is no text or check naming the STM32 type, the ESP32 module, the PSRAM size or a board revision. The
free PSRAM is printed at run time, and the STM32 reports a CPU version, firmware version and board revision that are only logged. [C] These values
have to be read from the test unit (console log).

### 2.4 Partitions (8 MB) [C]

| Name | Offset | Size | Use |
|---|---|---|---|
| nvs | 0x9000 | 0x5000 | all stored data: namespaces `ot-thermostat`, `ot-hold`, `wifi-recover`, and IDF's own (Wi-Fi). Only 20 KB |
| otadata | 0xe000 | 0x2000 | which slot starts |
| app0 | 0x10000 | 0x3d0000 | slot 0 |
| app1 | 0x3e0000 | 0x3d0000 | slot 1 |
| nvs1 | 0x7b0000 | 0x40000 | **neither read nor erased**: its name occurs in none of the 15 published versions; in 3.0.0 the storage library only ever gets the name `nvs` (0x420a29dc), and erasing happens only in the program slots, `otadata` and inside the storage library's own area (0x4209c0d0). Ours keeps its extra settings here (F11) |
| coredump | 0x7f0000 | 0x10000 | crash dump |

Keep this table: units in the field have it, and an update cannot change it. The image must stay below 3,997,696 bytes (3.0.0: 2,353,248).

## 3. Start-up order [C] 0x42010fe0, 0x42010ad8

1. NVS is initialised; a short-lived task installs the GPIO interrupt service on core 1.
2. Console object; read the flag for a queued Wi-Fi reset; read the MAC address and build the device ID (last three bytes, lower-case hex).
3. **Display task** starts and works in parallel: panel, touch, user interface.
4. Log line with version and build time; settings loaded (with migrations, spec 03); time zone and SNTP configured.
5. Task watchdog set to 30 s, both idle tasks watched, panic on expiry; the main task subscribes.
6. Update bookkeeping: if this is the first start of a new image, the "update in progress" mark is cleared. If the mark is still there although the old image
   runs, the update is tried **once** more; if the mark says it failed already, it is removed.
7. **OpenTherm init task** starts on core 1; it creates the permanent `OT` task.
8. Home Assistant topics, Wi-Fi, web server.
9. Unless an update is being retried: MQTT clients, `ha-mqtt` and `Telemetry` tasks.
10. Schedule, GPIO 1 high, UART link, power configuration, hold (boost, away).
11. Wait for the OpenTherm and display tasks to report ready, polling every 10 ms **without a limit**. Then the main loop starts.

OpenTherm does not wait for the network. K53 asks for OpenTherm traffic within about 1.5 s after power-up; the emulator only knows the fixed waits (500 ms, 05e), so this must be
measured on hardware. [?]

The original also compares a per-unit block in the image with the MAC address and, if they differ, calls a sleep function with 600 s (0x42022400). This ties an
image to one unit. **We do not recreate it.**

## 4. Tasks [C]

Stack in bytes. Core "any" = not pinned. Priority: higher number wins.

| Name | Prio | Stack | Core | Period | Purpose |
|---|---|---|---|---|---|
| `main` | 1 | 4608 | 0 | about 50 to 70 ms per pass | main loop, section 5 |
| `Display Setup` | 20 | 8192 | any | once | panel, touch, UI |
| `OT Init` | 22 | 6144 | 1 | once | creates `OT` |
| `OT` | 3 | 3072 | 1 | spec 02 | OpenTherm and control pass |
| `gpio-isr-init` | 24 | 3072 | 1 | once | interrupt service on core 1 |
| `ha-mqtt` | 1 | 5248 | any | 250 ms | local MQTT and Home Assistant |
| `Telemetry` | 1 | 4096 | any | 250 ms, first after 1 s | vendor cloud |
| `OTA` | 5 | 8192 | | on demand | update by download |
| `jwt_refresh` | 1 | 6144 | | on demand | vendor account token |
| weather, named after the service | 1 | 4096 | | on demand | one request (05b) |
| `mi-ble-conn` | 1 | 3072 | 0 | | connected mode for stock Xiaomi thermometers (05b) |
| `dns-captive` | 2 | 3072 | | set-up mode | answers all DNS questions |
| web server | 5 | 6144 | any | | port 80 |
| `mqtt_task` | library | library | | | esp-mqtt, up to two |
| `nimble_host` | 21 | 4096 | 0 | | Bluetooth host |
| `esp_timer`, `sys_evt`, `tiT` | 22, 20, 18 | 2560, 2512, 3072 | 0, 0, any | | IDF |

`ha-mqtt` and `Telemetry` are watched by the task watchdog and end themselves when an update starts.

Web server settings: 7 sockets, oldest connection dropped when full, 72 URI handlers, 8 response headers, 5 s send and receive timeout, headers up to 2048 bytes, URI up
to 512. [C] 0x4203bd44

## 5. Main loop [C] 0x4200f098

One pass, in this order: loop statistics; confirmation of an update (section 7); time; STM32 link housekeeping; watchdog reset; restart requested by the web page; start of an
update; Wi-Fi; web; console; **apply changed settings**; hold; schedule; save settings; display. Then a pause of 1 ms, or 20 ms when neither the link nor the
display has work. `main` adds 50 ms between passes.

- A pass longer than 150 ms is logged; minimum, maximum and mean are kept for 5 s windows.
- During an update the watchdog is reset only when the progress changes, so a stuck download restarts the unit after 30 s.
- Status messages to browsers are sent in this loop. Ours: in the task of the web server, `docs/design-decisions.md` no. 51.

## 6. Watchdogs and crashes

- Task watchdog 30 s with panic, idle tasks of both cores included [C] (data at 0x3fc9dca4). Before `app_main` it is 5 s without the idle tasks.
- After a panic: registers are printed, a core dump (ELF) is written to its partition, the unit restarts. [C] No code was found that reads the dump back or
  sends it anywhere. [?]
- The bootloader has assertions on and prints nothing. [C]
- The Bluetooth part has its own guard: a connected read that has not ended after 68 s resets the BLE stack; if it still hangs after 68 s more, the unit. Refused connections do not count (05b, 7.5).

## 7. Updates and rollback [C]

- Two slots. A new image is written to the other slot and marked "new"; the bootloader turns this into "to be verified" at the first start. If the unit restarts before
  the app confirms, the bootloader marks the image as aborted and starts the old one.
- Rollback is **on in both** the app (0x4209b700, 0x4209b9f8) and the bootloader that the vendor's web flasher installs (0x403ccbe0 there). Its version is
  IDF 5.5.5, built 2026-08-23.
- The app confirms once, **60 s after start**, whatever the state of heating, Wi-Fi or sensors (0x4200f098). Consequence: a power cut or restart within the first minute after an
  update goes back to the old version. No new update can begin before the confirmation.
- An update never replaces the bootloader. Older units may have a different one, with unknown rollback support. [?] Read it from the backup of the test unit.
- No anti-rollback: older versions can be installed.

## 8. Network

### 8.1 Station
- With stored credentials the unit starts as station; otherwise in set-up mode. [C] 0x42033e78
- After a disconnect it reconnects at once; each failed attempt gives another "disconnected" event and with it the next attempt, without end (0x420342f0). It does not fall back to set-up mode by itself. [E]
- The retry every 30 s in 0x42033bdc never runs: its conditions exclude each other. If the driver refuses an attempt, there is no event and no further attempt until a restart (B151) [E `netfaults.py retry`]. Ours: `docs/design-decisions.md` no. 50.
- With each loss of the connection the web server is stopped, with each return it is started and all 57 routes are made anew; 2,988 bytes in 164 blocks are lost each time (B150) [E `netfaults.py routes`]. Ours: routes are made once.
- Power save "minimum modem", set before the start [E, 05e section 8]. Buffers: see build recipe. [E]
- A Wi-Fi reset from console or screen only stores a flag (`rstPending`, namespace `wifi-recover`) and restarts; the credentials are erased at the next start. [C] 0x42034014
- Network names are cut to 31 characters and passwords to 63 (0x42033d14). [C]

### 8.2 Set-up mode [C] 0x42034cf4
Open access point named like the host name, address 192.168.4.1. IDF's provisioning manager (SoftAP, no security layer) runs together with a small web server and a DNS server that
answers every question with the unit's address, so phones open the page by themselves.

| Route | Method | Answer |
|---|---|---|
| `/` | GET | set-up page |
| `/api/scan` | GET | up to 20 networks: `ssid`, `rssi`, `auth`; 503 and an empty list if the scan failed |
| `/api/configure` | POST | body under 256 bytes with `ssid` and `password`; `success`, or `error` = `body too large`, `empty body`, `missing ssid` |
| `/api/status` | GET | connecting, connected with address, or failed ("Incorrect password", "Network not found"); host name with `.local` |
| `/api/done` | POST | page has shown the result, portal may close |
| `/generate_204`, `/connecttest.txt`, `/hotspot-detect.html`, `/*` | GET | 302 to `http://192.168.4.1/`; after success 503 with `Retry-After: 10` |

The portal stays up to 20 s after connecting, or until `/api/done`.

After a failed attempt the original takes no new data (`{"success":false,"error":"ESP_FAIL"}`), and the wrong ones are stored already: the next start is as a station, without the set-up network. The first failure is always reported as "Incorrect password", later ones with the reason of the failure before
(B149) [E `netfaults.py portal`]. Ours: any number of tries, data kept only after a success, the true reason (`docs/design-decisions.md` no. 49).

### 8.3 Names [C] 0x42013608
Host name `diyless-thermostat-<id>`; mDNS instance `DIYless Thermostat <id>`; service `_http._tcp`, port 80, TXT `mac=` with the MAC in upper case with colons. Home
Assistant and phones may rely on these, so a compatible mode needs them.

## 9. Time [C] 0x4202cccc to 0x4202d04f

- Time zone default `CET-1CEST,M3.5.0,M10.5.0/3`. Three server settings; an empty one is replaced by `pool.ntp.org`, `time.nist.gov`, `time.google.com`.
- Applied at start and when settings change; SNTP is restarted only if something is different.
- Time counts as known once the year is 2017 or later. There is no battery clock: after a power cut the schedule has no time until SNTP answers.

## 10. USB console [C] 0x42027770 to 0x42029ad7

One line per command, ended by CR or LF, with echo and backspace. A line over 199 characters is dropped with an error.

- **A line is split at blanks into at most 10 words; quotes have no meaning** (0x420287bc). So a name, password or value with a blank cannot be typed: `6 my secret` and `prefs set mqttUser "John Doe"` only print the usage text [E].
- A log line that appears while someone types is followed by the typed text once more (0x42027790, 0x420288a0) [C].
- Every received byte keeps the unit out of light sleep for the next 60 s [E]. Without this the USB console would break off with a dark screen.

| Command | Short | Effect |
|---|---|---|
| `help` | | list (does not mention `algo`) |
| `reboot` | `3` | restart |
| `mac` | `l` | MAC and storage statistics |
| `ip` | | address |
| `wifi scan`, `wifi reset`, `wifi set <ssid> <password>`, `wifi <ssid> <password>` | `j`; `2` = reset | with two words after `wifi` they are network and password (0x42027938). So **`wifi set MyNet` stores the network "set" with the password "MyNet"** and restarts [E]; an open network cannot be set here. **Ours (B143):** three words that begin with `wifi set`, `wifi scan` or `wifi reset` print the usage text and store nothing |
| `prefs show`, `prefs reset`, `prefs set <key> <value>` | `4`; `8` = reset | settings by key |
| `mqtt <ip> <user> <password>` | `7` ip, `5` user, `6` password | |
| `ble scan`, `ble debug` | `1` = scan, `k` = debug | |
| `otgw enable` or `disable` | `d` | OpenTherm log in OTGW format; also `true`/`1`, `false`/`0` |
| `ch mode`, `setpoint`, `limit`, `min` | `9`, `b`, `e`, `h` | `setpoint` only in manual mode |
| `roomtemp filter <x>` | `i` | above 0, up to 1 |
| `interror <x>` | `c` | integral, 0 to 80 |
| `sleep` with `on`, `off`, `enable`, `disable` | | light sleep; switched at once, and **all** changed settings are saved at once instead of after 5 s (0x420282ec) [E] |
| `algo` with `cap`, `kpi`, `calibrate`, `cancel`, `reset`, `legionella`, or nothing for the state | | Hybrid, spec 04 |

The console gives full access without a password to anyone at the USB port. Ours: `prefs show` prints no secrets.

## 11. Defects in the original, and what we should do

| No. | Finding | Verdict | Do |
|---|---|---|---|
| 1 | **Counter wrap after 49.7 days.** Most timers use a wrap-safe helper (0x420131f4), but some compare "deadline < now" directly. Two matter: the pause timer of the OpenTherm link (0x4202a65c) can stay in "pause" for the next 49.7 days, so **no OpenTherm requests** until a restart; the AHT20 timer can freeze the room temperature (05b). Rare: only if the deadline lies just before the wrap and no pass happens in between | **Proven** [E] | one wrap-safe timer type everywhere; test at the wrap. Details: spec 02 D1, spec 01 H20. It is not K61, where a restart did not help |
| 2 | The same direct comparison in the light-sleep lock (0x42029f54), console, statistics and the 60 s confirmation | Explained, harmless | as 1 |
| 3 | K43: an update is undone at the next restart | **Refuted** for 3.0.0 once it has run for 60 s [C] | copy: confirm after 60 s |
| 4 | Network name chosen on the **screen** is cut to 19 characters (0x42015554), so a longer name can never connect that way. The web set-up is not affected | **Explained** [C] | allow 32 characters |
| 5 | Secrets and the log | - | ours never logs a password, a key or a token |
| 6 | Names of exactly 32 characters are cut to 31 (0x42033d14) | **Explained** [C] | allow 32: buffer of 33 bytes |
| 7 | Start waits without limit for the display and OpenTherm tasks. A display that never gets ready stops the main loop; the watchdog then restarts the unit for ever, without heating | **Proven** for settings that cannot be opened [E]; **refuted** for a panel or touch that cannot be started: the loop runs [E] | details: 05e, section 3.1; B144 |
| 8 | K45: Wi-Fi lost after days until a restart | **Explained in part**: two ways lead there. An attempt refused by the driver is never repeated (B151) [E]; dozens of losses use up the memory (B150) [E, the end calculated]. Whether the reported cases were one of them is unknown | not copied: `docs/design-decisions.md` no. 50 |
| 9 | K105: clock not set because of a misspelled server | **Refuted** for one bad entry (others are used); true only if all three are wrong [C] | copy |
| 10 | Set-up mode is a network without a password | as designed [C] | copy: as designed |

## 12. Constants
Watchdog 30 s; update confirmation 60 s; loop pause 1/20 ms plus 50 ms; slow pass 150 ms; reconnect 30 s; portal 20 s; `Retry-After` 10 s; UART 200000 baud; I2C 400 kHz; backlight 2000 Hz.

## 13. Test vectors
None for this part. The wrap of the OpenTherm timer is in `vectors/02-wrap.json`.

## 14. Differences between versions
Up to 2.2.4.alpha the firmware used the Arduino core on IDF 5.1; from 2.2.4.alpha2 (2026-05-02) plain ESP-IDF 5.5. 

## 15. Open questions
1. [?] STM32 type, ESP32 module, PSRAM size, board revision: read the console log of the test unit.
2. [?] Bootloader version in the test unit: compare the backup's first 32 KB with the vendor's file.
3. [?] Time from power-up to the first OpenTherm request (K53). The fixed waits alone are 500 ms (05e, section 3).
4. Answered 2026-12-30: no published version contains the name `nvs1`; it is free for us, and going back to the original stays possible.
5. Answered: the console is the chip's USB Serial/JTAG unit, no UART [C: `/dev/usbserjtag` at 0x3c14529f, UART console number -1].
6. Answered: minimum modem sleep, 05e section 8.
7. [?] Whether anything reads the core dump, and whether `prefs show` hides passwords.
8. [?] Point 7 of section 11: what a dead display does in practice.
