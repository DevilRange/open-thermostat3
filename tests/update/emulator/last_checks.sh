#!/usr/bin/env bash
# The two long checks of the update on the commit of this folder, each with one command; the second can run beside the first:
#   tools/run/heavy.sh tests/update/emulator/last_checks.sh cuts                 200 cuts of the power, spread over a whole update and its trial
#   OT3_SMALL=1 tools/run/heavy.sh tests/update/emulator/last_checks.sh updates   100 updates in a row
# OT3_BOOTLOADER=FILE: with this bootloader instead of ours. OT3_NUMBERS: other numbers for `cuts`, which are the seeds of the places (1000-1005), or how many updates.
set -euo pipefail
cd "$(dirname "$0")/../../.."
export OT3_IDF=${OT3_IDF:-5.5.7} PYTHONDONTWRITEBYTECODE=1
case ${1:-} in
    cuts) cases=(kills "${OT3_NUMBERS:-1000-1200}") ;;
    updates) cases=(row "${OT3_NUMBERS:-100}") ;;
    *) sed -n '2,5p' "$0"; exit 2 ;;
esac
git log --oneline -1 | cat; git status --short | head -5
mkdir -p build
(
    flock 9    # both build the same program
    code=0
    for _ in 1 2 3 4; do code=0; OT3_STEP_SECONDS=1800 tests/update/emulator/build.sh || code=$?; [ $code = 3 ] || break; done
    exit $code
) 9>build/update_emulator.lock
echo "$(sha256sum "build/update_emulator-$OT3_IDF/open_thermostat3_emulator.bin" | cut -c1-16) $(date '+begins %H:%M')"
code=0; python3 tests/update/emulator/run.py "${cases[@]}" || code=$?
date '+ends %H:%M'; exit $code
