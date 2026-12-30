# BLE thermometers: advertising formats

For whoever writes the decoder for Xiaomi-type thermometers (LYWSD03MMC and relatives) with custom or stock firmware. Facts cite IDs from
`docs/sources.md`. Read 2026-12-29. What the original firmware accepts is in specs/05b, not here.

All of these are passive broadcasts: no connection is needed, the values are in the "service data" of the advertising packet.

## 1. Overview
| Format | AD type, UUID (as sent, low byte first) | Encrypted? | Temperature | Used by |
|---|---|---|---|---|
| ATC1441 | 0x16, 0x181A (`1A 18`) | no | s16 **big-endian**, 0.1 C | atc1441 firmware [P13]; option in pvvx [P12] |
| pvvx custom | 0x16, 0x181A (`1A 18`) | no | s16 little-endian, 0.01 C | pvvx [P12] |
| pvvx "low security" variants of both | 0x16, 0x181A | AES-CCM | see 5 | pvvx [P12] |
| BTHome v2 | 0x16, 0xFCD2 (`D2 FC`) | optional | usually s16 LE, 0.01 C | pvvx **default** [P12], other makers [P09] |
| BTHome v1 (legacy) | 0x16, 0x181C (`1C 18`), encrypted 0x181E (`1E 18`) | optional | s16 LE, 0.01 C | older pvvx [P11, P12] |
| MiBeacon | 0x16, 0xFE95 (`95 FE`) | yes on the stock LYWSD03MMC | s16 LE, 0.1 C | stock firmware [P12, P14, P15] |

An advertising packet is a chain of elements: length byte (counts everything after itself), AD type, data. Walk the chain by length; do not assume a
fixed position. Some packets start with a flags element (`02 01 06`), ATC1441 packets do not [P13].

**What to support** (recommendation): BTHome v2 plain and encrypted, pvvx custom, ATC1441. The pvvx README announces that from version 6.0 (5.9 was current
when read) only BTHome v2 stays and the non-standard formats go [P12]. Stock MiBeacon needs the owner's key from the Xiaomi cloud and reports rarely (section 7).

## 2. Telling the 0x181A formats apart
Both use the same UUID and both start with a MAC; only the length differs [P12, P14]. "Total" includes the length byte itself.

| Length byte | Total | Format | MAC order |
|---|---|---|---|
| 0x10 | 17 | ATC1441 | normal (A4 C1 38 ...) |
| 0x12 | 19 | pvvx custom | reversed (... 38 C1 A4) |
| 0x0E | 15 | pvvx custom, encrypted | no MAC in the data |
| 0x0B | 12 | ATC, encrypted | no MAC in the data |

- pvvx leaves out the last byte (flags) on devices without trigger function, so 0x11 is possible for custom [P12 source]. Accept 0x11 and 0x12.
- The atc1441 README shows a length byte of 0x0E where its code sends 0x10 [P13]. The code is right.
- Compare the MAC inside the data with the sender address; if they differ, reject.

## 3. ATC1441 [P13]
| Offset after the UUID | Size | Field |
|---|---|---|
| 0 | 6 | MAC, normal order |
| 6 | 2 | temperature, s16 **big-endian**, 0.1 C |
| 8 | 1 | humidity, % |
| 9 | 1 | battery, % |
| 10 | 2 | battery, mV, u16 big-endian |
| 12 | 1 | packet counter |

Default interval of new data in the original firmware: about 1 minute [P13].

Example (published pvvx test vector [P12], decoded here): `10 16 1A18 A4C138AABBCC 00CE 33 43 0A6E C3` -> 20.6 C, 51 %, battery 67 %, 2670 mV, counter 195.

## 4. pvvx custom [P12]
| Offset after the UUID | Size | Field |
|---|---|---|
| 0 | 6 | MAC, reversed |
| 6 | 2 | temperature, s16 LE, 0.01 C |
| 8 | 2 | humidity, u16 LE, 0.01 % |
| 10 | 2 | battery, mV, u16 LE |
| 12 | 1 | battery, % |
| 13 | 1 | counter, changes with each new measurement |
| 14 | 1 | flags: bit 0 reed switch, 1 GPIO output level, 2 output controlled by trigger, 3 temperature trigger, 4 humidity trigger |

Example (published test vector [P12], decoded here): `12 16 1A18 CCBBAA38C1A4 6C07 FA13 D60A 52 09 0F` -> 19.00 C, 51.14 %, 2774 mV, 82 %, counter 9, flags 0x0F.

