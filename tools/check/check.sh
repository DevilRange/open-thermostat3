#!/bin/bash
# The quality gate. Usage: check.sh [step...]; without arguments it runs every step. Code is accepted only if it prints "GATE PASSED".
set -uo pipefail
cd "$(dirname "$0")/../.."
tools="${OT3_CHECK_TOOLS:-$PWD/.toolchain/check/bin}"
out="${OT3_CHECK_OUT:-$PWD/build/check}"
fuzz_seconds="${OT3_FUZZ_SECONDS:-15}"
all_steps=(format rules web install gcc clang threads esp32 noheap tidy cppcheck fuzz coverage)
mkdir -p "$out"

own_files() { find core firmware tests -name build -prune -o -type f \( -name '*.cpp' -o -name '*.h' \) -print; }

# What was compiled before with the same source, headers, options and compiler comes from the cache, also from another working copy. OT3_CACHE=0 compiles everything.
cache=$tools/../../ccache/bin/ccache; [ "${OT3_CACHE:-1}" = 1 ] && [ -x "$cache" ] || cache=
export CCACHE_BASEDIR="$PWD" CCACHE_NOHASHDIR=1

# build NAME COMPILER FLAGS [cmake options]: warnings are errors
build() {
    local name=$1 compiler=$2 flags=$3
    shift 3
    cmake -S . -B "$out/$name" -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER="$compiler" -DCMAKE_CXX_FLAGS="$flags" \
        -DCMAKE_C_COMPILER_LAUNCHER="$cache" -DCMAKE_CXX_COMPILER_LAUNCHER="$cache" "$@" &&
        cmake --build "$out/$name"
}

sanitize='-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all'
export ASAN_OPTIONS=detect_leaks=1:detect_stack_use_after_return=1:strict_string_checks=1

step_format() { own_files | xargs "$tools/clang-format" --dry-run --Werror; }
step_rules() { python3 -I tools/check/rules.py . && { [ ! -f tools/check/bug_list.py ] || python3 -I tools/check/bug_list.py .; } && python3 -I tools/check/empty_places.py . &&
               python3 -I tools/check/mutate.py --found; }
