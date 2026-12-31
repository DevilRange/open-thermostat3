# Architecture

How the parts work together, and [where to find what](#code-map). Details are in the specs.

```
 touchscreen UI   web/API   MQTT/HA          firmware/   ESP-IDF app: tasks, drivers, storage, network
        \            |        /
         +---- app state ----+               core/       portable C++, no ESP-IDF, never allocates
         | settings schedule |
         | control: pid, on/off, curve, hybrid -> flow setpoint -> limits -> CH on/off
         | opentherm: frames, polling, boiler model
         +-- stm32 link: framing, messages --+
                     | UART
                 STM32 (vendor firmware, unchanged) <-> boiler
```

- **core/** knows nothing about hardware. Time, sensor values and bytes are passed in; decisions and bytes come out. So the same
  code runs in unit tests, in the parity tests against the original, and on the device.
- 32-bit `float` in control code, with operations in the order the spec gives, because P1 means bit-identical where possible.
- C++20 (for `std::span`), no exceptions or RTTI, no global state, one module per spec. Rules: `coding-standard.md`.
- **firmware/** uses plain ESP-IDF 5.5, like the original (decision 0002).

## Code map
Most topics have three places: the rules in `core/`, what runs on the chip in `firmware/components/`, and unit tests. In `core/`, `pid` means `core/src/pid.cpp` with `core/include/ot3/pid.h`; in the column of tests, `burner_` means the files in `tests/unit/` that begin like that.

| Topic | Rules in `core/` | In `firmware/components/` | Tests | Read first |
|---|---|---|---|---|
| Heating control: PID, curve, constant | `controller`, `pid`, `heating_band`, `flow_limits` | `app/src/boiler_part`, `boiler_task` | `control_` | `specs/01` |
| Hybrid algorithm | `hybrid_*` | `app/src/hybrid_part` | `hybrid_` | `specs/04`, `04b` |
| Burner protection | `burner_*` | `app/src/burner_log` | `burner_` | `docs/features/F05` |
| Room and outside temperature | `room_side`, `settings_pass`, `sensor*`, `room_filter`, `outside_temperature` | `app/src/builtin_sensor_driver`, `board/src/aht20`, `bluetooth/` | `control_`, `sensors_` | `specs/05b` |
| Schedule, boost, away, vacation | `schedule*`, `room_schedule`, `hold*`, `optimum_start` | `app/src/plan_part` | `schedule`, `hold`, `boost` | `specs/03b` |
| Settings and their storage | `settings*`, `our_entries` | `app/src/settings_part`, `nvs_storage`, `own_area` | `settings_` | `specs/03a`, `docs/features/F11` |
| Link to the boiler (OpenTherm) | `boiler_side`, `ot_*` | `app/src/boiler_part` | `ot_`, `boiler_` | `specs/02` |
| Second chip (STM32) | `stm_*`, `chip_restart` | `board/src/stm_link`, `stm_boot_line`, `stm_updater`, `app/src/application_stm` | `stm_`, `chip_restart` | `specs/02`, `05e`; ours: F13, F15 |
| Home Assistant and MQTT | `mqtt_*` | `network/mqtt/` | `mqtt_` | `specs/03d` |
| Web server and its answers | `settings_config`, `json_*` | `network/server/`, `network/requests/` | `tests/network/` | `specs/03c` |
| Web page | - | `firmware/web/js/pages/`, `firmware/web/css/` | `tests/web/` | `specs/03e` |
| Touchscreen | - | `screen/src/`, `display/`, `app/src/screen_part` | `tests/screen/` | `specs/05c`, `05d` |
| Wi-Fi and first set-up | - | `network/wifi/`, `network/radio/` | `tests/network/` | `specs/05a` |
| Weather services | `weather_*` | `network/weather/` | `weather_` | `specs/05b` |
| Update from a file, trial, way back | `update/*` | `update/`, `app/src/update_part` | `update_`, `tests/update/` | `docs/features/F08` |
| Start, tasks, main loop | - | `app/src/application` | `tests/device/` | `specs/05a` |
| First installation by cable | - | `tools/install/` | `tests/install/` | `docs/switch.md` |

`tests/parity/` compares `core/` with recordings of the original (`specs/vectors/`), `tests/system/` runs it in simulated houses, and `tests/device/` runs the application on the PC with simulated hardware. Corrected faults of the original each have a switch in a `*deviations.h`.

### From the room temperature to the flame
1. **Main loop**, `app/src/application`: `room_side` reads the chosen sensor and the settings and hands over one consistent set of orders (`orders.h`).
2. **OpenTherm task**, `app/src/boiler_task`: `boiler_side` runs the `controller`. The algorithm gives a flow temperature, `flow_limits` cuts it, and `burner_protection` may hold the start back.
3. `ot_link` chooses the next OpenTherm message, `stm_frame` packs it, and `board/src/stm_link` sends it by UART to the STM32, which talks to the boiler.

### From a tap to a stored setting
The web page (`network/requests/save_requests`), MQTT (`network/mqtt/commands`) and the touchscreen (`app/src/screen_part`) all end in `settings_requests` or `settings_config`, which check the values. Only the main loop changes settings; other tasks ask it through `app/src/job_desk`.

## Safety rules
The specs and decisions refer to them by number.
- **S1** Lost, stale or impossible room temperature must lead to the configured fail-safe: heating off, or, if the user chose "keep heating on sensor failure", the fixed water temperature set for it.
- **S2** The setpoint sent to the boiler never exceeds the lowest of user maximum and the boiler's own limits, as in the original.
- **S3** A crash, hang or reboot must not leave a heating demand standing. Watchdogs on every task that matters.
- **S4** Nothing is written to a thermostat unless its user asks for it. The other firmware slot always keeps a known-good image.
- **S5** First runs on hardware are done with the boiler disconnected.
- **S6** A silent OpenTherm line must not be read by the boiler as a heat demand (some boilers treat a shorted or silent line as "on").

## How close to the original
- **P1 identical:** same outputs as the original's machine code for the same inputs, checked automatically: heating control, setpoint limits, OpenTherm frames, STM32 link, curve formulas.
- **P2 equivalent:** same behaviour seen from outside, differences written down: settings, HTTP, WebSocket, MQTT, schedule, sensors, look of the screen and the web page.
- **Left out:** the DIYLESS app, accounts, remote access and the vendor's update server.
