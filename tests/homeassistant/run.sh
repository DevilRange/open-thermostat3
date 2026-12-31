#!/usr/bin/env bash
# Our MQTT messages against a real Home Assistant, see README.md. Usage: tests/homeassistant/run.sh [PART ...]; without a part all of them.
# Everything runs in a box: no network but its own 127.0.0.1, nothing of the home folder to be seen, one folder to write to.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
main=$(cd "$(git -C "$root" rev-parse --path-format=absolute --git-common-dir)/.." && pwd)
tools=${OT3_HA_TOOLS:-$main/.toolchain/homeassistant}
work=${OT3_HA_WORK:-$tools/run}
program=${OT3_HA_PROGRAM:-$root/build/ha/ha_thermostat}  # another one: to try another core

[ -x "$tools/venv/bin/hass" ] || { echo "Home Assistant is missing: README.md, Set-up"; exit 2; }
if [ -z "${OT3_HA_PROGRAM:-}" ] && { [ ! -x "$program" ] || [ -n "$(find "$root/core" "$root/tests/support" "$here/thermostat.cpp" "$root/CMakeLists.txt" -newer "$program" -type f -print -quit)" ]; }; then
    OT3_SMALL=1 OT3_TEAM=core "$main/tools/run/heavy.sh" sh -c "cmake -S '$root' -B '$root/build/ha' -DCMAKE_BUILD_TYPE=Release >/dev/null && cmake --build '$root/build/ha' --target ha_thermostat"
fi
box() {  # folder to write to, then the parts
    local work=$1
    shift
    rm -rf "$work"
    mkdir -p "$work/home"
    exec nice -n 10 bwrap --ro-bind / / --dev /dev --proc /proc --tmpfs /run --tmpfs /tmp --tmpfs "$HOME" \
        --ro-bind "$tools" "$tools" --ro-bind "$root" "$root" --bind "$work" "$work" \
        --unshare-net --unshare-pid --unshare-ipc --die-with-parent --new-session --chdir "$work" --clearenv \
        --setenv PATH "$tools/venv/bin:/usr/bin:/usr/sbin" --setenv HOME "$work/home" --setenv LANG C.UTF-8 --setenv PYTHONDONTWRITEBYTECODE 1 \
        --setenv OT3_HA_TOOLS "$tools" --setenv OT3_HA_WORK "$work" --setenv OT3_HA_PROGRAM "$program" --setenv OT3_VECTORS "$root/specs/vectors" \
        ${OT3_HA_OLD:+--setenv OT3_HA_OLD "$OT3_HA_OLD"} \
        "$tools/venv/bin/python" "${OT3_HA_SCRIPT:-$here/run.py}" "$@"
}

if [ $# -gt 0 ] || [ -n "${OT3_HA_SCRIPT:-}" ]; then box "$work" "$@"; fi

# Without a part: all of them, in four boxes at the same time, about 16 minutes.
mkdir -p "$work"
boxes=()
number=0
for parts in 'recorded entities load outside' 'commands holds moves update' 'change' 'repairs'; do
    number=$((number + 1))
    # shellcheck disable=SC2086  # the parts are words
    box "$work/$number" $parts > "$work/$number.log" 2>&1 &
    boxes+=($!)
done
bad=0
for number in "${!boxes[@]}"; do
    wait "${boxes[$number]}" || bad=1
    cat "$work/$((number + 1)).log"
done
exit $bad
