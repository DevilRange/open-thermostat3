# Resource budget: does it fit on the chip?
Requested on 2026-12-29: "take everything into account, maybe it's too much for the chip".

**Rule:** the original runs on this board, so its use of the chip is the measure. Our firmware with all features on must need **no more than the original** in any row below, or
the excess is explained, with a measurement. Every new feature (F01, F02, ...) gets a line in the second table **before** it is built.

| Resource | Limit | How it is measured | When |
|---|---|---|---|
| Program size | partition 3,997,696 bytes, original 2,353,248 (59 %); at least 15 % left free for later updates | size report of every build | every gate of `firmware/` |
| Internal RAM, fixed | not above the original's | `idf.py size`, compared with the original's segments | every gate |
| Internal RAM, free while running, and largest free block | **free at least 152 KB, lowest at least 95 KB, largest block at least 64 KB** (original on a real unit, below) | the page's System values; ours on the bench | M4 |
| PSRAM | the original's buffers, no more. One exception: 3.8 MB for the file of a firmware update (F08), reserved once at the start in memory that is otherwise unused; it is made smaller if the program or the fitted chip leaves less (F08, section 13). A second one: 16,384 instead of 6,144 bytes for receiving by TLS, about 10 KB while MQTT over TLS is connected (decision 67) | list of all buffers | every review |
| Stack of every task | at least 25 % unused in the worst case | high-water marks after a full run | emulator, bench |
| Processor time | screen drawing, touch and OpenTherm timing as the original with everything on | load per task, longest delay of the OpenTherm cycle | emulator (rough), bench |
| I2C bus (sensor and touch) | below 1 % for the sensor, no transfer above 1 ms | calculation, trace, bench | per feature |
| Flash wear | no more writes per day than the original | count in the simulated house | every part 2 |
| Radio | Wi-Fi and Bluetooth settings as the original | trace comparison | per feature |
| Network traffic | MQTT messages per minute as the original, plus the new values | count | per feature |

## The original's figures (3.0.0), the budget for ours
From the image: segments of the header, end of the zeroed memory from the start code (0x40374444), partition table; buffers and stacks from specs 05a, 05c, 05e.

| Resource | Original |
|---|---|
| Program | 2,353,248 bytes of a slot of 3,997,696 (59 %): code 1,269,604, constants 954,728 |
| Code in internal RAM | 104,236 bytes |
| Fixed data in internal RAM | 50,224 bytes: 24,400 with a start value, 25,824 zeroed |
| Stacks of the application's tasks that always run | 13 KB: `main` 4,608, `OT` 3,072, `ha-mqtt` 5,248; `Telemetry` (4,096) is left out in ours |
| Stacks of the libraries' tasks | about 18 KB known: web server 6,144, `nimble_host` 4,096, `esp_timer` 2,560, `sys_evt` 2,512, `tiT` 3,072; Wi-Fi, `mqtt_task` and the idle tasks come on top |
| Stacks only for a time | `Display Setup` 8,192, `OT Init` 6,144, `gpio-isr-init` 3,072, `OTA` 8,192 (ours 12,288 for a file, else 6,144), weather 4,096, `mi-ble-conn` 3,072, `dns-captive` 3,072 |
| Buffers, internal | drawing buffer 28,800, line table 1,920, DMA list 1,380, UART 256 + 256 (2,048 while the STM32 is updated), queue of `OT` 600 |
| Buffers, PSRAM | picture 460,800; LVGL's objects; code and constants, which run from there (2.2 MB) |

**`main` has 6,656 bytes in ours, 2,048 more (wanted difference, 2026-12-30).** With a finger that opens every page of the whole unit it uses 4,628 (E, 5.5.7, b1ec2ac8, one run), so 2,028 are left (30 %; the rule is 25 %). They are reached while LVGL draws a page:
of ours only about 500 bytes are in it, 320 of them `Application::pass()`, so there is nothing to gain. The console needs less: at most 3,792 (`algo kpi`), `ble debug` 3,568 without a thermometer in its list (E, every command that shows something once, its text read back). This stack comes from the heap, not from the fixed data.
**Everything for the version after 1.0.0 joined** (6b19674b, 2026-12-31, E, one run, burner protection on, a finger on every page, a broker that sends commands, a browser): 1,872 of 6,656 never used (28.1 %), the smallest share of all 16 tasks. Image `house` (M): program 2,331,008 bytes (limit 3,398,041), code in internal memory 104,960 (106,000), fixed data 48,996 (50,224), reserved 8,536, fixed data in PSRAM 4,254,456.
**With restarts of the second chip (F13)** (E, 5.5.7, the same run): with one in every 20th pass of the main loop, 166 in all, 1,824 bytes of `main` were never used (27.4 %); with one in every 4th pass, 826 in all, 2,028 (30.5 %). The difference is the spread between two runs, so the restart is not what goes deepest. After 200 restarts the free internal memory is the same to the byte as after the 10th (199,760). Image `house` (M): program 2,331,728 bytes, code in internal memory 104,960, fixed data 49,012, reserved 8,536.

