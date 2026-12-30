# F12 Bluetooth thermometers that the original does not find, and sensors that lie
Source: a hint (2026-12-30) to look at the thermometer that is shipped and its custom firmware. Facts and sources: `docs/research/bluetooth-thermometers.md`. Test packets: `tests/data/ble/thermometers.json`.
**Why:** the thermometer firmware pvvx sends the format BTHome v2 since version 4.7 (2024), the original reads only the older "custom" format. A thermometer that works today can disappear after an empty battery or an update, and then the heating has no room value. It is also the likely cause of the known
complaint "scan finds nothing" (K70).

| No. | Rule | Decision |
|---|---|---|
| 1 | **BTHome v2, not encrypted** (service data 0xFCD2, version 2) is read as well: temperature, humidity, battery | build |
| 2 | **0.00 °C together with 0 % humidity is no value** (sensor chip dead, or an empty read) | build; correction, own switch |
| 3 | **A thermometer that only repeats itself has failed,** but only if all points of rule 4 are met | build; correction, own switch. With F01 the built-in sensor then takes over |
| 4 | atc1441 format | not now: old firmware, few users, one more path to test |
| 5 | connecting to stock thermometers that were added to the Xiaomi app | only after a try on hardware |

## Rules
1. Telling formats apart: 0x181A with exactly 15 data bytes = custom, as in the original. 0xFCD2 with version 2 and the encryption bit clear = BTHome. Everything else is ignored as today.
2. **Never two formats of one thermometer mixed:** custom is always taken. BTHome only if there is no value yet, or the last value was BTHome too, or it is older than its age limit.
3. BTHome: walk through the objects by their known lengths; an unknown object ends the reading, what was read before it counts. No temperature in the packet: nothing changes, also not the age. Temperature in both resolutions of the standard; limits and rounding as for custom. A damaged or too short packet changes nothing.
4. **Repeating thermometer** (made stricter on 2026-12-30; first version: counter unchanged for 480 s). Failed only if ALL of this is true:
   - the counter of this thermometer has changed at least once since it was chosen or since our start, so it is one that counts. Self-made transmitters that always send the same counter work with the original and must go on working.
     Not covered: one that raises its counter only when a value changes. In a steady room it counts as failed after 30 minutes, until the next change. It would need an address that begins with
     a4:c1:38, so it is rare;
   - since then **30 minutes** without any change of counter, temperature, humidity and battery voltage, in every packet received;
   - at least 20 packets were received in this time, spread over all of it (none missing for more than 5 min), so that poor reception or a counter that has gone once around cannot look like it.
   One differing packet ends it at once, the thermometer is good again and the time starts anew. Only for packets, not for connected mode.
   Text: "The thermometer repeats the same values. Its sensor may be broken: take the battery out and put it in again."
   **Why 30 minutes:** a healthy one counts every 10 to 20 s, at the slowest setting every 250 s [source of pvvx], so this is seven times the longest pause. The value alone proves nothing: in a real room it often stands still for a quarter of an hour.
   **What waiting costs:** a value frozen below the target heats for 30 minutes longer. **What a false alarm would cost:** a working heating loses its sensor. Therefore the strict version.
5. Same address rule, age limits, loss counting, signal strength and scan list as today. The list holds 10; a thermometer that is chosen now or was chosen before keeps its place.
6. If a thermometer is found only through BTHome, the page shows it like any other. No new setting.

- **Off = as the original:** rules 2 and 3 of the table have their switches; with BTHome switched off every vector stays as it is.
- **Budget:** under 100 lines, no allocation, about 24 bytes of state.
- **Tests:** the packets of the list, all lengths 0 to 31 with random bytes (fuzz), both formats alternating, counter wrap from 255 to 0, thermometer restart (counter starts again), a transmitter with a fixed counter for a week (never failed), 250 s between measurements with every second packet lost (never failed), a constant room for a day, dead chip for hours, hand-over to the built-in sensor and back; then with the played radio in the emulator.
- Goes with the Bluetooth part of the device program. Side effects: more devices in the scan list; a thermometer that was "not found" before starts to steer the heating only if the user chooses it.
- **Impact note for BTHome (was B163):** when such a thermometer is in range or chosen. Changes: scan list; if chosen, a room value instead of a failure, and everything that uses it. With: B67, B132 (which one is chosen), B118, B161, F01. Equal again: no, the original never hears it.

## Switches and tests (built 2026-12-30)
Switches in `core/include/ot3/sensor_deviations.h`, all on. Test files without a folder are in `tests/unit/`; "device" is `tests/device/cases/bluetooth_lying_sensor_test.cpp`, through the Bluetooth
part of the device program.

| Rule | Code in `core/src/` | Switch | Tests |
|---|---|---|---|
| 1 formats | `sensors_ble_packet.cpp` | `reads_bthome` (B163) | `sensors_ble_bthome_test.cpp`: "BTHome: ignored if switched off, encrypted, of another version, or from another maker"; device: "a thermometer with BTHome is the room sensor …" |
| 2 never mixed | `BleThermometer::is_value`, `::receive` | the same | `sensors_ble_bthome_test.cpp`: "custom is always taken …", "both formats in turn for a day …", "BTHome after a read over a connection …", "a new address or a new choice …" |
| 3 objects | `sensors_ble_bthome.cpp` | the same | the same file: the cases that begin with "BTHome:" and name published examples, resolutions, battery values not told, unknown and cut objects, sizes |
| 4 repeating | `sensors_ble_repetition.cpp`, `BleThermometer::is_good` | `repeating_thermometer_fails` (B161) | `sensors_ble_repetition_test.cpp`: the cases with B161; `control_ble_failure_test.cpp`: hand-over to the built-in sensor and back, without F01, as the original; device: "the same packet for 30 minutes …", "a transmitter that always sends the same packet …" |
| 5 scan list | `sensors_ble_scan_list.cpp` | `reads_bthome` | `sensors_ble_bthome_test.cpp`: "scan list with BTHome, and a place for the chosen thermometer"; device: "… keeps its place in a full list" |
| 0.00 C with 0 % (table, no. 2) | `BleThermometer::is_value`, `::read_finished` | `empty_value_is_none` (B162) | `sensors_ble_repetition_test.cpp`: the cases with B162; `control_ble_failure_test.cpp`: "0.00 degrees and 0 % is no room to heat for"; device: "0.00 degrees with 0 % is no value …" |
| 6 page | - | - | in the network part: `repeats_itself()` becomes `thermometerRepeats` |

- **All switches off = the original:** the vector tests in `tests/parity/sensors/`, and the 24 played cases of `tests/data/ble/thermometers.json` in `sensors_played_thermometers_test.cpp`, which also names
  those that the fixes change: `bthome-new`, `zero-from-the-start` and `damaged`. `bluetooth_playback_test.cpp` plays them through the device program with the fixes on; there
  the read value 0.00 degrees with 0 % in `stock-odd-values` is none either.
- **Any bytes, any order:** `tests/fuzz/sensors_ble_fuzz.cpp`, with each switch on or off. No finding in 2,835,806 inputs.
- **Planted mistakes:** 39, names beginning with "F12" in `tests/mutants/sensors.txt`.
- **Battery:** with BTHome a value can be missing. `tells_battery_mv` and `tells_battery_percent` say so; MQTT sends `null` then. The screen's info page still shows 0.
- **Not done:** the played radio in the emulator; a real thermometer with BTHome.
- **Budget missed:** 263 lines of code in the core instead of under 100, most of them for reading BTHome. The state is 24 bytes, as planned.
- Read this way: "was chosen before" in rule 5 is the address that is chosen when the search begins.