step_web() { [ ! -d firmware/web ] || tests/web/run.sh --no-browser; }   # the web page: syntax, rules, size, unit tests; needs node
step_install() { (cd tests/install && python3 -m unittest); }   # the tool for the first installation, on a flash in memory; needs neither esptool nor a device
# The screen (firmware/components/screen with LVGL) is part of the two compiler steps and of tidy; the other steps look at core/ only and need no LVGL.
# selftest.py switches it off, because it plants its faults in core/.
screen="${OT3_CHECK_SCREEN:-ON}"
# Unit tests, one program per folder in tests/parity/, the simulated house, the screen, the device application on simulated hardware. They run side by side, each with its own
# output in one piece. A program that is missing is a failure.
run_tests() {
    local dir=$out/$1 folder
    {
        [ ! -d tests/system ] || each_case "$dir/system_tests"
        for folder in tests/parity/*/; do [ ! -d "$folder" ] || each_case "$dir/parity/parity_$(basename "$folder")"; done
        printf '%s\n' "$dir/unit_tests" "$dir/tests/network/network_tests" "$dir/tests/update/update_request_tests"
        # The update from a file on ESP-IDF's own code; it needs the tool chain.
        if [ -x "$dir/tests/update/update_tests" ]; then echo "$dir/tests/update/update_tests"; else echo "left out: update_tests, ESP-IDF not found" >&2; fi
        # The hardware calls of our device program against the recordings of the original's (specs/vectors/05e-*.json).
        if [ "$screen" = OFF ]; then echo "left out: hardware calls against the original's, built without the screen" >&2; else echo "python3 -I tests/device/compare.py $dir/tests/device/device_trace"; fi
        [ "$screen" = OFF ] || printf '%s\n' "$dir/tests/device/device_tests" "$dir/tests/screen/screen_tests" "$dir/tests/screen/screen_states specs/vectors/05d-pages.json --details"
    } | xargs -P "${OT3_JOBS:-4}" -d '\n' -I{} bash -c 'log=$(mktemp) && { {} >"$log" 2>&1; code=$?; flock "$0" cat "$log"; rm "$log"; [ $code = 0 ] || echo "FAILED with $code: {}"; exit $code; }' "$dir"
}
# The test cases of a slow program as commands of their own; the whole program if they cannot be counted.
each_case() {
    local count case
    count=$("$1" --count --no-colors 2>/dev/null | sed -n 's/.*passing the current filters: \([0-9]*\)$/\1/p')
    [ "${count:-0}" -gt 0 ] || { echo "$1"; return; }
    for ((case = 1; case <= count; case++)); do echo "$1 --first=$case --last=$case"; done
}
step_gcc() { build gcc g++ "$sanitize" -DOT3_SCREEN="$screen" && run_tests gcc; }
step_clang() { build clang clang++ "$sanitize" -DOT3_SCREEN="$screen" && run_tests clang; }

# core/ with the types of the device, where int32_t is long, and with both of its compilers: the one of the comparison build and the one of the build for the
# house (decision 0004). Compiles only, nothing is linked or run.
step_esp32() {
    local environment=$tools/../../esp/env.sh version compiler
    [ -f "$environment" ] || { echo "left out, no ESP32 compiler"; return 0; }
    for version in 5.5.5 5.5.7; do
        compiler=$(OT3_IDF=$version && . "$environment" && echo "$esp/tools/tools/xtensa-esp-elf/$ot3_gcc/xtensa-esp-elf/bin/xtensa-esp32s3-elf-g++") || return 1
        [ -x "$compiler" ] || { echo "error: the compiler of ESP-IDF $version is missing: $compiler"; return 1; }
        cmake -S . -B "$out/esp32-$version" -G Ninja -DCMAKE_SYSTEM_NAME=Generic -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
            -DCMAKE_CXX_COMPILER="$compiler" -DCMAKE_CXX_FLAGS='-Os -mlongcalls' \
            -DCMAKE_C_COMPILER_LAUNCHER="$cache" -DCMAKE_CXX_COMPILER_LAUNCHER="$cache" -DOT3_SCREEN=OFF &&
            cmake --build "$out/esp32-$version" --target core || return 1
    done
}

# What the tasks of the device application share, on real threads that run at the same time. Cannot be combined with the other sanitizers.
step_threads() {
    [ "$screen" != OFF ] || return 0
    cmake -S . -B "$out/threads" -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=g++ -DCMAKE_CXX_FLAGS='-O1 -g -fsanitize=thread' \
        -DCMAKE_C_COMPILER_LAUNCHER="$cache" -DCMAKE_CXX_COMPILER_LAUNCHER="$cache" -DOT3_SCREEN=ON &&
        cmake --build "$out/threads" --target device_threads && TSAN_OPTIONS=halt_on_error=1 "$out/threads/tests/device/device_threads"
}

# core/ must not be able to allocate: its library may not refer to any allocation function.
# Without optimisation, because the optimiser can remove an allocation here and keep it on the device.
# Nor to std::to_chars and std::from_chars for float and double: 155 and 54 KB of flash; ot3/number_text.h does it with 3.
step_noheap() {
    build noheap g++ '-O0' --fresh && [ -s "$out/noheap/libcore.a" ] || return 1
    ! nm -C --undefined-only "$out/noheap/libcore.a" |
        grep -E ' (operator (new|delete)|(__cxa_)?(malloc|calloc|realloc|free|strdup|guard_acquire|atexit)\b|std::(to|from)_chars\(.*(float|double))'
}

step_tidy() {
    build tidy clang++ '-O0' -DOT3_SCREEN="$screen" >"$out/tidy-build.log" || { cat "$out/tidy-build.log"; return 1; }
    sources_to_tidy | xargs -r -P "${OT3_JOBS:-8}" -n 1 "$tools/clang-tidy" -p "$out/tidy" --quiet
}
# All sources. For builders, with OT3_CHANGED=1: those that differ from main and those that include a header that differs. Without it all are checked.
sources_to_tidy() {
    local all changed headers
    all=$(find core firmware -name build -prune -o -name '*.cpp' -print)
    [ "${OT3_CHANGED:-0}" = 1 ] || { echo "$all"; return; }
    changed=$(git diff --name-only --diff-filter=d "$(git merge-base main HEAD)"; git ls-files --others --exclude-standard)
    headers=$(echo "$changed" | sed -n 's#.*/\([^/]*\)\.h$#[/"]\1[.]h"#p')
    { echo "$all" | grep -xF "$changed"; [ -z "$headers" ] || echo "$all" | xargs grep -lE "$headers"; } | sort -u || true
}

step_cppcheck() {
    "$tools/cppcheck" --std=c++20 --enable=warning,style,performance,portability --inconclusive --error-exitcode=1 --quiet \
        --suppress=unusedFunction --inline-suppr -I core/include core/src
}

# Every target counts how often it gets to what it is there for (tests/fuzz/accepted.h): one whose inputs are all refused finds nothing and looks as good as the
# others. First only its samples in tests/fuzz/samples/<target>/, which have to get to every place; whether chance gets there differs from run to run. Then the
# random input, which begins with the samples. The number of the random sequence is in the log: with -seed=<number> the same inputs come again.
step_fuzz() {
    local targets code uncounted
    targets=$(find tests/fuzz -name '*.cpp' -exec basename {} .cpp \;)
    [ -n "$targets" ] || { echo "no fuzz targets"; return 0; }
    build fuzz clang++ "$sanitize -fsanitize=fuzzer-no-link" -DOT3_FUZZ=ON || return 1
    echo "$targets" | SAMPLES=$PWD/tests/fuzz/samples xargs -P "${OT3_JOBS:-8}" -I{} bash -c '
        cd "$1" && samples=$(find "$SAMPLES/$0" -type f 2>/dev/null | sort | paste -sd,) seed=$((RANDOM * 32768 + RANDOM + 1))
        run() { "./$0" "$@" -timeout=5 -rss_limit_mb=512 -verbosity=0 ${samples:+"-seed_inputs=$samples"} 2>&1; }
        said=$(OT3_FUZZ_COUNTS=1 run -runs=0) || { echo "$said" | sed "s/^/$0: error, only the samples: /"; exit 1; }
        said=$(run -max_total_time="$2" -seed=$seed); code=$?
        echo "$0: seed $seed"
        echo "$said" | sed "s/^/$0: /"; exit $code' {} "$out/fuzz" "$fuzz_seconds"
    code=$?
    uncounted=$(grep -LE 'count_if\(|Nothing is refused here' tests/fuzz/*.cpp)
    [ -z "$uncounted" ] || { echo "error: counts no accepted inputs and does not say why:" $uncounted; return 1; }
    return $code
}

# Notes of the compiler for a source file that no longer exists would count as code without a test.
drop_notes_of_deleted_sources() {
    local note source
    find "$out/coverage" \( -path '*.dir/core/*' -o -path '*.dir/tests/*' \) -name '*.gcno' | while read -r note; do
        source=${note##*.dir/}
        [ -e "${source%.gcno}" ] || rm -f "$note"
    done
}

# Only what runs here counts: a template of core/ that another program uses with a type of its own is not run here.
step_coverage() {
    build coverage g++ '-O0 -g --coverage' && find "$out/coverage" -name '*.gcda' -delete && drop_notes_of_deleted_sources && "$out/coverage/unit_tests" &&
        "$tools/gcovr" --root . --object-directory "$out/coverage" --filter 'core/' --exclude-throw-branches \
            --fail-under-line 100 --fail-under-branch 95 --txt-metric branch \
            "$out/coverage/CMakeFiles/core.dir" "$out/coverage/CMakeFiles/unit_tests.dir"
}

steps=("$@")
[ $# -gt 0 ] || steps=("${all_steps[@]}")
[ $# -gt 0 ] || [ "${OT3_CHANGED:-0}" = 0 ] || { echo "OT3_CHANGED is for single steps; the full gate checks everything"; exit 2; }
declare -A pids
code=$(git describe --always --dirty --abbrev=10 --exclude="*" 2>/dev/null || echo unknown)   # commit, "-dirty" with uncommitted changes
for step in "${steps[@]}"; do
    [[ " ${all_steps[*]} " == *" $step "* ]] || { echo "unknown step: $step"; exit 2; }
    "step_$step" >"$out/$step.log" 2>&1 &
    pids[$step]=$!
done
failed=0
for step in "${steps[@]}"; do
    if wait "${pids[$step]}"; then
        echo "ok      $step$(grep -xE 'no fuzz targets|left out.*' "$out/$step.log" | paste -sd ';' | sed 's/..*/ (&)/')"
    else
        echo "FAILED  $step"
        grep -E 'error|warning|ERROR|FAILED|failed|: |operator' "$out/$step.log" | head -"${OT3_CHECK_LINES:-15}" | cut -c1-240 | sed 's/^/        /'
        failed=1
    fi
done
verdict=PASSED; [ $failed = 0 ] || verdict=FAILED
# The progress page reads result.txt; a run of single steps must not overwrite the result of the last full run.
result=result.txt; [ "${steps[*]}" = "${all_steps[*]}" ] || result=result-steps.txt
echo "$verdict $(date +%s) ${steps[*]}" >"$out/$result"
# Every run stays in the history with the code it started on, so that the next run does not wipe out a result.
echo "$verdict $(date +%s) $code ${steps[*]}" >>"$out/history.txt"
left_out=; [ "$screen" != OFF ] || left_out=", WITHOUT THE SCREEN"
[ $failed = 0 ] && echo "GATE PASSED (${steps[*]}$left_out)" || echo "GATE FAILED, full output in $out"
exit $failed