**When comparing:** the original takes stacks, queues and locks from the heap when it starts, ours are fixed at build time (coding standard). So our fixed data may be larger by exactly these, and the free memory while running decides.
`firmware/build.sh` prints both parts separately and fails above the limits.

## The whole image
Everything built so far in one program (2026-12-30): Wi-Fi with portal, web server, Bluetooth, MQTT, console, pages of the screen. **Missing:** weather, the update (F08), the page of the schedule on the screen (connected after this image: 5,700 bytes more of PSRAM, calculated), and whatever a new list of the original's features may still show.
How each figure is known: **M** measured in the emulator, **C** calculated, **R** read from the test unit, **I** from the image or its link map. "Gap" = not known yet. The sections below about parts of the program say nothing about the whole.

Ours: 5.5.5 = build/whole d537b1b; 5.5.7 = build/house-whole 74e8869, the version for the test unit (`house`). Both have the original's options for NimBLE, TLS, modem sleep and PSRAM.

| Internal memory, bytes | Original 3.0.0 | Ours, ESP-IDF 5.5.5 | Ours, ESP-IDF 5.5.7 | Limit |
|---|---|---|---|---|
| Code | 104,236 I | 103,680 I | 104,448 I, 212 over: **approved** | 104,236; `house` with heap guarding 106,000 |
| Fixed data without reserved stacks | 50,224 I | 52,888 I, **RED: 2,664 over** | 52,992 I, **RED: 2,768 over** | 50,224 |
| Reserved stacks and queues | in the heap | 8,528 I | 8,528 I | none |
| Heap at the start, before anything is taken, fit for DMA | 315,908 C | 305,484 C | 304,612 C | none |

- **Code of `house`:** up to 106,000 bytes (2026-12-30, instead of 105,236 before), only for this build, with HEAP_POISONING_LIGHT, and only if the measured image is at or above the original in free, lowest and largest block. Reason: the original's 104,236 contain that option, about 900 bytes of code (C); the figures of ours in this table do not yet. ESP-IDF 5.5.7 itself puts about 1,000 bytes more there than 5.5.5, more than half of it in the Bluetooth library. The free memory below was measured with it (that image had 256 bytes less code there).
- **What lies there because of our own calls** (from the map and a call graph of the finished `compare` 164818db, 5.5.5, 2026-12-30: 104,163 bytes used; the segment grows in steps of 256, so it ends at 104,192, and the next step, 104,448, is over the limit). No function of ours is there. Behind our calls: UART driver 3,337, nearly all of it ESP-IDF's ring buffer (only an option moves it); MQTT client 614 (inside the client); i80 interrupt of esp_lcd 406 (the graphics library makes this bus on purpose); GPIO interrupt service 245 (wanted by the specs); `nimble_port_run` 70. The only one that could go: `exchange()` on an `std::atomic<bool>`, replaced by `board::take()`; `tools/check/rules.py` refuses it now. That gave 184 bytes: the joined tenth (`compare` of 4a338e68) uses 103,979, so 213 are free before the next step (I). With the eleventh and F05 (`compare` of d0836f0c, 5.5.5) it is the same number (I). Before new code calls a function of ESP-IDF for the first time: look whether the map has it, and where.
- **Fixed data** stays red until the four web buffers are moved and the whole image is measured with 5.5.7 and heap guarding. About 49,950 are expected (C).

**The row is closed (lead, 2026-12-30): ours is above the original in all three figures, worst against worst of three runs per side.** Measured (M) in the emulator **without radio**, both whole images with the vendor's boot loader, 50 s after the start.
Ours = `house` of b1ec2ac8, ESP-IDF 5.5.7: with heap guarding, F08, weather, Bluetooth and the screen's schedule page; code 104,960 of 106,000, fixed data 49,564 of 50,224. Bytes of internal memory:

| Worst of three runs | Original 3.0.0 | Ours | Ours better by |
|---|---|---|---|
| Empty settings: free = lowest | 199,928 | 208,808 | 8,880 |
| Empty settings: largest block | 155,648 | 163,840 | 8,192 |
| Stored network: free = lowest | 206,044 | 214,296 | 8,252 |
| Stored network: largest block | 163,840 | 172,032 | 8,192 |

- **Open: one run below the limit** (M, 2026-12-30, 14:48, `house` of main b3e72f20 with our boot loader, computer with a load of about 30). Stored network, lowest value of three runs: 209,820, 209,388 and **205,888**, that is 156 below the original's 206,044.
  Free (214,712) and largest block (163,840, exactly the limit) were not below it. b1ec2ac8 of the table, measured once more, had 208,916 instead of 214,296. So the lowest value differs from run to run. Probable reason (not traced in the low run): the web server takes its stack of 6,144 bytes while a task of the start still has its own.
  With the emulator's instruction clock (`-icount shift=2`), worst of five runs of ours each, free / lowest / largest block: empty settings 209,168 / 204,172 / 163,840, stored network 214,648 / 209,272 / 163,840, all within the limits. Four of the five agree within 100 bytes; the fifth, with a stored network, was better (lowest 212,840, block 172,032). Before a release it is measured that way against the limits of the table;
  **it therefore does not show the low run above.** The original with the same clock: 200,052 / 197,204 / 147,456 and 206,044 / 197,452 / 155,648, but only ONE run each, because the emulator itself ended in 8 of 10 runs. Too few to set new limits; they are unchanged.
