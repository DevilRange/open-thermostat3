# Our MQTT messages against a real Home Assistant

Shows what the unit tests cannot: that Home Assistant understands the messages, sends commands as we expect them, and that a user who changes from the original firmware to ours (and back) keeps every entity.

    tests/homeassistant/run.sh                 # all parts, about 16 minutes
    tests/homeassistant/run.sh change holds    # only these
    OT3_HA_PROGRAM=FILE tests/homeassistant/run.sh   # with a ha_thermostat that was built from another core
    OT3_HA_OLD=FILE tests/homeassistant/run.sh update   # with the one of version 1.0.0; without it that version is imitated. FILE lies in this folder or under it: the box hides the rest

| Part | What |
|---|---|
| `recorded` | our program with every correction off sends the 74 announcements and the state of `specs/vectors/03-mqtt.json`; so it stands in for the original in the other parts |
| `change` | original -> ours -> original in four houses with other settings; the user has renamed, moved, hidden and disabled entities and uses them in an automation |
| `entities` | every entity: state, unit, class, digits, icon, availability; missing values, faults, boiler lost; thermostat, broker and Home Assistant restarted |
| `commands`, `holds` | every action of the interface, from calls, scripts and automations, with the bytes on the broker; boost, away and vacation (F09) |
| `moves` | "ID in topics" changed while running, entities that come and go, what is left after the way back |
| `update` | our version 1.0.0 -> this one -> original -> 1.0.0: what 1.0.0 had too much and the vendor's weather disappear, everything else stays the same with its names and areas. The link to the boiler: "off" without the boiler |
| `repairs` | history and statistics recorded before the change: no repair, no question to the user in any step |
| `outside` | the sensor for the substitute of the outside temperature: values, attribute, left over after the way back, removal |
| `load` | number and size of the messages |

`whole_unit.sh` is a run of its own, not a part of `run.sh`: the device image in the emulator with its real client, a boiler and a wired sensor that live (`living_boiler.py`), and the same Home Assistant. Three steps:

1. The announcements are complete; every entity shows what boiler, sensors and settings really have, and what the page of the unit shows (`real_unit.py`).
2. Every command for heating and hot water (not the display buttons) changes what the boiler is ordered to do, Home Assistant shows the new state and never jumps back (`whole_unit.py`).
3. A hold that is changed and ends by time, a clock from there on, the broker away, a power cut, the weekly schedule, Home Assistant restarted, the wired sensor silent, no more room temperature by MQTT (`failures.py`; about 45 minutes, because a pushed temperature counts for 16).

`whole_unit.sh schedule` only does the part with the weekly schedule. `whole_unit.sh exhaust` and `whole_unit.sh burner` do the features F02 and F05 (`features.py`); the image has to have them. `burner` takes about 35 minutes, because one rest of the burner is waited for until its end; the debugger lets the first full hour of its counts pass at once. `whole_unit.sh pushes 60` only pushes a room and an outside temperature every 3 seconds for 60 minutes and counts how often the unit calls one too old: never.

Needs `firmware/build.sh emulator` before; both through `tools/run/heavy.sh`. On a busy machine `OT3_PATIENCE=4 OT3_UNIT_SECONDS=6000`. Missing in the emulator: Bluetooth, internet weather, the Wi-Fi signal, TLS; a clock, which `time_server.py` gives it, and the built-in sensor, for which the debugger answers a while (`unit_in_gdb.py`).

`FAILED` is a finding about our messages; lines without `ok` are only information, also those about the original.

- `thermostat.cpp` is our core (session, commands, schedule with hold) that speaks lines on stdin and stdout; `lab.py` connects it to the broker with paho-mqtt. The client of the device (`firmware/components/network/mqtt`)
  is not part of this test. Neither are its timing (network, main loop) and a login that is refused.
- **Contained:** everything runs in a box (`bwrap`): no network but its own 127.0.0.1, the home folder is hidden, one folder can be written to (`.toolchain/homeassistant/run`). `start_home_assistant.py` leaves out the parts of
  Home Assistant that search the network or call servers. All names, logins and addresses are invented.

## Set-up
Once, in `.toolchain/homeassistant/` (about 1 GB), with `HOME`, `UV_CACHE_DIR` and `TMPDIR` set to folders in there:

1. `python3 -m venv venv`, then with `uv pip install --python venv/bin/python --only-binary :all: --no-binary pyric --no-binary pyturbojpeg --no-binary ha-ffmpeg -c venv/lib/python3.14/site-packages/homeassistant/package_constraints.txt`:
   `homeassistant==2026.12.4`, and what the used parts ask for in their `manifest.json`: `paho-mqtt aiohasupervisor home-assistant-frontend Pillow PyTurboJPEG ha-ffmpeg hassil home-assistant-intents mutagen cronsim securetar ifaddr
   psutil-home-assistant infrared-protocols rf-protocols gazetteer-matcher`, each in the version of the manifest.
2. `apt-get download mosquitto libmosquitto1 libcjson1 libdlt3 libwebsockets19t64 libwrap0`, each unpacked with `dpkg-deb -x` to `mosquitto/root`. Nothing is installed.
