# Bluetooth thermometers: what they really send

The sending side: which thermometer is sold, what it sends when, and where the original (and so ours) misses it. The formats byte by byte are in
`ble-thermometers.md`, what the original accepts in `specs/05b-sensors.md`, section 7. Packets to play back: `tests/data/ble/thermometers.json`.
Read 2026-12-30. IDs like [P12] are from `docs/sources.md`; new sources [N1] to [N9] are at the end. Nothing here was measured by us.

Marks: **S** read in the firmware's source, **A** published recording from the air, **R** report by a user or the vendor, **D** our conclusion.

## 1. What the vendor ships and recommends
| Fact | Source |
|---|---|
| The shop offers the thermostat with or without a "Xiaomi BLE Sensor" (LYWSD03MMC); without is the default | [V16] |
| The shipped one is paired beforehand and has the **stock firmware**; the thermostat connects every 2 minutes. Earlier ones had pvvx; given up because new thermometers are hard to flash | R [V01#33], 2025-10-25 |
| For flashing: pvvx **4.6**, format "PVVX (Custom)", AdFlags on, LongRange and LowRate off | R [V02#7], 2025-01 |
| Tested only with the LYWSD03MMC; do not add it to the Xiaomi app | R [V01#68], 2026-07 |

## 2. Which thermometer is found
| Thermometer | Sends | Original | Why |
|---|---|---|---|
| pvvx 3.4 to 4.6, new | custom format | yes | default of these versions, S |
| pvvx up to 3.1, new | atc1441, custom, Xiaomi, Xiaomi in turn, one per packet | yes, every 4th packet | S |
| **pvvx 4.7 to 5.9, new** (since commit 1ba0980, 2024-03-10) | **BTHome v2** | **no** | the default changed, S |
| **pvvx after an empty battery** | often BTHome v2 | **no** | all settings are lost: R, pvvx #585, versions 4.3 to 5.9, last report 2026-10; [V01#8] |
| **pvvx after an update to 5.8 or newer** | BTHome v2 | **no** | the update clears all settings, S and README |
| pvvx 6.0 (announced) | only BTHome v2 | no | the custom format is dropped, README and #846 |
| MJWSD07MMC with pvvx | only BTHome v2 | no | S |
| atc1441 firmware, or pvvx set to it | 17 bytes, 0.1 °C | no | S |
| encryption on, or LongRange on | other lengths; coded PHY | no | S |
| Stock, never added to the app | 21 bytes without a value | yes, by connection | A [N1] [N2] [N3] |
| **Stock, added to the app** | 19 bytes without a value, and 30 or 29 bytes encrypted | **no** | A [N1]; see below |

**This explains K70** ("scan finds nothing"): several gaps with the same effect. The vendor's own observation "4.6 and then newer works, newer from the start does not"
[V02#7] fits: an update up to 5.7 keeps the settings, a new installation starts with BTHome.

**Stock and added to the app (D):** the original wants 31 bytes with a 12-byte field. That is the 19-byte packet plus the 12 bytes of the name `LYWSD03MMC`. The name is sent as scan response
[N4], which only an active scan asks for, but the original scans passively. So the case the vendor meant to cover can hardly occur. No recording shows the 31 bytes in one packet for certain.

## 3. pvvx firmware [P12]
Commit 892142d of 2026-12-25 and the tags v3.1 to v5.9. Licence: a permission text like MIT, without a copyright line. All S unless marked.

| Subject | Fact |
|---|---|
| Interval | LYWSD03MMC: a packet every 2.5 s (plus 0 to 6 ms), a new measurement with every 4th = 10 s. Other models 2.5 or 5 s and 20 s. Can be set from 62.5 ms to 10 s, measurement at most every 250 s |
| Counter | +1 per **measurement**, not per packet; from 1 after a start. In between the same packet is repeated |
| Flags element `02 01 06` | on by default from 4.2; before that absent. 22 or 19 bytes in all; both are accepted |
| BTHome | packets 1 and 3 of a measurement carry temperature, humidity, battery %; 2 and 4 voltage and switch. Same counter |
| Battery % | 0 at 2200 mV; 100 at 3100 (old), 2900 (4.1 to 4.6), 3000 mV (now): the value can jump after an update |
| Battery empty | below 2.0 V: display "Lo", 2 minutes asleep (3 in newer versions), then a new start if at least 2.2 V are back. In the cold a coin cell sags, so this can come and go |
| Below -9.9 °C | the display shows L, the packets stay right |
| Connected | one connection; no packets during that time |
| **Sensor chip dead, up to 4.7** | **the last packet is repeated for ever, same counter.** Dead from the start: 0.00 °C, 0 % |
| Sensor chip dead, from 4.8 | packets with the name only: no value, so the thermostat notices |
| Offset | 4.7 changed how it is stored: an old offset is lost, the value can jump (D) |
| Trouble reported (R) | lost packets with ESP32 receivers (#328); single wrong values, mostly blamed on the receiver (#317, #442); units that freeze (#743) or drain the battery (B1.5, B1.6 from 2025: README, #664) |

**atc1441 firmware [P13], S:** a packet every 1.9 s, new data every 60 s (at once after a jump), counter +1 per update, no flags element.

**ble-repeater of the vendor [V11], S:** passes on each new counter once, for 1.5 s, under the thermometer's address. It does not repeat a dead thermometer for ever. It takes only 19-byte packets, so
AdFlags must be off, against the advice in section 1. The last value received goes out first: with several thermometers an older value can follow a newer one.

## 4. Stock firmware LYWSD03MMC
| Subject | Fact | Mark |
|---|---|---|
| Never added to the app | always the same packet: `020106 1116 95FE 3058 5B05 01 <address reversed> 280100` | A [N1] [N2] [N3] |
| Added to the app | mostly `020106 0F16 95FE 3058 5B05 <counter> <address> 08`; every 10 minutes or so a quick burst of the encrypted value, about 20 packets | A [N1] |
| Interval | 1.7 s; 2.1 s in version 2.1.1_0159 | R pvvx #36, #378 |
| Value by connection | characteristic ebe0ccc1, read and notify, no key: s16 0.01 °C, u8 %, u16 mV. A new value every 6 to 10 s | A [N3] [N5] |
| Read without notify | gives the value (`59092b9a0a` = 23.93 °C, 43 %, 2714 mV); one dump of 2020 shows `000000` | A [N6] [N7] |
| ebe0ccc4 "battery" | always 100; the original rightly uses the voltage | R [N8] |
| Connections | one at a time. Accepted only now and then in one careful report: 1 of 2 and 2 of 3 tries, up to 95 s | R [N3] |
| Battery | about 3 months when read every 5 minutes (estimate by pvvx, #50); weeks if read much more often than every 2 minutes [V01#33] | R |
| Versions | 1.0.0_0109 and 2.1.1_0159 are both read without a key [N3] [V01#99]. Newer ones need the app only for flashing (#602) | R |

Hardware: B1.4, B1.5, B1.6, B1.7, B1.9 and B2.0 differ in display and sensor chip; with pvvx they send the same (S), with stock firmware no difference was reported. All addresses in the reports read start with A4:C1:38.

## 5. Are our limits right?
| Rule (same in the original and ours) | Verdict |
|---|---|
| Age limit 90 to 480 s, 3 x average | right for pvvx: 90 s are 36 lost packets in a row, at the slowest setting still 9 |
| 240 s in connected mode, one read per 120 s | tight: a thermometer that refuses connections for 2 minutes counts as failed. Fits the reports of lost sensors [V01#45] |
| Loss counted by the counter | right: it counts lost measurements. With BTHome too |
| The age restarts with an **unchanged counter** | **wrong for a dead chip** (section 3). Up to 250 s without a new counter are normal |
| No plausible range | a correct packet with a wrong value is used at once |

Cases in which a wrong or old value steers the heating:

| No. | Case | Effect | Likely? |
|---|---|---|---|
| 1 | pvvx up to 4.7, chip dies while running | old value for ever, no fault shown; if it is below the target, the heating stays on | rare |
| 2 | the same, dead from the start; or a read of ebe0ccc1 that gives five zeros | 0.00 °C: heats | rare; five zeros were never seen, only three, which are refused |
| 3 | one wrong value in a correct packet | wrong for 10 s | rare |

## 6. Proposal
| No. | What | Effort | Risk |
|---|---|---|---|
| P1 | accept BTHome v2, not encrypted | about 60 lines in `sensors_ble_packet.cpp`, tests with the list | low: today these packets are ignored. The device list shows more entries (10 at most) |
| P2 | accept atc1441 | about 15 lines | low; only 0.1 °C resolution |
| P3 | 0.00 °C **and** 0 % humidity together = no value (packet and read) | one condition | very low: the two never occur together in a home |
| P4 | counter unchanged for more than 480 s = failed (packets only) | one time stamp | low: the longest legal pause is 250 s |
| P5 | connect also to stock thermometers added to the app (19 bytes, field 12) | one size | needs a try on hardware first: nobody has shown the read for this state |

P1 is worth it: every thermometer flashed today sends BTHome, and one with pvvx changes to it when its battery runs empty. P2 comes almost free with it.

**Telling the formats of one thermometer apart.** Only the first service data of a packet from the chosen address counts, as today:

| UUID | Data bytes after the UUID | Format |
|---|---|---|
| 0x181A | exactly 15 | custom, as today |
| 0x181A | exactly 13, and bytes 0 to 5 are the sender's address in normal order | atc1441 |
| 0xFCD2 | first byte: bits 5 to 7 = 2 and bit 0 = 0 | BTHome v2; objects in order, stop at the first unknown ID |
| anything else | | ignored, as today |

**Never two formats mixed:** custom is always taken, exactly as today. Another format is taken only if there is no value yet, or the last value has the same format, or the last value is older than the age limit.
A change of format counts like a new thermometer: the counter is taken over, nothing is counted as lost. A BTHome packet without a temperature changes nothing, above all not the age.

## 7. Open
- The sizes 31 and 12: which thermometer the vendor saw them on.
- Whether a stock thermometer that was added to the app answers the read without a key (P5).
- Whether five zeros can really be read right after connecting (case 2).
- MJWSD06MMC with stock firmware: "works but unstable" [V01#68]; no recordings found.

## 8. New sources
| ID | What |
|---|---|
| N1 | https://github.com/Magalex2x14/LYWSD03MMC-info, commit 62f7bf99 (2020-03-04), text and hcidump recording; no licence, facts only |
| N2 | https://github.com/AnthonyKNorman/Xiaomi_BLE_Temperature_Display_for_HA, README: scan output with two thermometers |
| N3 | https://github.com/LarsArtmann/SystemNix, `docs/services/home-assistant.md` (2026-12): one thermometer B1.4, stock 1.0.0_0109, watched for some days; no standard licence, facts only |
| N4 | https://github.com/kw123/pibeacon (`knownBeaconTags.json`) and https://github.com/BLESPloit/device-library (MIT, `products/lywsd03mmc`): the name as scan response |
| N5 | https://github.com/JsBergbau/MiTemperature2, commit f63f1220: values by notification |
| N6 | https://github.com/katurov/lywsd03mmc: log of 2024-02-04, read without notification |
| N7 | https://pretired.dazwilkin.com/posts/200417/: list of all characteristics with values, 2020-04 |
| N8 | https://github.com/keks51/lywsd03mmc-client, README: characteristics |
| N9 | Test packets from the air: Theengs decoder, ble_monitor [P14], xiaomi-ble [P15], Home Assistant core |