- **It opens again** if the final image, with F05 and the reduced start (decision 68), lies below the original in one of the three. That image is measured once more the same way before the chip expert gets it. Beside it runs the whole F11 comparison on the same image (docs/features/F11-moving-in-and-back.md).
- **Not in it, on both sides:** the running radio, live connections, TLS, an open page. The original under the same load is compared on the unit (bench test B40, early on the first day).
- Free PSRAM: ours 1,325,168, original 5,475,220; the difference is the buffer of 3.8 MB for an update.

The older figures below are of images without heap guarding or without parts of the program; they explain where the bytes go and no longer decide anything.

**Original and ours in the same emulator, same conditions** (M; ours = `compare` of d537b1b, ESP-IDF 5.5.5): empty settings, no network, no sensors, first page, 50 s after the start. Bytes of internal memory.

| | Original 3.0.0 | Ours | Ours better by | With what is still to come in ours, C |
|---|---|---|---|---|
| Free | 199,892 | 213,964 | 14,072 | about 6,700 |
| Lowest since the start | 199,824 | 209,108 | 9,284 | about 1,900 |
| Largest block | 147,456 | 163,840 | 16,384 | gap |
| The part fit for DMA: free / lowest / largest | 192,216 / 192,148 / 147,456 | 206,264 / 201,408 / 163,840 | 14,048 / 9,260 / 16,384 | |

- **Rule:** better by 10 KB or more in all three, and the row "fixed data" is replaced by fixed data + stacks + heap in use; otherwise the first four web buffers (3,040 bytes) move to PSRAM. The lowest value misses it.
- **Still to come in ours (C):** ESP-IDF 5.5.7 872 bytes, a stack of 6,656 for `main` 2,048, 8 blocks for NimBLE's events 288, HEAP_POISONING_LIGHT as in the original (decided 2026-12-30) 6,840 for the guard bytes of 287 blocks and about 900 of code; the other way 3,040 for the four web buffers. **The measured column is therefore too good for ours:** without this option it is not the same program as the original. Stacks of the start from the heap: gap. An update (stack 8,192) comes on top in both, and so do weather requests: about 3.5 KB of heap for seconds (C), ours with its stack in PSRAM.
- **Where the advantage comes from:** about 6,840 bytes are the original's guard bytes around every block (HEAP_POISONING_LIGHT, still off in the measured image), 4,096 the stack of its cloud task `Telemetry`.
- **Not in it, in both:** Bluetooth controller and NimBLE (their start is answered with "failed"), the start of the Wi-Fi driver. The emulator has no radio. At the first line of `app_main` ours has 8,740 bytes less free, 8,528 of them its reserved stacks.

| Free internal memory, KiB, everything running | Original, real unit | Ours 5.5.5, emulator | Ours 5.5.7, emulator | Ours 5.5.7 on the unit, C, still too good | At least |
|---|---|---|---|---|---|
| **Free** | **152 R** | 187 M | 185 M | 180 | 152 |
| **Lowest since the start** | **95 R** | 179 M | 178 M | 173 | 95 |
| **Largest free block** | **about 64 C** from 58 % fragmentation R (the page counts 100 - 100 x largest / free) | 144 M | 136 M | gap | 64 |

- **Fit for DMA** at the end of the run with 5.5.5 (M, bytes): free 184,728, lowest 176,104, largest block 151,200. The heap has no other piece above 32,024.
- **From the emulator to the unit, bytes (C):** + 57,600 buffers and + 4,096 stack of the emulated network card; + 2,048 stack of the serial line that stands for the radio; - 32,696 more code and data in internal memory (5.5.5: 32,560); - 27,200 for 17 fixed Wi-Fi buffers; - 9,064 for the Bluetooth controller. Together - 5,216.
- **Why still too good:** objects and task of the Wi-Fi driver, other buffers of the controller and a Wi-Fi search are gaps. TLS is not in the run. Measured on its own in the emulator (M, without Bluetooth, all of the cryptography in software): 15.4 KB more internal while connected, 25.6 KB at the lowest point of the handshake, 7.3 and 12.3 KB in PSRAM with a receive buffer of 6,144. With it about 165 KiB free and 148 lowest (C).
- **Still to come on top:** a weather request, about 3.5 KB of heap (C) for seconds every 10 minutes, its stack of 6,144 in PSRAM; the task of the update. Its stack is 12,288 while a file is received (a sector of the file lies on it), taken from the heap only for that time and refused with a clear message before the first byte if it does not fit; 6,144 while it only looks for an older version or waits for the trial of a new one (to be measured, at least 20 % left, else 8,192). The original's `OTA` has 8,192. Never together with a weather request, because none is started during an update.

**The standard run** (M; `tests/device/bluetooth_in_emulator.py FOLDER whole`; one run each): played boiler, one played thermometer, 100 Bluetooth packets a second of other devices. The unit's own figures (`/system-status`), KiB, the least within each part. A Wi-Fi search cannot be played.

