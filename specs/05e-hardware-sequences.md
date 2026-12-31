# 05e Hardware sequences
Source: firmware 3.0.0. Tags: [E] emulator, [C] machine code with address, [W] public source, [?] assumption (listed again in section 15).
Pins, partitions, task purposes and network behaviour are in spec 05a, sensors in 05b, screen behaviour in 05c, the STM32 protocol in 02. This part only adds **what is asked of the hardware, in which order, with which values and waits**.

## 1. Purpose
Everything our firmware must do to drive the board as the original does, in a form that a program compares (decision 0009). The exact lists are in `vectors/05e-*.json`; the text explains them and says what they cannot show.

## 2. Vectors and comparison
| Vector | Content |
|---|---|
| `cold-start` | power on with empty settings and a known network, 0 to 12 s |
| `setup-mode` | start without a network, 0 to 3 s |
| `touch-ft6xxx`, `touch-missing` | start with the other touch controller, or none; only touch and I2C |
| `sensor-missing` | AHT20 does not answer; only I2C |
| `stm32-silent` | STM32 never answers; only the STM32 link |
| `stm32-update` | firmware for the STM32 uploaded, 1,000 bytes; only the STM32 link |
| `screen-off-on` | screen dims, goes off, is woken by a touch |
| `normal-minute` | 60 s of normal operation, screen off |
| `heat-cold-room` | start in mode heat, PID, target 21, built-in sensor 19.0 °C; the boiler burns while it is asked to, 0 to 60 s. "Heating on" in the first status message (5.0 s), setpoint 70 °C (the boiler's limit) in all of them, because the room filter starts at 0.0 °C (B03; 2.1 °C in ID 24 at 19.6 s) |
| `heat-target-by-touch` | the same unit in mode off; touch on "heat" at 20.0 s, on "+" at 30.0 and 30.6 s, 0 to 45 s. Setpoint 10 before, 70 °C from 21.0 s, "heating on" from the next status message (22.6 s); stored at 25.3 s (`chMode` heat) and 35.3 s (`roomSp` 22.0) |
| `light-sleep` | power management set-up, then the locks for 10 s |
| `bluetooth` | Bluetooth thermometer as source; only Bluetooth |
| `restart`, `start-after-restart` | restart from the web page; the start that follows it |
| `ota-start`, `ota-failed` | update by download, successful and refused |
| `first-start-after-update` | a new image confirms itself; only update and storage |

Made by `python3 -I tools/re/gen_vectors_05e.py NAME`: the complete original image boots in an emulator with a simulated board; the stimuli come only from outside.

**Format.** One time line per task: `[time in ms, call, {values}]`. `["repeat", n, period, [calls]]` stands for n equal groups. `order_between_tasks` lists the few orders between tasks that the code enforces, with the reason. "interrupt" is the interrupt service, "start" the constructors before `app_main`.
The two `heat-...` vectors also have `inputs` (settings, sensor, touches, boiler's answers) and `opentherm` (every word with its time).

**Compare.** `python3 tools/hw/compare_traces.py specs/vectors/05e-cold-start.json OURS [--device panel]`. OURS is the same format, or one JSON object per line: `{"t": 192, "task": "main", "call": "gpio_set_level", "gpio": 43, "level": 0}`.
It prints the first difference in plain words. Accepted differences are only those in `tools/hw/tolerated.json`, each with a reason. `--show FILE` prints a vector as one time line.
Devices: panel, touch, backlight, i2c, aht20, stm32, power, watchdog, tasks, storage, network, bluetooth, update.

**What is certain and what is not**
- Certain: the calls of a task, their order, values and fixed waits. They come from the original's own code.
- Not certain: times that depend on running code (it takes no time here), the order between tasks beyond the listed ones, answers of devices and network (simulated), and everything electrical.
- The free memory and the stack values in the original's log are constants of the emulator.

## 3. Start order [E `cold-start`] [C 0x42010fe0, 0x42010ad8]
Times are the sum of the fixed waits only. One tick is 1 ms (`FREERTOS_HZ` 1000); all other build settings are in `docs/research/build-recipe.md`. "D" = task `Display Setup`, the rest is `main` unless named.

| ms | What |
|---|---|
| before `app_main` | four mutexes from constructors |
| 0 | `nvs_flash_init`; task `gpio-isr-init` (3072, priority 24, core 1) installs the GPIO interrupt service with flags 0x408 (level 3, in IRAM) and ends |
| 0 | lock `console-rx` taken (light sleep off while someone may type; released after 10 s) |
| 0 | task `Display Setup` (8192, priority 20, any core): panel reset low at 0, high at 2 ms |
| 0 | settings opened; on the first start `mqttIdTopics` = 1 is written. SNTP: mode 0, servers from DHCP allowed, servers 1 to 3 set, started before the network exists |
| 0 | task watchdog: 30,000 ms, both idle tasks, panic; `main` subscribes |
| 0 | task `OT Init` (6144, priority 22, core 1): starts Bluetooth, creates the queue of 50 entries of 12 bytes and the task `OT` (3072, priority 3, core 1), ends |
| 0 | Wi-Fi: section 8 |
| 0 | tasks `ha-mqtt` (5248, priority 1, any core) and `Telemetry` (4096, priority 1, any core) |
| 0 | GPIO 1 high (panel deselected), then the UART to the STM32 (section 6) |
| 0 | power management: 240 MHz fixed, light sleep on; GPIO 1, 17, 18 keep their state in light sleep |
| 0 to 480 | `main` polls every 10 ms, without a limit, until display and OpenTherm report ready |
| 122 | D: light-sleep lock `display`, I2C bus, search for the touch controller, backlight at 0, RGB bus |
| 192 | D: panel commands; 311: "display on"; touch reset; first picture at 477; task ends |
| 480 | first message to the STM32 (identification request), AHT20 added and probed, main loop runs |
| 500 | first OpenTherm request, by `OT`. **The pure waits up to here are 500 ms**; the running time of the code comes on top. K53 asks for 1.5 s |
| 1000 | `Telemetry` starts its 250 ms cycle; `ha-mqtt` runs its own since 0 |
| 2000 | network connected (simulated): mDNS, and at the next loop pass the web server |

Only four orders between tasks are enforced: the interrupt service exists before the first handler is added; the settings are open before the display task ends (0x4200e540); the display is ready before the main loop; the station has started before it connects.
`OT` waits for none of them (0x4202bd18): its first request goes out at 500 ms, whatever the display does.
**Nothing orders the panel commands against the UART set-up** although they share two pins.

**Not recreated:** the check of a per-unit block against the MAC address (05a, section 3). The emulated unit passes it.

### 3.1 When a part cannot be started [E `tools/re/hwfaults.py failed-start`]
`main` waits for the display task without a limit, but only the settings can keep that task from ending.

| What fails | What follows | Heating |
|---|---|---|
| Pixel bus or its DMA channel (0x42046388), or no PSRAM for the frame buffer | the result is ignored (0x42015600), nothing is tried again. No panel commands, no picture, but the backlight is on. Touch chip, pages and main loop start as usual | **goes on**: OpenTherm and STM32 link as in a normal start |
| Panel missing or dead | not noticed: nothing is read back from the panel [C] | goes on |
| No memory for the drawing buffer | the display task crashes at once (reads address 0x20); restart | off until a start succeeds. Practically impossible: 28,800 bytes from PSRAM, else internal |
| No touch chip found (`touch-missing`) | an error in the log, no touch until the next restart | goes on |
| Touch chip answers the search, but not the read of its configuration | six tries and the pause of 5 s; the main loop starts at 6,860 instead of 480 ms, then works without delay | `OT` sends its first request at 500 ms as always, but **`main` reads the answers**. So the requests at 0.5, 2.6 and 4.7 s time out ("No OT response from STM"); the first control pass comes 6.4 s later |
| **Settings:** `nvs_flash_init` or `nvs_open` returns an error | see below | **off, until somebody repairs the flash over USB** |

**Settings that cannot be opened.** The result of `nvs_flash_init` is ignored (0x42010fe0): no erase, no second try. If the namespace then cannot be opened (0x42013a9c), "Preferences open failed" is logged and every setting gets its default.
Nothing is stored from then on: each write function returns at once and without a message while the store is not open (0x42012578, 0x420124d0) [C].
It never gets that far, though: the display task waits for the "store is open" flag (0x3fca6d81) without a limit, and `main` waits for the display task. No control pass, no screen, no web page, no answer read from the STM32 [E]. After 30 s the task watchdog restarts the unit [C, section 12], and the same happens again.
In these 30 s `OT` sends one word every 2.1 s with the start values, among them once each: status "heating off, hot water allowed" (0x80000200), water setpoint 10 °C (0x10010a00), hot water 60 °C [E].
Tried with "no free pages" for the first and "not enough space" for the second function. Fault B144.

**How a unit gets there** [E, the original's NVS library on a flash in memory, `tools/re/nvsreal.py`]:

| Case | Start |
|---|---|
| Power cut at any of 32 writes and erases of a run with a page change, also half written or half erased (96 cuts) | opens, all values there |
| Storage full (503 values) | opens; new and changed values are refused (0x1105) and count as saved (03a, 4.2) |
| One page, or all, full of random bytes; all zeros | opens; the values of the damaged pages are gone |
| Flashed over a firmware with a larger `nvs` at 0x9000, without erasing | **fails with "no free pages" (0x110d)** if the first five pages were all in use: 8 of 29 stages of filling with 0x6000 bytes, 18 of 29 with 0x10000 |
| Format of a newer ESP-IDF | **fails (0x1110)**; the format has not changed for years [W] |
| The flash itself gives a read error | fails [C] |

So it hardly happens in normal life, but it can after trying another firmware. For ours: `nvs` stays at 0x9000 with 0x5000 bytes, or the original could hang after going back.

**Ours (B144;** reasons: `docs/design-decisions.md` no. 44**):**
1. `nvs_flash_init`, then the namespace. If one fails: 100 ms, both once more. No further try before the next start, and no restart because of it.
2. Still closed: all settings have their defaults, so the mode is `off`; the start goes on as always. Nothing is stored; changes work until the next restart. Hold and queued Wi-Fi reset count as empty.
3. If `nvs_flash_init` itself failed, Wi-Fi is started without its own storage (`nvs_enable` 0) and the unit goes into set-up mode [W, to be tried on the bench]. No error of the network part ends the start.
4. Nothing is erased by the program itself. While the storage is closed, "WiFi and config reset", "WiFi reset", "Config reset", `/reset-config`, `/reset-wifi`, `wifi reset` and `prefs reset` each call `nvs_flash_erase` and restart. Our own settings in `nvs1` go too, the record of an update stays. The button that only restarts erases nothing.
5. Shown: `Storage error` on the screen (05d), `nvsStatus` `FAILED` (03c).

## 4. Panel [E `cold-start`, `--device panel`]
ST7701-type controller, 480 x 480, 16 colour lines. Pin list in 05a, 2.2.

**Reset:** GPIO 43 open drain without pull-ups; low, 2 ms, high, 120 ms (0x42014f84). The same pulse switches the screen off.

**Pixel bus**, 7 ms after the backlight was set up:
- `esp_lcd_new_i80_bus` (16 data lines, transfer at most 4092 bytes, clock source 6) is used only to switch the peripheral on; then each of the 16 data lines, DE (45), HSYNC (5), VSYNC (4) and clock (21) is made an output and connected to the LCD signals. The trace has the order.
- One frame buffer of 460,800 bytes in PSRAM. The DMA descriptors (1,380 bytes, internal) hold 4,032 bytes each and form a ring.
- DMA channel: OUT_CONF0 0x38, OUT_CONF1 0x4000, peripheral 5.
- LCD registers, in this order: CLOCK 0xdf920406, USER 0x71902000, MISC 0x0e000000, CTRL 0xbd6ef807, CTRL1 0x1eb1df07, CTRL2 0x00030303, interrupt enable 1; then the interrupt; then USER 0x71902000 and 0x79902000 (start).

| Decoded | Horizontal | Vertical |
|---|---|---|
| Visible | 480 | 480 |
| Sync pulse | 4 | 4 |
| Back porch | 4 | 4 |
| Front porch | 4 | 4 |
| Total | 492 | 492 |

Pixel clock 240 MHz / (2 + 9/63) / 7 = **16.0 MHz**, so one frame takes 15.13 ms (66.1 Hz). Sync pulses low, DE idle high, data changes with the register's edge setting 0 (05c).

**At each frame start** an interrupt (source 24, flags 0x900 = shared and created disabled, status register 0x6004106c, bit 0; enabled right after) resets the DMA channel and starts it again at a second descriptor that skips the first 34 bytes (17 pixels) of the buffer (0x40377598). This is what LovyanGFX does [W].

**Byte order in the frame buffer:** RGB565 with the **high byte first** (swapped). Data lines 0 to 7 of the LCD unit go to GPIO 47, 48, 3 (green, upper half) and 39, 40, 41, 42, 2 (red), lines 8 to 15 to 6, 7, 15, 16, 8 (blue) and 0, 9, 14 (green, lower half). They are connected in the order 8 to 15, then 0 to 7,
then DE, HSYNC, VSYNC, clock. Signal numbers are in the vector.

**Command interface:** by hand on GPIO 1 (select), 12 (clock), 11 (data), 63 ms after the bus was started; no read-back, no waits between bits. [E, pin by pin]
1. Save for GPIO 12 and 11: IO MUX register, GPIO_PINn, output routing, input routing, output enable (0x4204626c).
2. Select high and made an output, data low and output, clock low and output; select low.
3. Every word has 9 bits: first 0 for a command or 1 for a data byte, then the byte, high bit first. Clock low, set the data, clock high: the panel takes the bit at the **rising** edge. The clock stays high after a bit.
4. **Select stays low for the whole list**, also during the 119 ms wait, and goes high only after 0x29.
5. Restore both pins (0x42046280).

**Commands:** 38 in total; the vector has all bytes. The last ones are 0x21, 0x3a 0x60, **0x11, 119 ms wait, 0x29**. The same list runs at every wake (0x42014524).

**Drawing buffers:** line table 1,920 bytes (DMA memory); drawing buffer 28,800 bytes = 30 lines, taken after the touch controller is ready. The frame buffer is cleared once; the first full picture is written in 16 blocks of 30 lines, each followed by a cache write-back (`esp_cache_msync`, flags 0x14). Later write-backs follow the redrawn areas and are not compared here, but as pictures (05d).

**Depends on the unit [?]:** whether every unit has the same panel; there is one command list and no detection [C].

## 5. Touch [E `cold-start`, `touch-ft6xxx`, `touch-missing`]
Interrupt line GPIO 10, reset GPIO 38, on the shared I2C bus (section 7).

**Search**, before the backlight and the bus are set up (122 ms): one probe each at 0x14, 0x5D, 0x48, 50 ms time-out, stops at the first answer. 0x14 and 0x5D mean GT911, 0x48 means FT6xxx [C]. If none answers, nothing more is asked of the touch, also not later.
Because GPIO 10 has not been driven yet, the address at which a GT911 answers here depends on the state it woke up in [?]. **The reset below always selects 0x5D**, whatever address was found: 0x5D is a constant (0x4201401c). A chip that answered at 0x14 is used at 0x5D afterwards [E].

**GT911 start**, between the panel's 0x11/0x29 and the first picture (0x42035db4). The waits add up to 166 ms.

| Step | Wait after it |
|---|---|
| device added, 400 kHz; GPIO 10 and 38 outputs without pull-ups, both low | 10 ms |
| GPIO 10 low: selects address 0x5D | 1 ms |
| GPIO 38 high (reset released) | 5 ms |
| GPIO 10 low | 50 ms |
| GPIO 10 input, no pull-ups | 50 ms |
| GPIO 38 high once more | 50 ms |
| read 185 bytes from 0x8047 | |
| write 0x80FF = 0, 0x8100 = 1, 0x80FF = checksum, 0x8100 = 1 | |

The bytes read are only used to compute the checksum. The resolution 480 x 480 is put in the firmware's own copy, but **not written to the chip**: only the checksum and the "refresh" flag are (0x42035d10). With a chip that already holds 480 x 480 the checksum is unchanged and this has no effect;
with another resolution the written checksum would not match the chip's own data, and what the GT911 does then is unknown [?].
If the read fails: 50 ms, I2C bus reset, 50 ms, and the whole sequence again; after 6 failures an error and a pause of 5,000 ms (0x42035e68) [C, E]. What this delays: section 3.1.

**GT911 polling**, by the main loop (0x42035f0c): read 1 byte from 0x814E; if bit 7 is set, read 7 bytes for each point counted in the low bits (at most 5; from 0x814F, then every 8 bytes); then **always** write 0 to 0x814E, also when bit 7 is clear.

**FT6xxx start:** GPIO 38 input, GPIO 10 output low for 10 ms, then high, 500 ms wait, then GPIO 10 input with pull-up. So on this board type GPIO 10 is the reset and the start takes 334 ms longer. Polling: 6 bytes from register 0x02.

**How often:** every pass (51 ms) with a bright screen; every 7th pass when dimmed (357 ms) or off (490 ms). "Dimmed" here means only: the panel's present brightness is below the setting for the normal one [C 0x4201910c, E]. With a dim value equal to or above the normal brightness every pass counts, also while the panel shows the dim value. The next run comes 7 passes after the one in which the panel became darker.

## 6. STM32 link [E `cold-start`, `stm32-silent`, `stm32-update`, `--device stm32`]
Protocol and time-outs are in spec 02. Order of the set-up in `setup()`:
1. UART 1: 200,000 baud, 8N1, no flow control, clock source 4 (APB). **Parameters and pins come before the driver**: param_config, set_pin (TX 12, RX 11), both pins excluded from the sleep settings, then driver_install with 256 bytes each way, no event queue.
2. GPIO 13 (reset of the STM32) open drain, high. It is not pulsed at a start: a restart of the ESP32 does not reset the STM32. GPIO 44 (boot selection) output, low.
3. Waking from light sleep: UART threshold 3 edges, UART as source, pull-up on GPIO 11. Then in this order [E]: `gpio_wakeup_enable(11, low level)`, GPIO as source, **and only after that** `gpio_set_intr_type(11, falling edge)`, then the handler.
   It looks as if the second call undoes the first, but the order is needed. The first writes the level to two places: the pin's normal register and its low-power register (0x4209a0e8, 0x4209a78c). The second changes only the normal one (0x42099720) [C]. So the pin goes on waking the unit by its low level [W], while the interrupt fires once per falling edge.
   The other way round the interrupt would be left on "low level" and fire without end while the line is low. `gpio_wakeup_enable` refuses an edge.
4. Mutex for sending; locks `stm32-tx` and `stm32-rx`; then power management is switched on.

**Sending:** take the mutex (waits at most 50 ms, then goes on without it, spec 02) and lock `stm32-tx`, write, wait until sent (at most 100 ticks), release. **Receiving:** the falling edge takes the lock `stm32-rx`; the main loop reads what is there and releases it at a stop byte (0x60), or 10 ms after the edge if none came (spec 02, 4.4). So the unit can sleep between messages, and the first byte wakes it: GPIO 11 low is the wake source, the interrupt then holds it awake.
The first message is the identification request `a0 00 01 00 00 00 00 00 00 60`, then `OT` starts.

**STM32 silent:** nothing on this level changes: no reset, no new set-up of the UART. One request every 2,100 ms, each asked once.

**Update of the STM32** (0x42029e04, in the web server's task). The file is received completely before the first step.

| Step | Wait after it |
|---|---|
| lock `stm32-tx`; GPIO 13 low; wait until sent; flush; driver removed | |
| driver again with 2,048 bytes receive buffer, none for sending; 115,200 baud, **8E1**, clock source 0; same pins; RTS 1; GPIO 44 **high** | 10 ms |
| GPIO 13 low | 100 ms |
| GPIO 13 high: the STM32 starts its boot loader | 500 + 500 ms |
| GPIO 44 low; `7f`; then GET `00ff`, version `01fe`, chip ID `02fd` | the waiting for every answer, here and below, polls every 10 ms and gives up after 5,000 ms (0x42039790) |
| erase, page by page: `44bb`, then the page number | |
| write `31ce` + address from 0x08000000 + 256 bytes, block by block; then read everything back with `11ee` and compare | |
| GPIO 44 low | 50 ms |
| GPIO 13 low | 100 ms |
| GPIO 13 high: the new program starts | 500 ms |
| driver removed; the set-up of step 1 again (here param_config, set_pin, driver_install); lock released | |

**Not set again: the wake-up threshold of 3 edges** [E]. Removing the driver resets the UART's registers [W], so until the next restart only GPIO 11 wakes the unit. No harm is known. **Ours (B142):** `uart_set_wakeup_threshold(1, 3)` once more after the set-up, also when the update has failed; nothing else of the waking is set again.
**Last block:** always 256 bytes are sent (0x42039e58). If the file's length is no multiple of 256, the rest is whatever lies behind the file in memory [C].

If the boot loader does not answer, `7f` is followed by one attempt with `02fd`, then the last four steps run and the old program starts again [E]. The web page reports success in both cases (spec 02).
The simulated boot loader follows ST's application note AN3155 [W]; its erase time (22 ms a page) is an assumption.

**Unknown:** the STM32's reaction to the panel's clock on its receiving line (H1), and whether GPIO 13 and 44 have pull resistors on the board.

## 7. I2C and AHT20 [E `cold-start`, `sensor-missing`]
**Bus:** created by whoever asks first, normally the touch search: port 0, SDA 17, SCL 18, clock source 11, glitch filter 7, internal pull-ups on, no transfer queue (0x420132e8). The driver is called **inside a critical section** (interrupts off on that core) [C]; whether that harms depends on the driver and was not checked [?].
Each device is added with its own 400 kHz. There is no lock of our own above the driver's; at the start touch and AHT20 do not overlap, because the main loop waits for the display task.

**AHT20 start** (0x42043bfc), at the first loop pass (480 ms):
1. Device 0x38 added, 400 kHz. **Again at every further try:** H2.
2. Probe, 50 ms time-out; without an answer 20 ms and a second probe. Still nothing: error, next try after about 5 s (5,018 ms in the emulator).
3. 40 ms wait, then the status byte is read (1 byte, no register address). Bit 3 set = calibrated: it is read and checked once more, done.
4. Bit 3 not set: `be 08 00`, then at once `ac 33 00`, 75 ms, then the status is polled every 1 ms until bit 7 (busy) is clear, at most 102 times; bit 3 must be set then, otherwise the start has failed [C, not run].

**Measuring** (0x42043d3c), one step per visit, a visit about every 5 s, the first one in the same loop pass as a successful start:
- no measurement running: write `ac 33 00`, nothing else;
- measurement running: read the status byte; if bit 7 is set, nothing more; otherwise read 7 bytes (status, 5 bytes of values, checksum; conversion in 05b). The next visit starts a new measurement.

So a new value comes about every 10 s and is about 5 s old. All I2C calls have a time-out of 50 ms (touch FT6xxx: 100 ms).

## 8. Network start [E `cold-start`, `setup-mode`]
In `main`, in this order: `esp_netif_init` (a second time, harmless), event loop, station interface, host name, `esp_wifi_init`, **`esp_wifi_set_ps(1)` = minimum modem sleep, before the start**, handlers for all provisioning events, all Wi-Fi events and "got address",
provisioning manager started, asked "is a network stored?", and stopped again.

`esp_wifi_init` values: receive buffers 6 static, 32 dynamic; send buffers 6 static, cache 32; management buffers 5; AMPDU both ways, window 12; NVS on; Wi-Fi task on core 0; the rest IDF defaults. All in the vector.

- **Network known:** mode station, `esp_wifi_start`; the event handler calls `esp_wifi_connect` when the station has started. With an address: mDNS, and at the next loop pass the web server (stack 6,144, priority 5, 7 sockets, 72 handlers).
- **No network:** access point interface; web server with stack 4,096 and 16 handlers; task `dns-captive`; mDNS; the provisioning manager again, using that web server, no automatic stop (1,000 ms), security 0.
- MQTT: the client for the vendor's cloud is created at the start and started by `Telemetry` at 10.25 s, although no account is set up; the local client is not created while no broker is set. Neither is stopped before a restart; an update stops and destroys the cloud client.

Connect times (20 ms, 2 s) in the vectors are simulated.

## 9. Backlight, dimming, screen off and on [E `screen-off-on`]
**Backlight:** GPIO 46, LEDC low-speed channel 7, timer 3, 9 bits, 2,000 Hz. Set up with duty 0 before the RGB bus starts. duty = (brightness x 257 + 64) >> 7 (0x42045f48): 255 gives 512 (always on), 150 gives 301, 127 gives 255, 0 gives 0.
Start: 0, then 255 (brightness 127) with "display on", then the stored brightness after the first picture. The main loop writes the duty again **at every pass**, changed or not. There is no fading: dimming is one step.

| Event | Sequence in the main loop |
|---|---|
| Dim | duty 301 (default 150); from now on only every 7th pass handles touch and picture |
| Off (0x42014fac) | duty 0; LCD clock off (CLOCK bit 31), start bit off (USER bit 27); lock `display` released; panel reset low, 2 ms, high, 120 ms. The panel is not held in reset. The frame buffer stays in use, the loop goes on with 20 + 50 ms per pass |
| Touch | noticed at the next touch poll: up to 490 ms later |
| On (0x42014f3c) | lock `display` taken; all panel commands again: 0x11, 119 ms, 0x29; LCD clock and start bit on; stored brightness |

Neither the frame buffer nor the DMA channel is set up again. From the noticed touch to the light: 119 ms plus running time. The main loop stands still in this time, and for 122 ms when the screen goes off.

## 10. Light sleep and locks [E `light-sleep`] [C 0x4200efcc]
- `esp_pm_configure`: 240 MHz fixed, light sleep on. The setting "sleep disable" switches it off, also at run time (05a).
- Four locks of the kind "no light sleep": `console-rx`, `display`, `stm32-tx`, `stm32-rx`. The first is held for the first 10 s after a start, and for **60,000 ms after the last byte** received on the USB console (0x42027bb0) [E].
- What wakes the unit: the next timer, GPIO 11 low (STM32 sends), UART 1 after 3 edges, and the radio. The touch cannot wake it; it is polled.
- With the screen off, no lock of the application was held for 92 % of 10 s, in pieces of up to about half a second. How much the unit really sleeps depends on Wi-Fi and Bluetooth, which hold locks of their own inside the closed libraries [?].
- GPIO 1, 11, 12, 17, 18, 43 keep their state in light sleep (`gpio_sleep_sel_dis`); 1 so that the panel stays deselected, 43 so that it is not reset.

## 11. Bluetooth [E `bluetooth`]
NimBLE is started in `OT Init` at every start, also when no Bluetooth sensor is selected. Its log level is set to errors only for `BTDM_INIT` and `NimBLE`.
Scan as in 05b, 7.1: interval 150, window 120 units of 0.625 ms, passive, no duplicate filter, 10,000 ms, own address type 0; started in the first loop pass and again about every 10 s. Connected mode and the scan for the user were not recorded.

## 12. Loop, watchdogs, queues [E `normal-minute`]
- Loop pass: with the screen on 1 + 50 ms, with the screen off 20 + 50 ms = 70 ms in all 856 passes of the recorded minute. The running time of the code comes on top.
- In the recorded minute: 121 OpenTherm requests in a pattern that repeats every 1,000 ms (two per second, distances 332 to 668 ms), six AHT20 measurements, no write to the flash.
- `ha-mqtt` and `Telemetry`: every 250 ms, each pass feeds the watchdog.
- **Task watchdog:** 30,000 ms, idle tasks of both cores, `main`, `ha-mqtt`, `Telemetry`, and `OTA` during an update; panic at the end. `OT` is **not** watched.
- **Interrupt watchdog:** 800 ms with an interrupt, 1,600 ms with a reset (0x403758d0; 5 s until the scheduler runs, 0x42005514) [C].
- Queue of `OT`: 50 entries of 12 bytes. No other queue is created by the application at the start.

## 13. Storage and updates
Partitions, rollback and the update's rules: 05a, sections 2.4 and 7.

**Settings:** namespace `ot-thermostat`, one `nvs_commit` for **each value** (0x42012578; 03a, 4.2) [C]. On the first start only `mqttIdTopics` is written.

**Update by download** [E `ota-start`, `ota-failed`]: task `OTA` (8,192, priority 5, any core).
1. `OtaMark` = new version, commit, 1,000 ms wait. In this time `ha-mqtt` and `Telemetry` leave the watchdog and end; the cloud client is destroyed.
2. `esp_https_ota_begin` (time-out 10,000 ms, buffer 1,024 bytes, keep-alive, no bulk erase). Only then `OTA` joins the watchdog; it feeds it after every block.
3. **`main` feeds its own watchdog only when the progress changes.** Everything else goes on: screen, OpenTherm, sensors.
4. `OTA` leaves the watchdog, `esp_https_ota_finish`, `OtaMark` = empty, commit, 2,500 ms, `esp_restart`.

On a failure: `esp_https_ota_abort`, 2,500 ms, `esp_restart`. `OtaMark` is **not** changed, so the next start tries once more (05a, section 3, point 6). The flash writes inside `esp_https_ota` are not in the vectors.

**First start of a new image** [E `first-start-after-update`]: state "to be verified"; confirmed after 60 s.

## 14. Restart, crash, brown-out
**Restart from the web page** [E `restart`]: the request only sets a flag; after 700 ms (03c) `main` calls `esp_restart` at its next pass. Nothing is switched off before: not the backlight, not the boiler request; the STM32 is not told.

**What `esp_restart` does** [C 0x42004bdc, 0x40383a98]: shutdown handlers of the libraries (Wi-Fi among them [W]); RTC watchdog as a guard; second core stopped; reset of radio, timers, SPI flash unit, UART 0, DMA; then **only the CPUs are reset**.
GPIO levels and directions, the pin routing, the backlight's PWM and UART 1 therefore survive [W]. Consequences [E for the routing, else derived]:
- the backlight keeps its last value until the display task sets it to 0 (122 ms after the display task starts), while the pixel DMA has stopped;
- GPIO 13 stays high and GPIO 44 low, so the STM32 runs through a restart of the ESP32;
- pins 11 and 12 already belong to UART 1 when the panel code saves their routing.

**The start after it** [E `start-after-restart`] has the same calls as a cold start, except that `mqttIdTopics` is not written again. RTC memory from 0x50000000 is kept, and the integral with it, only if the reset reason is 3 (restart) or 6 (task watchdog); after every other reason it is cleared (0x420221c4).
So a panic or an interrupt watchdog clears it.

**Crash:** registers printed, core dump to its partition, restart (05a, section 6). The reason is handed over in an RTC register (0x600080c8) [C].

**Brown-out** [C 0x420071c0, data 0x3c16d9ef, handler 0x40376b60]: detector on, threshold step 7 (the lowest, about 2.4 V [W]), interrupt instead of a direct reset, flash and radio are switched off by hardware. The handler notes reason 9, stops the other core, prints one line and resets the **whole digital part**, so all pins go back to their
power-on state until the firmware sets them again: GPIO 13 and 44 float for that time, and what the STM32 does then depends on resistors on the board [?].

## 15. Open questions
Everything here needs the device; tests in `docs/bench-tests.md`.
1. [?] Real times of the start: UART set-up against panel commands (H1), first OpenTherm request (K53).
2. [?] What the STM32 does when it sees the panel's clock on its receiving line, and while GPIO 13 and 44 are not driven.
3. [?] Which touch controller the unit has, at which address it answers before its reset, and whether a GT911 keeps a short tap until the next poll (490 ms with the screen off).
4. [?] The content of the GT911's configuration, and what happens if it is not set to 480 x 480.
5. [?] Real share of light sleep, and whether anything but the listed locks prevents it.
6. [?] Whether creating the I2C bus inside a critical section can fail.
7. [?] Whether the panel type differs between units.
8. [?] Reset scope of `esp_restart` and brown-out level are taken from public IDF sources for this version, not measured.
9. [?] The free internal memory, and with it the time until H2 does harm.
10. [?] Whether frames that arrive in light sleep lose their first bytes, or the STM32 sends extra start bytes first (bench test B17). That GPIO 11 wakes the unit through its low-power register, and that removing the UART driver resets the threshold, is taken from public IDF sources.
11. [?] How often the settings cannot be opened on real units (3.1).
