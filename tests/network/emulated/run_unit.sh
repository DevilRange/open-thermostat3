#!/usr/bin/env bash
# Starts the emulated unit with its web page and runs a command against it. Usage: run_unit.sh COMMAND [arguments]; "PORT" in them becomes the port.
#   tests/network/emulated/run_unit.sh python3 -I tests/network/emulated/web_check.py PORT
# OT3_VARIANT: emulator (default) or house-emulator, built before with firmware/build.sh. The console goes to firmware/build/unit.console. Start it through tools/run/heavy.sh.
# The debugger skips two waits that the emulator cannot end (calibrations of radio and clock) and then leaves, so the unit runs without it.
# OT3_EMULATOR: more options for the emulator, as in firmware/debug_emulator.sh.
# With OT3_GDB_SCRIPT=FILE it runs this script then and stays.
set -uo pipefail
# A network of its own: nobody else reaches the unit, and web_check.py may change how much the host buffers.
if [ -z "${OT3_OWN_NETWORK:-}" ]; then
    OT3_OWN_NETWORK=1 exec unshare --user --map-current-user --net --keep-caps -- "$0" "$@"
fi
ip link set lo up || exit 1
root=$(cd "$(dirname "$0")/../../.." && pwd)
common=$(git -C "$root" rev-parse --path-format=absolute --git-common-dir)
gdb=$(echo "$(dirname "$common")"/.toolchain/esp/tools/tools/xtensa-esp-elf-gdb/*/xtensa-esp-elf-gdb/bin/xtensa-esp32s3-elf-gdb)
variant=${OT3_VARIANT:-emulator}
elf=$(. "$root/firmware/variant.sh" "$variant"; echo "$elf") || exit 1
console=$root/firmware/build/unit.console
[ -f "$elf" ] || { echo "no image for the emulator: $elf" >&2; exit 1; }
free_port() { python3 -I -c 'import socket; s = socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1])'; }
web=$(free_port) debug=$(free_port)
[ -z "${OT3_FRAMES:-}" ] || { OT3_FRAMES_PORT=$(free_port); export OT3_FRAMES_PORT; }   # one more place in the unit's network (ipv6_check.py)
read -ra options <<<"${OT3_EMULATOR:-}"
OT3_WEB_PORT=$web "$root/firmware/emulate.sh" "$variant" "${OT3_UNIT_SECONDS:-900}" -gdb "tcp:127.0.0.1:$debug" -S "${options[@]}" >"$console" 2>&1 &
unit=$!
trap 'pkill -P $unit; kill $unit $debugger 2>/dev/null' EXIT
for _ in $(seq 60); do grep -q "Adding SPI flash" "$console" && break; sleep 0.5; done
then=(-ex detach); [ -z "${OT3_GDB_SCRIPT:-}" ] || then=(-ex "source $OT3_GDB_SCRIPT" -ex continue)
"$gdb" -nx -batch -ex 'set pagination off' -ex "target remote 127.0.0.1:$debug" \
    -ex "python import sys; sys.path.insert(0, '$root/tests/device'); from emulator_gdb import skip_endless_waits; skip_endless_waits(then_stop=True)" \
    -ex continue "${then[@]}" "$elf" >"$console.gdb" 2>&1 </dev/null &
debugger=$!
answers=0
for _ in $(seq 90); do curl -s -m 2 -o /dev/null "http://127.0.0.1:$web/login" && { answers=1; break; }; sleep 1; done
[ $answers = 1 ] || { echo "the web server does not answer; debugger and console:"; tail -n 5 "$console.gdb"; tail -n 10 "$console"; exit 1; } >&2
"${@//PORT/$web}"