| Part | 5.5.5: free / block / lowest | 5.5.7: free / block / lowest |
|---|---|---|
| After the start | 199 / 156 / 195 | 198 / 156 / 193 |
| MQTT connected, 72 entities announced (52,411 bytes) | 187 / 144 / 181 | 186 / 144 / 180 |
| All web pages loaded | 187 / 144 / 180 | 186 / 144 / 178 |
| 6 live pages for 20 s | 187 / 144 / 179 | 185 / 144 / 178 |
| A page saved | 187 / 144 / 179 | 185 / 144 / 178 |
| MQTT broken off and connected again, with all announcements | 187 / 144 / 179 | 185 / 136 / 178 |
| Afterwards, live pages closed | 187 / 144 / 179 | 185 / 136 / 178 |

**Stacks** (M, the same run with 5.5.7), all internal. At least 25 % of each has to stay unused.

| Task | Original | Ours | Never used |
|---|---|---|---|
| `main` | 4,608 I | 4,608 | 912, 20 %, before the pages of the screen: **RED**. Now 6,656: 2,028, 30 %, with every page of the screen; 2,864, 43 %, with the deepest console command |
| `ha-mqtt` | 5,248 I | 5,248 | 3,048, 58 % |
| `OT` | 3,072 I | 3,072 | 1,620, 53 % |
| `httpd` (web server) | 6,144 I | 6,144 | 3,732, 61 % |
| `mqtt_task`, only with a broker | gap | 6,144 | 4,668, 76 % |
| `nimble_host` | 4,096 I | 4,096 | 2,480, 61 % |
| `mdns` | gap | 4,096 | 1,764, 43 % |
| `tiT` (TCP/IP) | 3,072 I | 3,072 | 1,640, 53 %; 880, 29 %, while it stores a new address (M, 5.5.7, `dhcp_check.py`): whoever adds work to this task measures again |
| `esp_timer` | 2,560 I | 2,560 | 1,688, 66 % |
| `sys_evt` | 2,512 I | 2,512 | 1,348, 54 % |
| `IDLE0`, `IDLE1` | gap | 1,536 each | 756 and 760, 49 % |
| `ipc0`, `ipc1` | gap | 1,280 each | 576 and 468, 45 and 37 % |
| Bluetooth controller | gap | 4,096 C | gap, not in the emulator |
| Wi-Fi | gap | gap, set inside Espressif's library | gap, not in the emulator |

**`main` was too short.** With a finger that opens every page of the screen after the standard run (M, 5.5.5, one run) it uses 4,560 bytes. Of 5,632 set for that run 1,072 were never used, 19 %: **RED**. Of the original's 4,608 only 48 would be left. 25 % needed 6,080, so it got 6,144; the whole unit left 24.7 % of that, so it has 6,656 now (above). All sizes here are the whole stack; ESP-IDF adds 512 to its option, which says 6,144.
With 5.5.5 every other task has as much left as with 5.5.7 or up to 9 points less (`ipc1` 352, 28 %, is the smallest). The console was measured on its own (above). Only during the start, in both: `Display Setup` 8,192, `OT Init` 6,144, `gpio-isr-init` 3,072. `Telemetry` (4,096) of the original is left out in ours.

**Burner protection (F05) takes no more stack than the spread between two runs** (M, emulator, 5.5.5, d0836f0c, 240 s, one run each, broker connected with messages both ways, nobody at the screen). Never used, with a pause running / with the protection off: `main` 2,520 / 2,472 (38 / 37 %), `OT` 1,556 / 1,572 (51 %), `ha-mqtt` 3,012 / 3,012 (57 %), `mqtt_task` 4,540 / 4,552, `httpd` 4,828 / 4,796.

**With a finger during a pause** (M, emulator, 5.5.5, `build/f05-device`, two runs with the same 2,044 for `main`, 2026-12-30, broker connected): a pause runs, the finger opens every page of the screen and goes back to the heating page. Never used: `main` 2,044 of 6,656 (30.7 %; at least 1,664 are asked for), `OT` 1,612 (52 %), `ha-mqtt` 3,036, `mqtt_task` 4,552, `httpd` 4,796, `tiT` 844 (27.5 %), `ipc1` 328 (25.6 %, the smallest share). Before, on d0836f0c, it was `main` 1,752 (26.3 %), with an error in the place of the pause. The difference: the `screen::View` of `Application::pass()` lies in PSRAM now (`reserved::shown_view()`), and what makes it has left the stack before LVGL draws. The frame of `pass()` in the image: 480 bytes, before 624.

**Console output holds a task for at most 50 ms (read in ESP-IDF 5.5.7, not measured).** With a cable at the USB port and nobody reading, a log line or a console answer waits until 50 ms after the last character that got through, once for the whole text; the rest is dropped until the computer reads again. Without a computer at the cable it does not wait.
Place: `esp_driver_usb_serial_jtag/src/usb_serial_jtag_vfs.c`, `usb_serial_jtag_tx_char_no_driver()` and `usb_serial_jtag_write()`, with one lock for all writers. The file is identical in 5.5.5 and the console option is the original's, so the limit is the same there.

## First estimate for ours (2026-12-29)
Compiled for the ESP32-S3 with `-Os`, object files added up, not linked. Bytes.

