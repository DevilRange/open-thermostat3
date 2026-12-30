# How the parts of the thermostat are connected
What the original firmware 3.0.0 does with every link between the parts, and every oddity it works around. Written 2026-12-29.
Evidence: **[E]** original run in the emulator, **[C]** machine code with address, **[W]** public source, **[?]** assumption, repeated in section 7. Nothing here was measured on a thermostat.
Details and exact sequences: specs 02, 05a, 05b, 05c, 05e. "Ours" = the device program in `firmware/` on the branch `firmware`, which has not run on a thermostat yet.

## 1. Overview

```
 boiler ==OpenTherm, 2 wires==+            +--1-Wire "DQ"-- external DS18B20 (terminal +5V DQ -)
                              |            |
                           +--+------------+--+
   light sensor -----------|      STM32       |     5 V: USB-C, rear header or wall adapter
                           +--+--+-----+---+--+
                       RX  |  |TX    |NRST |BOOT0
                           |  |      |     |
             GPIO 12 ------+  |      13    44           <- 12 and 11 are shared:
             GPIO 11 ---------+                            UART to the STM32 AND command lines of the panel
              |   |
              |   |  clock, data                +-------------------+
              +---+--------------------------->-| panel ST7701 type |
             GPIO 1  select ------------------>-| 480 x 480         |
             GPIO 43 reset (open drain) ------>-|                   |
             GPIO 21,4,5,45 + 16 colour lines ->+-------------------+
             GPIO 46 PWM ---------------------->  backlight
  ESP32-S3
             GPIO 17 SDA, 18 SCL ---+---------->  touch GT911 (0x5D or 0x14) or FT6xxx (0x48)
                                    +---------->  AHT20 (0x38)
             GPIO 10, 38 ---------------------->  touch: interrupt and reset; which is which depends on the chip
             GPIO 19, 20 ---------------------->  USB-C: console and flashing
             inside the module ---------------->  flash (DIO, 80 MHz) and PSRAM (octal, 80 MHz)
```

