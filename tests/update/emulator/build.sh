#!/usr/bin/env bash
# Builds the test program of this folder for the emulator, in steps like firmware/build.sh: exit code 3 = call again. Start it through tools/run/heavy.sh.
# OT3_IDF=5.5.7: with the ESP-IDF of the build for the house; run.py takes the same variable.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); top=$(cd "$here/../../.." && pwd)
root=$(dirname "$(git -C "$here" rev-parse --path-format=absolute --git-common-dir)")
. "$root/.toolchain/esp/env.sh"
export IDF_CCACHE_ENABLE=1 PATH="$root/.toolchain/ccache/bin:$PATH" CCACHE_BASEDIR="$top" CCACHE_NOHASHDIR=1 CMAKE_BUILD_PARALLEL_LEVEL=${OT3_JOBS:-1}
out=$top/build/update_emulator-${OT3_IDF:-5.5.5}; mkdir -p "$out"
if [ ! -f "$out/build.ninja" ] || [ "$here/sdkconfig.emulator" -nt "$out/sdkconfig" ]; then
    rm -f "$out/sdkconfig" "$out/build.ninja"
    cmake -S "$here" -B "$out" -G Ninja -DIDF_TARGET=esp32s3 -DPYTHON_DEPS_CHECKED=1 -DESP_PLATFORM=1 -DCCACHE_ENABLE=1 -DSDKCONFIG="$out/sdkconfig" \
        -DSDKCONFIG_DEFAULTS="$top/firmware/sdkconfig.defaults;$here/sdkconfig.emulator" >"$out/configure.log" 2>&1 || { tail -30 "$out/configure.log"; exit 1; }
fi
code=0; timeout "${OT3_STEP_SECONDS:-110}" ninja -C "$out" -k 0 -j "${OT3_JOBS:-1}" >"$out/build.log" 2>&1 || code=$?
[ $code != 124 ] || { echo "not finished: $(grep -oE '^\[[0-9]+/[0-9]+\]' "$out/build.log" | tail -1)"; exit 3; }
[ $code = 0 ] || { grep -E 'error:|undefined reference|CMake Error|overflowed' -A3 "$out/build.log" | cut -c1-300 | head -40; exit 1; }
echo finished; grep -h 'warning:' "$out/build.log" | head -20 || true