## 5. pvvx encrypted variants of 3 and 4 [P12]
Low priority: rarely used, and BTHome does the same job better.

Layout: UUID, counter (1 byte), cipher text, 4-byte MIC. AES-128-CCM, additional data `11`, nonce 11 bytes = reversed MAC (6) + the first five bytes of the
element (length, `16`, `1A`, `18`, counter).

| Variant | Clear text |
|---|---|
| custom | s16 LE 0.01 C; u16 LE 0.01 %; u8 battery %; u8 flags |
| atc | u8 temperature = raw / 2 - 40 C; u8 humidity, 0.5 %; u8 battery % in bits 0-6, bit 7 trigger |

Test vectors [P12] with MAC A4:C1:38:AA:BB:CC, key 16 x `AA`; MIC verified here:
- `0E161A18BD86C53FFAB900C1515859` -> clear text `6C07F913510F` = 19.00 C, 51.13 %, 81 %, flags 0x0F
- `0B161A18BDE9B75DB856F303` -> `7632D6` = 19.0 C, 25.0 %, 86 %, trigger 1

The counter is one byte, so a recorded packet becomes acceptable again after 256 measurements: weak protection.

## 6. BTHome
### 6.1 Version 2, plain [P09]
Element: length, `16`, `D2 FC`, device-information byte, then objects. Device information: bit 0 encrypted, bit 2 sends only on events, bits 5-7 version (2).
So `40` = plain, `41` = encrypted, `44` = plain and event-driven.

An object is an ID byte followed by a value of fixed size, little-endian. IDs come in ascending order. **A receiver that meets an unknown ID must stop there**, because
it does not know the length; what came before stays valid. The same ID may occur more than once (second sensor).

| ID | Field | Type | Factor |
|---|---|---|---|
| 0x00 | packet counter | u8 | 1 |
| 0x01 | battery | u8 | 1 % |
| 0x02 | temperature | s16 | 0.01 C |
| 0x45 | temperature | s16 | 0.1 C |
| 0x57 | temperature | s8 | 1 C |
| 0x58 | temperature | s8 | 0.35 C |
| 0x03 | humidity | u16 | 0.01 % |
| 0x2E | humidity | u8 | 1 % |
| 0x0C | voltage | u16 | 0.001 V |
| 0x10 | power on/off | u8 | 0 or 1 |
| 0x11 | opening | u8 | 0 or 1 |

To skip objects we do not use, the decoder needs the lengths of all IDs: take the full table from [P09] when implementing.

Example from the BTHome documentation [P09]: `0A 16 D2FC 40 02 C409 03 BF13` -> 25.00 C, 50.55 %.

**pvvx sends two alternating packets** [P12]: one with counter, battery %, temperature, humidity; the other with counter, voltage and switch states. A packet without
a temperature is normal and must neither be an error nor refresh the age of the last temperature.
Test vectors [P12]: `0E16D2FC4000D60150028007038A13` -> counter 214, 80 %, 19.20 C, 50.02 %; `0B16D2FC4000D90CD10A1000` -> counter 217, 2.769 V, power 0.

### 6.2 Version 2, encrypted [P10]
Layout: UUID, information byte, cipher text, counter (4 bytes LE), MIC (4 bytes). AES-128-CCM, no additional data, nonce 13 bytes = MAC in **normal** order (6) + `D2 FC` +
information byte + counter (4, as sent).

Example from the BTHome documentation [P10], verified here: key `231d39c1d7cc1ab1aee224cd096db932`, MAC 54:48:E6:8F:80:A5, service data
`D2FC 41 E445F3C9962B 33221100 6C7C4519` -> clear text `02CA0903BF13` = 25.06 C, 50.55 %.
Second vector [P12] (MAC and key as in section 5): `1416D2FC4195B0EFDA789DD953B02600009341626F` -> `0150028007034E18` = 80 %, 19.20 C, 62.22 %, counter 9904.

Rules for receivers in the documentation [P10]: accept only a counter higher than the last one, and once a key is set for a device, ignore its unencrypted packets.

### 6.3 Version 1 (legacy) [P11]
UUID 0x181C plain, 0x181E encrypted. Each object has a header byte (bits 0-4 length of what follows, bits 5-7 type: 0 unsigned, 1 signed, 2 float, 3 string, 4 MAC),
then the object ID, then the value, little-endian. IDs as in version 2 for the basic values.
Encrypted: cipher text, counter (4), MIC (4); nonce 12 bytes = MAC + UUID as sent + counter; additional data `11`.