The STM32 exists because the ESP32 has no free pins, and so that the ESP32 can sleep without disturbing OpenTherm [W, V02#2, V02#14].

## 2. Links

| Link | Pins | Bus, speed | Direction | Used by | Shared with |
|---|---|---|---|---|---|
| ESP32 to STM32 | 12 | UART 1, 200,000 baud, 8N1; 115,200 8E1 for its boot loader | out | task `OT`; web server's task during an update | panel clock |
| STM32 to ESP32 | 11, pull-up | the same | in | main loop | panel data |
| STM32 reset | 13, open drain | level | out | start, update only | - |
| STM32 BOOT0 | 44 | level, low = normal program | out | start, update only | default UART 0 pin |
| Panel, commands | 1 select, 12, 11 | by hand, 9 bits per word, no read-back | out | task `Display Setup`, then main loop at each wake | the UART |
| Panel, picture | 21, 4, 5, 45; blue 6 7 15 16 8; green 0 9 14 47 48 3; red 39 40 41 42 2 | RGB, 16.0 MHz, DMA from PSRAM | out | LCD unit | 0, 3, 45, 46 are strapping pins |
| Panel reset | 43, open drain | level | out | start, screen off | default UART 0 pin |
| Backlight | 46 | PWM 2,000 Hz, 9 bits | out | main loop, every pass | strapping pin |
| Touch, AHT20 | 17, 18, pull-ups on | I2C port 0, 400 kHz, glitch filter 7 | both | main loop; at the start `Display Setup` | each other |
| Touch interrupt and reset | GT911: 10 and 38. FT6xxx: 38 and 10 | level | both | start only, afterwards polled | - |
| Console | 19, 20 | USB Serial/JTAG | both | main loop | flashing |
| Boiler, external sensor, light | on the STM32 | OpenTherm, 1-Wire, analogue [?] | both | arrive as frames 5 and 3 | - |
| Buttons | "Boot" near the upper hole | GPIO 0 by the chip's design [?] | in | nothing in the firmware reads it [E: GPIO 0 is only ever set up as a colour line] | green line of the panel |

The original's own names for 11 and 12 are written from the STM32's side ("STM_TX" = 11, "STM_RX" = 12) [C 0x42029b00]. The open component does the same. That explains why older notes had the direction the wrong way round.

## 3. Order of switching on, and waits [E `cold-start`]

| Step | Wait | Why |
|---|---|---|
| 1. GPIO interrupt service | - | must exist before the first handler is added |
| 2. Panel reset low, high | 2 ms, 120 ms | data sheet: at least 10 µs; "sleep out" is forbidden for 120 ms after a reset if the panel was awake [W, ST7701S 1.4, table 9] |
| 3. I2C bus, search for the touch | 50 ms per address without answer | |
| 4. Backlight at 0, then picture bus running | 7 ms, 63 ms | data sheet: clock and sync at least 2 frames (30 ms) before "sleep out" [W, SLPOUT] |
| 5. Panel commands; between 0x11 and 0x29 | 119 ms | "sleep out" takes about 120 ms [W] |
| 6. Touch reset | GT911 166 ms; FT6xxx 510 ms | section 4, T |
| 7. First picture, then stored brightness | | nobody sees an empty picture |
| 8. GPIO 1 high, UART 1, GPIO 13 high, GPIO 44 low, wake-up sources | none | **runs beside 2 to 7 without any order**: B120 |
| 9. Power management (light sleep) on | | must come after 8, or the first sleep has no wake-up source |
| 10. Main loop: AHT20 | 20 ms if silent, 40 ms | data sheet: 20 ms to idle, 40 ms before the first status [W, AHT20 1.0, 5.1, 5.4] |
| 11. First frame to the STM32, 20 ms later the first OpenTherm word | | |

## 4. Oddities
"Kept" = our program does the same.

### Shared pins 11 and 12
| No. | What the original does | Probable reason | Without it | Ours |
|---|---|---|---|---|
| P1 | GPIO 1 (panel select) is driven high just before the UART is set up and excluded from the sleep settings [C 0x42010ad8] | else the panel takes UART bytes as commands. **Certain** from the wiring | corrupted picture, random panel settings | kept, and done under the lock |
| P2 | Before the panel's commands the state of both pins is saved (pin function, routing in and out, output enable) and put back afterwards [C 0x4204626c, 0x42046280] | gives the pins back to the UART, and at the first start **leaves GPIO 11 as an input**. `uart_set_pin` of ESP-IDF 5.5 does not switch an output off on the receiving pin [W] | ESP32 and STM32 both drive GPIO 11: no reception. This is most likely what the open component's workaround "reset both pins first" cures (section 5) | kept |
| P3 | Nothing orders the two uses: start, wake, update of the STM32 [C] [E] | oversight | dead link until the next restart (B120), lost answer at a wake, **STM32 without a program** (B112) | **fixed**: one lock, decision 23 |
| P4 | If the STM32 sends while the panel's commands run, both chips drive GPIO 11 | the hardware allows it, no software cure | one wrong panel byte is possible [?] | the wake waits for an open answer; frame 3 can still hit |
| P5 | "Screen off" is a reset pulse, not a command [C 0x42014fac]; the same pulse and list serve start and wake | the panel falls into sleep by itself after a reset [W]; no command lines needed, so no clash with the UART at switch-off | - | kept |
| P6 | At a wake the picture clock starts **after** the command list, at the start before it [C 0x42014f3c] | unknown; probably no intention | against the data sheet's 2 frames before "sleep out"; no fault known, the light is still off | kept |

### Link to the STM32
| No. | What the original does | Probable reason | Without it | Ours |
|---|---|---|---|---|
| S1 | Three wake-up helpers at once: UART after 3 edges, GPIO 11 low, and an interrupt on the falling edge that forbids sleep until the stop byte or for 10 ms [C 0x4202a280, 0x40377558] | the UART alone loses the byte that wakes the chip and all before it [W, ESP-IDF "UART wakeup"]; the lock keeps the rest of the frame | answers lost with the screen off | kept |
| S2 | GPIO 11 is first set to "wake on low level", then its interrupt type is changed to "falling edge" [C] | looks like a mistake, but is not: for pins 0 to 21 the wake level is stored a second time in the low-power part, which the second call does not touch [W, `gpio_wakeup_enable`] | the other way round the interrupt would fire without end while the line is low. **Do not tidy up** | kept, same order |
| S3 | A frame that starts while the ESP32 sleeps should lose its first bytes, and a frame without its start byte is dropped (spec 02, 4.3). The receiver accepts **several start bytes in a row** [E] | may be made for a STM32 that sends extra start bytes to wake the ESP32 [?] | if it does not send them, messages are lost with a dark screen; the 2 s time-out hides it | kept; **to be measured**, section 7 |
| S4 | Pull-up on GPIO 11 [C] | the line floats while the STM32 is in reset or without a program; low would wake the ESP32 without end | no light sleep, noise as bytes | kept |
| S5 | All pins are switched off in light sleep (ESP-IDF's protection against resets by static electricity) [C 0x420070e8]; exempt are 1, 11, 12, 17, 18, 43 | each exemption keeps one neighbour in its state: panel select, UART, I2C, panel reset | 43 floating: the panel can be reset in its sleep. **Not exempt: 13, 44, 38, 10.** STM32 reset, boot selection and touch reset then hang on resistors of the board or chip [?] | kept, the same six |
| S6 | GPIO 13 becomes an output before its level is set to high [C 0x4203967c] | oversight | after a power cut or brown-out the STM32 may get a reset pulse of about a microsecond; not after `esp_restart`, which keeps the level [W] (spec 02, 4.1) | kept |
| S7 | No reset of the STM32 at a start, although the open component does one | unknown. Effect: OpenTherm goes on during a restart, but a hanging STM32 survives it | see spec 02, section 9 | kept |
| S8 | GPIO 13 is open drain; the open component drives it both ways | the reset pin of an STM32 has a pull-up of its own and may be pulled low from inside [W] | two outputs against each other during an internal reset | kept |
| S9 | Sending: mutex 50 ms, lock against sleep, then **waits until the last bit is out** (at most 100 ms) [C 0x42029e98] | in light sleep the UART's clock stands still: a frame would be cut | torn frames | kept, 150 ms for the lines |
| S10 | Update: RTS set, boot pin high 10 ms before the reset, 500 + 500 ms after it, boot pin low **before** the first byte, "get ID" as second attempt if 0x7F gets no answer [E] | the second attempt helps if the boot loader is already synchronised: it answers a second 0x7F with an error | a second upload after a stopped one would fail | kept |
| S11 | After an update of the STM32 the UART is set up again, **but not its wake-up threshold** [E `stm32-update`] | oversight; removing the driver resets the unit's registers [W] | until the next restart only GPIO 11 wakes the ESP32. Harmless as long as S2 works | ours sets it again (B142) |
| S12 | The version answer of the STM32 (frame 2) goes to an empty function [C 0x42121448] | leftover | nothing shows which STM32 program is fitted | kept |

### Touch and I2C
| No. | What the original does | Probable reason | Without it | Ours |
|---|---|---|---|---|
| T1 | Two kinds of touch controller, found by address; **GPIO 10 and 38 change their roles** [C 0x42035b78, 0x42121ac4] | two panel suppliers. **Certain** | wrong role: no touch, or a controller held in reset | kept |
| T2 | GT911: whatever address it was found at, it is always started at **0x5D** [C 0x4201401c passes a constant] | after power-on its address depends on the level of GPIO 10, which nobody drives; the reset with GPIO 10 low makes it certain | with a search result of 0x14 and a start at 0x5D without the reset: no touch | kept: always 0x5D |
| T3 | GPIO 10 becomes an input **without** pull-up for the GT911, with pull-up for the FT6xxx [C] | Goodix: leave it floating [W, GT911 guide, 1] | with a pull-up the next reset may choose the other address | kept |
| T4 | 50 ms after releasing GPIO 10, then reset high once more and another 50 ms [E] | 50 ms are asked for before a configuration [W, 4.3]; the second half has no known reason | - | kept |
| T5 | The configuration is read and only checksum and "new" flag are written back [C 0x42035d10] | leftover of a library that also writes the resolution | a wrong resolution in the chip would not be corrected | kept |
| T6 | A failed start: 50 ms, bus reset, 50 ms, up to 6 times, then 5 s pause [C 0x42035e68] | a controller stopped in the middle of a byte holds SDA low; nine clocks free it | touch **and** built-in sensor dead until a power cut | kept |
| T7 | "Points taken" is written at every poll, also if there were none [C 0x42035f0c]. The guide asks for it only after a read of new points | unknown. Writing it after new points is a must: until then the GT911 gives no further ones [W, "polling"] | without the extra write nothing. With it a point that arrives between read and write is lost; the next follows within 20 ms | kept |
| T8 | The touch is polled, never by interrupt; 490 ms with a dark screen | GPIO 10 is not a wake-up source | a short tap may be missed (bench test B10) | kept |
| T9 | Glitch filter 7, internal pull-ups, both on one bus | the AHT20's manual says that **no other device should share its bus** and asks for outside pull-ups [W, 3.3]. The board does share it | disturbed values. No report known | kept |
| T10 | The bus is created on first use inside a critical section, with a second check, and an existing bus is taken over [C 0x420132e8] | two tasks may ask first | two owners of one port | not needed: one owner, made once |
| T11 | AHT20: silent, 20 ms, second probe, then 40 ms [C] | its power-up time | sensor missing after a cold start | kept |
| T12 | The bus reset (T6) and the AHT20 can only meet after the start, never during it, because the main loop waits for the display | - | - | kept |

### Panel, light, power
| No. | What the original does | Probable reason | Without it | Ours |
|---|---|---|---|---|
| L1 | 4 / 4 / 4 porches and 16 MHz; the open configuration uses 14 / 14 / 14 (vertical pulse 10) and 10 MHz | allowed are at least 2 and up to 30 MHz [W, tables 6 and "RGB interface"]. 66 frames a second against 37 | flicker or faint shifts at low rates [?] | kept |
| L2 | At every frame start an interrupt restarts the DMA behind the first 17 pixels [C 0x40377598] | known remedy of LovyanGFX against a picture that wanders sideways after a late memory access [W] | shifted picture until the next restart | kept, same library |
| L3 | Code and constants run from PSRAM [C]; the handler of the receive line is reached through a function that is not in fast memory [C 0x42029ac8] | only this makes a write to the flash harmless while the picture runs | crash or torn picture when settings are saved | kept, checked at compile time |
| L4 | The backlight's duty is written again at every pass | probably simplicity | - | kept |
| L5 | Sleep is forbidden while the screen is on (lock `display`) | the picture's clock and the PWM stop in light sleep | black flashes | kept |
| L6 | 240 MHz fixed, no lower clock, although light sleep is on | unknown | - | kept |
| L7 | After **each** received console byte no sleep for **60 s**; 10 s after a start [C 0x42027bb0] | the USB console is gone in light sleep | typing breaks off with a dark screen | console not built; open question there is hereby answered: 60 s, not 10 |
| L8 | Brown-out level at its lowest, about 2.4 V | ESP-IDF's default for this chip [W], so probably never chosen | - | kept |

## 5. Closed firmware against the vendor's open component and configuration

| Point | Closed 3.0.0 | Open (V05, V07) | Meaning |
|---|---|---|---|
| Pins 11 and 12 before the UART | saved and restored by the panel code | both pins reset first, "due to esp-idf issue 17459". Added 2025-08-31, removed 2026-01-24, **put back 2026-09-17** because of a fault of the contributor | the same trap from two sides. If our panel code ever changes, check P2 first |
| Reset of the STM32 at a start | none | wait 1 s, low, high, wait 1 s | S7: the open one cures a hanging STM32, but interrupts OpenTherm |
| Reset pin | open drain | push-pull | S8 |
| Light sleep | S1 to S5 | not handled at all | the open component gives no help for S3 |
| Waiting for an answer | 2,000 ms | 800 ms | spec 02 |
| Order of UART set-up | parameters, pins, driver; 256 bytes each way | driver, parameters, pins; larger receive buffer | the closed order leaves no moment with the driver on default pins |
| Panel timing | L1 | L1 | the open values are the safer choice if a picture shifts |
| Touch interrupt pin | T3 | pull-up for both kinds | against the GT911's guide, but it works for users |
| Touch controller | found by itself | chosen by hand, a comment names both | T1: both kinds were really sold |
| AHT20 | a value every 10 s | every 60 s | less self-heating with 60 s [?] |

## 6. Which facts of our program rest on this
Everything marked "kept" was compared by reading our source with the original's sequence; the sequences of start, touch, sensor and STM32 update are also equal call by call on the PC (firmware-build report). Light sleep, the interrupt and the DMA were only read.
Different on purpose: P3 (lock), S9 (150 ms for the lines, nothing sent without the lock), S11 (wake-up threshold set again, B142), T10 (one owner), and the AHT20 is added to the bus once (B121).

## 7. Open questions
1. [?] **S3: does the STM32 send extra bytes before a frame?** Logic analyser on GPIO 11, screen off, 10 min; and count "No OT response from STM" in the original's log with the screen on and off. This decides whether the link is healthy in light sleep.
2. [?] S5, S6: are there pull resistors at GPIO 13, 44 and 38? Can be measured with the unit without power.
3. [?] P4: level on GPIO 11 when both sides drive it (bench test B7).
4. [?] L1, light sensor's connection, function of the "Boot" button, self-heating by the sensor's rate: reasons derived, not proven.
5. Unknown without a guess: P6, S7, T7, L6, second half of T4.

Sources read for this page: ST7701S data sheet 1.4 (Sitronix, 2019), GT911 programming guide (Goodix), AHT20 technical manual 1.0 (Aosong), ESP-IDF 5.5.5 (UART, GPIO, sleep), V05 and V07 of `docs/sources.md`, ESP-IDF issue 17459.
