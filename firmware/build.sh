#!/usr/bin/env bash
# Builds the device application. Before the first time: tools/setup.sh firmware. Usage: firmware/build.sh [compare|emulator|bluetooth|house|house-emulator|house-bluetooth|hanging-display] [--release] [ninja targets]
# `house` is the image for a thermostat, `compare` the one for comparing with the original; variant.sh says what they all are.
# Started alone it uses the whole computer and works until it is finished. Under tools/run/heavy.sh (which sets OT3_JOBS) a call works for at most OT3_STEP_SECONDS (110) and
# goes on where the last one stopped. Exit code 0: finished, 3: call again, else an error,
# also when an option is not the one that was wanted (options_report.py) or a size limit is broken (size_report.py), or an interrupt needs what is not in internal RAM (interrupt_check.py).
# `house --release` is the one way to build what is released: version.sh gives the number, or says why this working copy is no release.
# Result: firmware/build/<variant>/<program>.{elf,bin}; of a release also releases/<version>/ with everything that a crash report of it needs to be read.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
variant=${1:-compare}; [ $# -eq 0 ] || shift
kind=(); [ "${1:-}" != --release ] || { kind=(--release); shift; }
[ ${#kind[@]} -eq 0 ] || [ "$variant $#" = "house 0" ] || { echo "No release: only the whole variant house is released" >&2; exit 2; }
version=$("$here/version.sh" "${kind[@]}")   # stops here if this is no release
kept=${here%/*}/releases/$version
[ ${#kind[@]} -eq 0 ] || [ ! -e "$kept" ] || { echo "No release: $version has been built already, and a number is never used twice: $kept" >&2; exit 2; }
. "$here/variant.sh" "$variant"
if [ ${#kind[@]} -gt 0 ]; then   # the same commit gives the same bytes, in every folder and at any time
    [ "$(cat "$out.version" 2>/dev/null)" = "$version" ] || rm -rf "$out"   # nothing of an earlier build
    OT3_CACHE=0   # what the cache holds can come from another folder, and its debug information says which
    SOURCE_DATE_EPOCH=$(git -C "$here" log -1 --format=%ct)   # the compiler's __DATE__ and __TIME__
    EXTRA_CPPFLAGS="-fdebug-prefix-map=${here%/*}=/open-thermostat3 -fdebug-prefix-map=${IDF_PATH%/*}=/toolchain"   # the image holds the checksum of the ELF file
    export SOURCE_DATE_EPOCH EXTRA_CPPFLAGS
fi
cache=$toolchain/ccache/bin   # what was compiled before comes from the cache, also from another working copy; OT3_CACHE=0 compiles everything
if [ "${OT3_CACHE:-1}" = 1 ] && [ -x "$cache/ccache" ]; then
    export IDF_CCACHE_ENABLE=1 PATH="$cache:$PATH" CCACHE_BASEDIR="${here%/*}" CCACHE_NOHASHDIR=1
fi
mkdir -p "$here/build"
step_seconds=${OT3_STEP_SECONDS:-$([ -n "${OT3_JOBS:-}" ] && echo 110 || echo 0)}   # 0: no limit
jobs=${OT3_JOBS:-$(nproc)}; export CMAKE_BUILD_PARALLEL_LEVEL=$jobs   # the second one is for the bootloader, which is a build of its own
for entry in "${patches[@]}"; do
    "$here/patch_idf.sh" "$IDF_PATH" "${entry%% *}" "${entry#* }" "$OT3_PATCHED_COMPONENTS/${entry%% *}"
done
is_newer() { [ ! -f "$out/sdkconfig" ] || [ "$1" -nt "$out/sdkconfig" ]; }
IFS=';' read -ra files <<<"$defaults"
has_new=no; for file in "${files[@]}" "$here/variant.sh"; do ! is_newer "$file" || has_new=yes; done
if [ $has_new = yes ]; then
    rm -f "$out/sdkconfig" "$out/build.ninja"   # options changed: derive all of them again
fi
[ "$(cat "$out.version" 2>/dev/null)" = "$version" ] || echo "$version" >"$out.version"   # only then ninja configures again
if [ ! -f "$out/build.ninja" ]; then
    cmake -S "$here" -B "$out" -G Ninja -DIDF_TARGET=esp32s3 -DPYTHON_DEPS_CHECKED=1 -DESP_PLATFORM=1 "${switches[@]}" -DCCACHE_ENABLE="$IDF_CCACHE_ENABLE" \
        -DSDKCONFIG="$out/sdkconfig" -DSDKCONFIG_DEFAULTS="$defaults" >"$out.configure.log" 2>&1 || { tail -30 "$out.configure.log"; exit 1; }
fi
python -I "$here/options_report.py" "$out/sdkconfig" "${own_options[@]}"
[ "$step_seconds" != 0 ] || echo "building with $jobs jobs, progress: tail -f $out.log"
code=0; timeout "$step_seconds" ninja -C "$out" -k 0 -j "$jobs" "$@" >"$out.log" 2>&1 || code=$?
grep -h 'warning:' "$out.log" | head -20 || true   # after every step, because the next one writes a new log
[ $code != 124 ] || { echo "not finished: $(grep -oE '^\[[0-9]+/[0-9]+\]' "$out.log" | tail -1)"; exit 3; }
[ $code = 0 ] || { grep -E 'error:|undefined reference|CMake Error|overflowed' -A3 "$out.log" | cut -c1-300 | head -40; exit 1; }
if [ $for_emulator = OFF ] && grep -E '^CONFIG_BT_(CONTROLLER_DISABLED|NIMBLE_TRANSPORT_UART)=y' "$out/sdkconfig"; then
    echo "these options are for the emulator: the unit would have no Bluetooth" >&2; exit 1
fi
[ $# -eq 0 ] || { echo "finished: $variant"; exit 0; }
shown=$(python -I -c 'import sys; print(open(sys.argv[1], "rb").read(80)[48:].split(b"\0")[0].decode())' "${elf%.elf}.bin")   # esp_app_desc_t behind two headers
now=$("$here/version.sh" "${kind[@]}")
if [ "$shown" != "$now" ]; then
    echo "not finished: the program says $shown, but the working copy has changed since"; exit 3
fi
echo "finished: $variant, version $shown"
code=0   # both reports, also if the first one fails
python -I "$here/size_report.py" "$elf" || code=1        # above a limit of docs/resource-budget.md
python -I "$here/interrupt_check.py" "$elf" || code=1   # an interrupt that may come with the flash cache off needs what is not in internal RAM
[ $code = 0 ] && [ ${#kind[@]} -gt 0 ] || exit $code
rm -rf "$kept.new"; mkdir -p "$kept.new"
cp "${elf%.elf}".{bin,elf,map} "$out/sdkconfig" "$kept.new"
(cd "$kept.new" && sha256sum -- * >SHA256SUMS && chmod a-w -- *)
mv -T "$kept.new" "$kept"
echo "kept: $kept"
