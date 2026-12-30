#!/usr/bin/env bash
# Updates of the whole firmware from a file, one after the other in one emulated unit that is never switched off. Usage: whole_updates.sh [how many, 5]
# Each one: upload, restart into the other slot, trial, confirmation; the settings must be the same before and after (whole_updates.py). A recorded boiler answers.
# OT3_VARIANT, built before with firmware/build.sh: house-bluetooth (default) has a played Bluetooth radio with the thermometer of the room in place of a console;
# house-emulator has the console and no radio. Results are in build/whole_updates. Start it through tools/run/heavy.sh, about 2 minutes for one update.
# OT3_BUSY=N: during update N an MQTT broker sends setpoints without a pause, a finger opens pages on the screen, and many other Bluetooth devices send (default 3).
# One thread for both cores: with two the emulator itself can crash while one core writes the flash and the other runs. One thread hides races of ours as well.
set -uo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd); export OT3_ROOT=$root
results=$root/build/whole_updates; rm -rf "$results"; mkdir -p "$results"
export OT3_VARIANT=${OT3_VARIANT:-house-bluetooth} OT3_BUSY=${OT3_BUSY:-3} OT3_BROKER_PORT=1883 OT3_FLAG=$results/busy
export OT3_FINGER_START=$OT3_BUSY OT3_GDB_SCRIPT=$root/tests/update/emulator/whole_restarts.py OT3_UNIT_SECONDS=${OT3_UNIT_SECONDS:-3000}
export OT3_EMULATOR="${OT3_EMULATOR--accel tcg,thread=single} -serial unix:$results/link,server=on,wait=off"
players=()
python3 -I "$root/tests/device/emulator_boiler.py" "$results/link" "$results/words" 2>"$results/boiler" & players+=($!)
if [[ $OT3_VARIANT == *bluetooth ]]; then
    export OT3_FIRST_SERIAL=unix:$results/radio,server=on,wait=off OT3_SETTINGS=$results/settings.csv
    address=$(python3 -I -c 'import json, sys; print(next(case["configured_address"] for case in json.load(open(sys.argv[1]))["cases"] if case["id"] == "custom-normal"))' \
        "$root/tests/data/ble/thermometers.json")
    printf '%s\n' key,type,encoding,value ot-thermostat,namespace,, tempSource,data,i32,2 chMode,data,string,heat "bleSensorAddr,data,string,$address" >"$OT3_SETTINGS"
    python3 -I "$root/tests/update/emulator/whole_radio.py" "$results/radio" "$results/air" "$OT3_FLAG" 2>"$results/player" & players+=($!)
fi
trap 'kill "${players[@]}" 2>/dev/null' EXIT
"$root/tests/network/emulated/run_unit.sh" python3 -I "$root/tests/update/emulator/whole_updates.py" PORT "${1:-5}"; code=$?
cp "$root/firmware/build/unit.console" "$results/console"; cp "$root/firmware/build/unit.console.gdb" "$results/debugger"
exit $code
