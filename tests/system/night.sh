#!/usr/bin/env bash
# The long runs of the simulated house: the core against the rules, every fix alone, all but each one, all together. For the night, on main.
# Usage: tools/run/heavy.sh tests/system/night.sh [RESULTS_DIR]    (one slot; a new folder, default build/night/DATE-TIME; uses OT3_JOBS workers)
# Every pair of fixes takes a night of its own: build/night/system_long pairs --jobs 4 (with --from and --to in parts).
# Always the same scenarios. One log for each step, summary.txt and table.txt with the line of every fix; a broken rule also leaves its scenario file.
# Exit code 1 if a rule was broken, except by faults of the original that are in listed_faults.cpp. "harmless", "not tested" and "no effect" are counted
# in the summary, because someone has to know what the house did not show.
set -u
cd "$(dirname "$0")/../.." || exit 2
results=${1:-build/night/$(date +%F-%H%M)}
jobs=${OT3_JOBS:-4}
mkdir -p "$(dirname "$results")" && mkdir "$results" || { echo "$results must be a new folder"; exit 2; }
summary=$results/summary.txt
echo "commit $(git rev-parse --short HEAD), $(git status --porcelain -- core tests | wc -l) changed files in core and tests, $jobs workers, $(date '+%F %H:%M')" > "$summary"

cmake -S . -B build/night -DCMAKE_BUILD_TYPE=Release > "$results/build.log" 2>&1 &&
    cmake --build build/night --target system_long -j "$jobs" >> "$results/build.log" 2>&1 ||
    { echo "the build failed, see build.log" | tee -a "$summary"; exit 2; }

failed=0
# step NAME ARGUMENTS of system_long
step() {
    local name=$1 log=$results/$1.log begin=$SECONDS
    shift
    build/night/system_long "$@" --jobs "$jobs" --out "$results/$name" > "$log" 2>&1
    local code=$?
    [ $code = 0 ] || failed=1
    echo "$name: exit code $code, $((SECONDS - begin)) s; $(grep -E '^in all:|runs? with broken rules$' "$log" | tail -1)" >> "$summary"
    grep -E '^[0-9]+/[0-9]+ ' "$log" | sed "s/^/$name /" >> "$results/table.txt"
}

# The core with all fixes on
step situations situations --controller core
step random random --controller core --seed 1 --runs 1000
step uptime uptime --controller core --seed 1 --runs 8
# The kept scenarios, also those that are too long for the gate, and with the stand-in, too
for file in tests/system/scenarios/*.txt; do
    for controller in core stand-in; do
        build/night/system_long replay "$file" --controller $controller >> "$results/kept.log" 2>&1 ||
            { failed=1; echo "kept scenarios: $controller breaks a rule in $file" >> "$summary"; }
    done
done
# Every fix alone, and in the last group all together
step fixes fixes
step fixes-random fixes --seed 5001 --runs 40
step fixes-uptime fixes --uptime 1
# All fixes but one against all fixes: what a fix does beside all the others
step all-but-one all-but-one
step all-but-one-random all-but-one --seed 6001 --runs 40
step all-but-one-uptime all-but-one --uptime 1

echo "end $(date '+%H:%M'), $((SECONDS / 60)) min" >> "$summary"
cat "$summary"
exit $failed