| Part | Ours now | Original | Expected at the end |
|---|---|---|---|
| Control, link, Hybrid, settings, MQTT, sensors (`core/`, partly still on branches) | 95,000 | | about 110,000 |
| Screen code | 10,100 (4 of 10 pages) | 27,068 | about 25,000 |
| Pictures and large digits | 341,433 | about 342,000 | the same |
| Other fonts (LVGL's own, same set) | not measured | about 237,000 | the same |
| Web page, packed | 109,750 (all pages, with F06, F07 and F08) | 70,676 | about 115,000 |
| Drivers, web server, storage, tasks | not written | part of the vendor's 237,000 to 260,000 of own code | a guess: 60,000 to 100,000 |
| Libraries | the same as the original's | about 1,000,000 of code | the same, without the vendor's cloud |

**Result:** about 2.3 to 2.4 MB, 58 to 60 % of the slot of 3,997,696 bytes, as the original (59 %). The limit of 85 % is 3.4 MB, so about 1 MB is in reserve. **Nothing has to get smaller.**
**Web page: at most 130 KB packed, 135 KB with burner protection (F05); that is the end** (2026-12-30). The files are sent from flash in pieces and need no more memory. Texts that explain a cold house (no outside temperature, what the heating curve works with instead) are not shortened to save flash. Before anything beyond the limit: look first for what can go (doubled texts, icons, unused style).
**Lines that are only a comment are left out while packing** (2026-12-30), by `firmware/components/network/pack_pages.py`. Reason: 135 KB is a fixed limit, and with F05 and the notice of decision 68 the page would have come to 134.3. It saves 17.7 KB: 108.7 instead of 126.4, with F05 about 115 instead of 133.9. What is won is reserve, not room for new things.
Conditions: only whole lines, never inside a text; lines about a licence stay; what cannot be read for certain stops the build; all browser tests use the packed files. The readable files in `firmware/web/` are the only ones that anybody edits, and nothing packed is ever committed.
F05 takes 6.5 KB of them: the choice, what happens now and why, the last 24 hours, the list of pauses and the row on Home. It is our own limit, not the chip's.
Internal memory is the tighter side (152 KB free on the real unit, 95 KB at the lowest) and is not known yet: `firmware/build.sh` shows the first real value when screen and `core/` are linked in.
**Every figure of free internal memory comes with the free memory for DMA** (`MALLOC_CAP_DMA`: total, largest piece, lowest). It is a part of the internal memory, small allocations use it up first, and Wi-Fi, SPI and the picture need it. The log line at the start and after it shows both.
Empty program frame with the original's build options, linked: 224,496 bytes, code in internal RAM 70,912, fixed data 20,756.

**Part of the program only: linked (2026-12-30, variant `compare`; before: 31733c9 with ESP-IDF's default `-Og`; after: 8208591 with `-Os`, as the original is built):** all pages of the screen, control, link, Hybrid, settings, storage, drivers and the frame of the network; one file of `core/`, `schedule_text.cpp`, was left out because it did not compile for the ESP32 then.

| | `-Og` | `-Os` | Limit (original) |
|---|---|---|---|
| Program | 1,290,640 bytes, 32.3 % of the slot | 1,225,024, 30.6 % | 85 % |
| Code in internal RAM | 81,408 | 71,680 | 104,236 |
| Fixed data, internal | 31,896 | 32,304 | 50,224 |
| Own stacks and queues, internal, fixed at build time | 26,236 | 26,236 | the original takes its own from the heap |
| Fixed data in PSRAM | 53,960 | 53,996 | the same buffers |

The same source (8208591) took 1,319,424 bytes and 81,408 of code in internal RAM with `-Og`: `-Os` saves 94,400 and 9,728.

### Per part
Bytes, from the map file of the build with `-Og` (`python -m esp_idf_size --archives`). Program = code and constants in flash; the rest up to 1,290,640 is code and start values for internal memory, and gaps. Internal = fixed data. Stack = reserved size; how much of it is used has not been measured yet.

| Part | Program | Internal memory | PSRAM | Stack | State |
|---|---|---|---|---|---|
| Control core (control, link, Hybrid, settings, sensors) | 31,689 | none of its own, its objects belong to the application | none | runs in `OT`, 3,072, and in `main`, 4,608 | linked as far as it is used; schedule and MQTT texts are not |
| Screen (pages, pictures, fonts, LVGL, LovyanGFX) | 779,529, of it 586,131 constants | 1,699, and 586 of code | from the heap: picture 460,800, LVGL's objects | draws in `main`; `Display Setup` 8,192, only at the start | all pages |
| Application and drivers | 29,622 | 33,628, of it the 26,236 of stacks and queues | 50,044, of it 28,800 drawing buffer | `main` 4,608; `OT Init` 6,144 and `gpio-isr-init` 3,072, only at the start | without schedule and console; the points of the schedule page add 5,700 bytes of PSRAM (calculated) |
| Network (own frame, lwIP, `esp_netif`) | 84,975 | 24, and the heap while it runs | 3,877 | libraries' tasks | frame only, Wi-Fi not built yet |
| Web | not built yet; packed page 109,750 | not built yet | not built yet | original: 6,144 |  |
| MQTT | not built yet | not built yet | not built yet | `ha-mqtt` 5,248, already reserved; `mqtt_task` comes on top | the texts are in `core/` |
| Bluetooth | not built yet | not built yet | not built yet | original: `nimble_host` 4,096, `mi-ble-conn` 3,072 | |
| Update | 31,516 | 160 (C). No task and no heap before the page asks for it, except during a trial | 3.8 MB for the file, 2,600 of plain data (C) | original: 8,192. Ours, only while it has something to do: 12,288 for a file, 5,524 never used; else 6,144, never used 3,904 when a trial ends with the confirmation, 3,940 with the return (M, emulator, small program of `tests/update/emulator`, vendor's boot loader) | |
| Other libraries (ESP-IDF, C, C++) | 256,512 | 22,533, and 78,843 of code | none | `esp_timer` 2,560, `sys_evt` 2,512, idle tasks | |

**Room for what is missing (of 2026-12-29, replaced by "The whole image"):** our mark is 152 KB (155,648 bytes) of free internal memory with everything running. The emulator showed 283,723 free after the start (commit 53e6475, its own variant, no network). So Wi-Fi, Bluetooth, web server, MQTT and TLS may take about 128,000 together, and less at peak moments (original at the lowest: 95 KB free).
The three stacks that are only needed at the start, 17,408, come from the heap and go back to it, as in the original (`start_short_task` in `task.h`, for these three tasks only). In that measurement they were still reserved.

Blocks over 2 KB that ours holds for ever in internal memory (commit d537b1b, from the map): `application` 11,720 (of it the boiler part 4,800 with the OpenTherm log of 1,304, the display 2,272, Bluetooth 1,712), stack of `ha-mqtt` 5,348 and of `OT` 3,172 with their
control blocks (the original has both on the heap), web server 4,120 (of it 3,040 for four buffers, in PSRAM since then).

The four buffers (order of 2026-12-30), all in `reserved::web_memory()`. No interrupt and no DMA touches one of them; code in flash uses them, so nobody does while the flash is written and the cache is off.
| Buffer | Bytes | Used by |
|---|---|---|
| readings for the live page | 496 | main loop, filled and read in one pass |
| draft of the live message | 1,024 | main loop |
| the finished live message | 1,024 | main loop and web server's task, behind a lock |
| readings for one answer | 496 | main loop, while the web server's task waits |

Since then as in the original: `malloc` blocks above 4,096 bytes and the drawing buffer (28,800 bytes) lie in PSRAM. On the device nothing has been measured.

**Part of the program only: Bluetooth (2026-12-30, branch build/bluetooth).** The original starts NimBLE at every start, whatever the room sensor is; ours too, with the same options. The original frees it again in two cases (B124 in `original-bugs.md`), ours keeps it.

| | Bytes | How it is known |
|---|---|---|
| NimBLE's host: memory taken at its start, internal | at most 30,500 | emulator with a played radio (free memory 310,447 before, 279,915 after); other tasks took their part of it in the same 0.18 s |
| The same in PSRAM | at most 8,900 | as above |
| Growth while it listens and reads | 0 in 25 s | as above |
| Stack of `nimble_host` | 4,096, taken from the heap, in the 30,500 | option of the original |
| Our part: queue of 16 packets, reader, search list | fixed, no allocation, no task of its own | `components/bluetooth`, `components/app/src/bluetooth_part.*` |
| Code of the radio in internal memory: controller library, PHY, NimBLE | 20,095 + 5,126 + 1,223 | map file of the variant `compare`, built with `-Og` |
| Image `compare` with Bluetooth (controller and NimBLE), lwIP, web server and `-Os`, **without the Wi-Fi driver and MQTT**, which were not in the program yet (branch build/bluetooth, d5dcc94) | program 1,707,856 (42.7 % of the slot); code in internal memory 100,096, limit 104,236; fixed data 43,328, limit 50,224. With the Wi-Fi driver and MQTT about 122,000 of code are expected (calculated from the map files): **above the limit** | `size_report.py` |
| **Reserve for the radio's controller while it runs:** stack of its task 3,584 + 512, activities 6 x 828 | 9,064, its other buffers not known | Espressif's options and headers; **not measured**, the emulator has no radio. Bench |

**Part of the program only: with web page and web server (2026-12-30, commit 48422f0 with the emulator's watch on time and memory).** All of it: emulator, 51 KB extra buffers, no Wi-Fi. Also without Bluetooth, TLS and MQTT. On the device: not measured.

| | Measured | Limit |
|---|---|---|
| Program | 1,585,696 bytes, 39.7 % of the slot | 85 % |
| Free internal memory, web server running, 7 connections open | about 208,800 bytes | at least 152 KB |
| Lowest free internal memory | 162,472 bytes | at least 95 KB |
| Largest free internal block | 131,072 to 135,168 bytes | at least 64 KB |
| Stack of the web server's task | 3,728 of 6,144 bytes never used (61 %) | at least 25 % |
| Longest pass of the main loop | 176 to 252 ms; with 7 browsers that do not read: 195 to 230 ms | |
| Share of the web server in a pass | 1 to 46 ms | |

Exactly 3 open browsers: not measured, 7 connections are the worse case. Wi-Fi, Bluetooth, TLS and MQTT still come on top, so the free memory above says nothing yet about the limit on the device.

| Feature | Processor | Memory | Bus, radio, storage | Verdict |
|---|---|---|---|---|
| F04 built-in sensor always read | far below 0.01 % | the reader exists anyway, a few bytes | 2 short transfers per 10 s, together about 0.3 ms = 0.003 % of the I2C bus; one more MQTT value | negligible; open: touch while reading, light sleep |
| F01 sensor fallback | one comparison per second | under 100 bytes | shares F04; one storage write per day | negligible |
| F02 exhaust format | one comparison per value | measured: 24 bytes in the link, 8 in each copy of the settings | none | negligible |
| F05 burner protection with its display | about 40 comparisons per second | control part 88 bytes, internal; display part 600 (10 pauses, 25 hours) and a copy of 216 for each reader, about 1.5 KB with four readers, all in PSRAM; fixed, no allocation; code about 6 KB in `core/` (measured with the chip's compiler on the final rule, `build/f05-final`) | three settings and one flag, written only when changed; only while on: about 450 bytes more per MQTT state message, two announcements; page 2 to 3 KB | negligible |
| F09 Boost from Home Assistant | none while nothing arrives | measured: 490 bytes more in the message `ch_auto`, one new announcement of 722 bytes, about 55 bytes more per state message | none stored | negligible |
| F10 PID floor | one comparison per pass | one float | one setting, written only when changed | negligible |
| F12 more thermometers | a few comparisons per packet | about 24 bytes | none | under 2 KB (estimate) |
| F13 restart of the boiler chip | two comparisons per pass | 36 bytes, and 12 for page and log | none | about 900 bytes with page and log |
| Start values of the PID (decision 89) | none; eight looks into the storage at the start | none | two entries more in `nvs`, one in `nvs1`, only where nobody has heated | negligible |
| F15 part A, what the STM32 says about itself | none; one frame of 10 bytes and one of 22 after each start of the STM32 | 16 bytes internal, 16 in PSRAM; 624 of program | none | negligible |
| F06 open window switch | one comparison per pass | 1 byte | one more stored setting, written only when changed | negligible |
| F07 configurable boost | none while running | 4 bytes | two more stored settings, written only when changed | negligible |

If a limit is broken: first find our own waste, then leave out our additions (not the original's functions).

## Measured on a real unit
2026-12-29, the test unit, 3.0.0 with the PID floor patch, Wi-Fi and Bluetooth sensor in use, read from the page: free 152 KB, lowest since start 95 KB,
fragmentation 58 %. Fragmentation is 100 - 100 x largest block / free (spec 03c), so the largest free block is about 64 KB. The time since the last start is not known.
Meaning: 57 KB are needed at peak moments; more than half of the free memory is in smaller pieces. Our own code uses fixed objects instead of allocating, so it should not add
to the fragmentation; what the ESP-IDF libraries do has to be measured. A second reading after some weeks would show whether the original loses memory over time.

## Who can hold up the boiler link and the control
Read on 2026-12-30, nothing measured: ESP-IDF 5.5.7.
**Rule (lead):** the link's task and the control wait only for a lock that is held for a few microseconds of copying, or with a short limit and a defined way on. Nothing slow happens under such a lock.

### The task `OT` (priority 3, core 1): questions to the boiler, PID, Hybrid, burner protection
| Lock or queue | Who else takes it | `OT` waits at most | Others hold it for | Slow work under it | Verdict |
|---|---|---|---|---|---|
| Order at the start (application.cpp, `start_boiler()`) | nobody; a library call | nothing any more | start of the radio, not known | yes | fine with 971d89a0 and 5cb63288 (`build/bluetooth`): link first, then `OT Init` goes down to priority 1 and starts the radio, so a start that never returns keeps neither the link nor its core. In the original the radio comes first. If the start hangs while it holds the lock that Wi-Fi and Bluetooth share in ESP-IDF, the main task hangs too: restart after 30 s, and after the fifth time a start without Bluetooth (decision 68) |
| `StmLink::released_ms()`, 3457a7f3 (`build/bluetooth`) | the main task sets it once, after the network's start | **without limit**, in steps of 10 ms; the watchdog of the main task ends it after 30 s | the network's start; 350 ms before the first word in one emulator log | yes | fine: before that the UART is not set up, so there is nothing to send with |
| `TrafficLog` (traffic_log.cpp) | main loop | without limit on 28898fec; **0** in `build/fw-crash` | copy of up to 50 words of 12 bytes | no | fine with 03708ac6: a queue; if it is full the oldest word goes |
| `Shared` (shared.h): orders, demands, integral, state of the boiler | main loop only | without limit | copy of at most about 400 bytes, a few microseconds | no | fine. The main loop gets the priority of `OT` meanwhile. Only a task above 3 on core 0 that computes in just that moment (Wi-Fi, web server, update) makes it longer |
| `burner_lock_` (boiler_part.h): the report of burner protection (F05) | main loop only | without limit | copy of 212 bytes, a few microseconds | no | fine, as `Shared`. `OT` works the report out before it takes the lock |
| `StmLink::lines()`: the two pins shared with the panel | main loop: wakes the display, about 121 ms; a pulse for the STM32 (F13), 650 ms. Web server: the STM32's update, the whole time | 150 ms | see left | yes | fine: after 150 ms the word is not sent. The link counts it as not answered and asks again after 2 s |
| UART driver, `tx_mux` and its buffer | whoever has `lines()` | without limit in ESP-IDF; end of sending 100 ms | nobody at the same time | no | fine: one frame at a time, below 1 ms |
| Queue of answers, main loop to `OT` | main loop | 0, both sides | a copy | no | fine: 8 places; if it is full an answer is lost and the word is asked again |
| `answer_guard_` (portMUX) | main loop | a few instructions | the same | no | fine |
| Lock against light sleep (`esp_pm_lock`) | all tasks | a few instructions | the same | no | fine |
| Log lines and boiler messages on USB: lock of `stdout`, then that of the USB driver | every task that writes a log line | without limit in the library; the driver gives up 50 ms after the last character that went out and drops the rest (usb_serial_jtag_vfs.c, 78 and 148 to 169) | one line: a few ms with a reader, once up to 50 ms if nobody reads any more, 0 without a computer | yes, the output | fine, because the driver has the limit; same in the original. `OT` writes its first 20 words, warnings, and every word if the switch for it is on |
| Level of a log tag | every task | 10 ms, then the usual level counts | a search in a short list | no | fine |
| Heap | all | a few instructions | the same | no | fine: `OT` allocates nothing by itself |
| Flash, NVS | main loop, Wi-Fi, network library, update | not taken: the integral is kept in RTC memory | an erase: about 45 ms, 400 ms at most (usual data sheet values) | yes | fine: the program runs from PSRAM, so the cache stays on while the flash is written, except while a page of the flash is mapped. ESP-IDF does that only for a moment, our code never |
| LVGL, I2C, Bluetooth, MQTT, weather, HTTP | | not taken | | | fine |

Not a lock, but the same effect: tasks above priority 3 without a fixed core can take core 1 from `OT` as long as they compute. `Display Setup` (20, once): decision 57. Web server (5): milliseconds. `OTA` (5): ESP-IDF checks the whole program once more at the end of an update, which may take a second or two (estimate).

### The main loop (priority 1, core 0): takes the answers of the STM32, chooses sensor, target and mode
If it stands still, `OT` goes on with the last orders. The answers wait in the UART's buffer (256 bytes). An answer that is taken later than 2 s after its question counts as missing, and the word is asked again; after 60 s without any the boiler counts as lost. After 30 s the watchdog restarts the unit. So a pause below about 1 s changes nothing for the boiler.

| What it waits for | Limit | Longest | Verdict |
|---|---|---|---|
| At the start: `Display Setup` and `OT Init` (`wait_until_ready()`) | without limit, then the watchdog | pages about 0.3 s in the emulator | as decided in 57 for the display. `OT Init` is ready before it starts the radio |
| `job_lock_` (job_desk.cpp) | without limit | others only store two pointers under it | fine. The job itself runs in the main loop: an answer for the web page, or storing settings |
| NVS and flash: settings, hold, record | without limit in ESP-IDF | an erase, see above; several entries in one pass are possible | fine. While a new program is written into the flash, right before the restart, nothing is stored (`save_unless_busy()`), so the flash is not shared with it. The schedule stands still for that time too, because `plan_.pass()` is inside. While the file arrives it goes on, however slow the upload is |
| Wi-Fi library: connect, disconnect, search, mode, store | without limit in the library | not known, closed code | as the original; a pass above 150 ms is logged, so the first run on the chip shows it |
| Bluetooth commands (`build/bluetooth`) | 2 s in NimBLE, then it starts its side anew and `is_ready()` is false | below 1 ms while the radio answers | fine: at worst one word is asked again |
| `receiver()` of the STM32 link | 0 | | fine: during an update of the STM32 it just reads nothing |
| `lines()` | 0 for the display and the restart, 150 ms for its one word at the start | below 1 ms by `OT` | fine |
| I2C: touch, built-in sensor | 50 ms, 100 ms for the other touch chip | 1 ms | fine |
| Display on or off | fixed pauses | about 121 ms | fine: on only if no answer is due |
| Pulse for the STM32 (F13), only when it is silent | fixed pauses | 650 ms | fine |
| State for the web page (`LiveFeed`), copies of the update (`copies_`, `life_`) | without limit | a copy of about 1 KB, or the start of a task | fine |
| Queues for Wi-Fi and Bluetooth events | 0 | | fine |
| Network library: time servers, name in the network, `httpd_queue_work()` | without limit | a message to the network task (priority 18), milliseconds; up to an erase if it is just storing the address | fine |
| Weather task (`build/weather-task`) | 0: a signal, then it only looks whether the task has finished | | fine: the task itself waits for names, connection and answer |

No deadlock found: no task has one of these locks while it waits for the main loop. Web server and MQTT, which do wait for it, give up after 10 s, or after 20 s if both want something at once.