Example from the documentation [P11]: `0B 16 1C18 23 02 C409 03 03 BF13` -> 25.00 C, 50.55 %.
Encrypted vector [P12], verified here (MAC and key as in section 5): `16161E188393DBA2554CD804BEAB78CFB300007D6A1CD2` -> `2302840303038813020157` = 9.00 C, 50.00 %, 87 %.

## 7. Stock firmware: MiBeacon, overview [P12, P14, P15]
Element: `16`, `95 FE`, frame control (u16 LE), product ID (u16 LE; LYWSD03MMC = 0x055B), frame counter (u8), then depending on frame control: MAC reversed (6), capability,
object, and when encrypted an extended counter (3) and MIC (4).

Frame control bits: 3 encrypted, 4 MAC present, 5 capability present, 6 object present, 7 mesh, 10-11 authentication mode, 12-15 version.
Object: ID u16 LE, length u8, data.

| Object | Data |
|---|---|
| 0x1004 | temperature s16, 0.1 C |
| 0x1006 | humidity u16, 0.1 % |
| 0x100A | battery u8, % |
| 0x100D | temperature s16 and humidity u16, 0.1 |

Newer models use other IDs with floats (0x4C01, 0x4C08 and others) [P12, P15]. Encryption (version 4 and 5): AES-128-CCM, additional data `11`, nonce 12 bytes = reversed MAC +
product ID + frame counter + extended counter, all as sent.

Vectors: `151695FE50585B051BCCBBAA38C1A40D1004BE000002` -> 19.0 C, 51.2 % (plain, [P12]). `1A1695FE58585B05F4CCBBAA38C1A413DF92A81CB30000ACC46FDA` -> `041002BE00` = 19.0 C (encrypted, [P12],
verified here).

**Interval: about once every 10 minutes for temperature and humidity, about hourly for battery** [P14; same in P16]. No statement by Xiaomi was found. Values can therefore be
10 minutes or older without any fault, which is slow for heating control and collides with a short "sensor lost" timeout.

## 8. Intervals
| Firmware | Advertises | New measurement | Source |
|---|---|---|---|
| pvvx, LYWSD03MMC | every 2.5 s | every 10 s | [P12] |
| pvvx, some other models | 2.5 or 5 s | 10 or 20 s | [P12] |
| atc1441 | not checked | about 60 s | [P13] |
| stock | not found | about 10 min | [P14, P16] |

The user can change the pvvx and atc1441 values in the flasher page [P12, P14], so timeouts must not rely on the defaults.

## 9. Requirements for our receiver
Our recommendations, derived from the above and from safety requirement S1:
1. Compute the age of the temperature from packets that **contain a temperature**, not from any packet of that sender.
2. The same measurement is repeated in several packets. A counter that stays the same means "still alive, same value"; decide in the spec whether that refreshes the age.
   A sensor whose counter never changes for a long time is suspicious.
3. Reject values outside a sane range (the sensor's own limits are well inside -40..85 C) and packets whose lengths do not add up.
4. BLE broadcasts can be forged by anyone in range, and the BTHome documentation itself warns against use for safety purposes [P10]. So a sensor must
   never be able to lift the flow temperature limit; and offer keys: with a key set, accept only encrypted packets with a rising counter.
   After a restart the last counter is unknown: accept the first valid one. A battery change may reset the sensor's counter; allow a lower one after a long silence.
5. Log the format and length of rejected packets from the configured address: it saves hours when a new firmware changes the format.
6. Scan settings and Wi-Fi sharing: see ESP-IDF's guide on coexistence.

## 10. Uncertain or not checked
- The vectors come from the test code in the pvvx repository (state of 2026-12-25); older firmware releases were not compared.
- The pvvx README advises against ESP32 receivers: it says they miss many packets, and drain the sensors' batteries when they *connect* [P12]. That is its author's
  opinion, not measured here. We only listen, so batteries are not affected; missed packets are expected and the age limit must allow for them.
- The reference decoder [P15] reports whole degrees for one encrypted stock vector (46 instead of 46.7); the reason is unknown, our decoding follows the format.
- Bluetooth 5 variants (extended advertising, coded PHY), which pvvx can send, are not covered. The default is ordinary advertising.
