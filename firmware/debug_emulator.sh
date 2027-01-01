#!/usr/bin/env bash
# Runs a built image in the emulator under the debugger. Usage: firmware/debug_emulator.sh trace|picture|time_zones|start_memory|heap_guard|crash_part|crash_report|stacks|walk|pulses FILE [end in ms] [longest time in s]
#   trace     records the hardware calls (tests/device/emulator_trace.py); compare the file with tools/hw/compare_traces.py
#   picture   reads the frame buffer (tests/device/emulator_picture.py), after the touches in OT3_TAPS; compare it with tests/device/compare_pictures.py
#   time_zones  the page's time zones worked out by the device's own C library (tests/device/emulator_time_zones.py)
#   start_memory  whether the stacks of the start go back to the heap (tests/device/emulator_start_memory.py); with OT3_VARIANT=emulator and OT3_WEB_PORT
#   heap_guard  a block of the heap is damaged: the restart and its reason (tests/device/emulator_heap_guard.py); variant as above
#   crash_part  the part in OT3_CRASH crashes start after start: what the reduced start leaves out, the words to the boiler and the
#                writes to the flash (tests/device/emulator_crash_part.py, with more variables); variant as above
#   crash_report  a crash caused from outside after "end in ms"; FILE gets the report from the flash (tests/device/emulator_crash_report.py)
#   stacks    how deep the stacks of all tasks have gone at the end in ms, with a room that changes (tests/device/emulator_stacks.py); variant as above
#   walk      a finger on every page, then the same stacks (tests/device/emulator_walk.py); OT3_PULSE_EVERY=N restarts the second chip meanwhile; variant as above
#   pulses    200 restarts of the second chip: the free memory before and after, and the stacks (tests/device/emulator_pulses.py); variant as above
# OT3_BOILER: "recorded" connects the boiler of the recordings (tests/device/emulator_boiler.py), or that one with other values, such as "0=000a,25=2d80".
#   Its words and answers are in FILE.words.
# OT3_EMULATOR: more options for the emulator, such as "-accel tcg,thread=single": both cores in one thread, slower. Without it the emulator itself can crash while the flash is written, by a race of its threads.
# OT3_VARIANT: a variant of build.sh, compare if missing. The ones for the emulator also give the console in FILE.console. Start this through tools/run/heavy.sh.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
variant=${OT3_VARIANT:-compare}
. "$here/variant.sh" "$variant"
gdb=$(echo "$toolchain"/esp/tools/tools/xtensa-esp-elf-gdb/*/xtensa-esp-elf-gdb/bin/xtensa-esp32s3-elf-gdb)
script=$1; file=$2; end_ms=${3:-1000}; seconds=${4:-60}
port=$((20000 + RANDOM % 9000))
rm -f "$file" "$file.uart" "$file.words" "$file".start*.raw
boiler=(); [ -z "${OT3_BOILER:-}" ] || boiler=(-serial "unix:$file.uart,server=on,wait=off")
read -ra options <<<"${OT3_EMULATOR:-}"
"$here/emulate.sh" "$variant" "$seconds" "${boiler[@]}" "${options[@]}" -gdb "tcp:127.0.0.1:$port" -S >"$file.console" 2>&1 &
started=$!
trap 'kill $started 2>/dev/null || true; rm -f "$file.uart"' EXIT
if [ -n "${OT3_BOILER:-}" ]; then
    python3 -I "$here/../tests/device/emulator_boiler.py" "$file.uart" "$file.words" "${OT3_BOILER#recorded}" 2>"$file.boiler" &
    started="$started $!"
fi
for _ in $(seq 60); do grep -q "Adding SPI flash" "$file.console" && break; sleep 0.5; done
OT3_FILE=$file OT3_END_MS=$end_ms OT3_FLASH=$out/emulated_flash.bin timeout "$seconds" "$gdb" -nx -batch -ex 'set pagination off' -ex "target remote 127.0.0.1:$port" \
    -ex "source $here/../tests/device/emulator_$script.py" -ex continue -ex 'thread apply all backtrace 12' -ex kill "$elf" >"$file.gdb" 2>&1 || true
[ -s "$file" ] || { echo "nothing written, see $file.gdb" >&2; exit 1; }
[ "$script" != crash_part ] || grep '^end at' "$file" || { echo "not finished, or nothing has crashed: $(grep "^NO END" "$file" || tail -1 "$file")" >&2; exit 1; }
grep '^picture:\|^stack:\|^zones:' "$file.gdb" || wc -l "$file"
