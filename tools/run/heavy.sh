#!/usr/bin/env bash
# Runs a heavy command (quality check, browsers, emulator batches, long tests) without choking the machine.
# Usage: [OT3_SMALL=1 [OT3_LIST=1] | [OT3_TEAM=core|interface] [OT3_PRIORITY=1]] tools/run/heavy.sh <command> [arguments]
# At most 6 heavy commands run at once at low priority, so that everything else on the computer goes first.
# Slots 0 to 3 have 4 cores of their own: 0 and 1 belong to the core team, 2 and 3 to everybody else; each side may borrow the other's while nobody there waits.
# Slots 4 and 5 are for both and use what the others leave idle, because many commands spend much of their time in programs with one thread.
# Two teams can work at the same time (core, interface); OT3_TEAM names one, otherwise the folder decides. OT3_PRIORITY=1 is for merge gates and reviews: while one of them waits,
# other commands of the same team do not take a slot. Among equals the one that has waited longest is next.
# OT3_SMALL=1 is for commands that use one core (a fuzzer, one test program, one script): up to 6 of them run beside the slots, at the lowest priority on
# the cores of the slots, so they use only what is left over there. No browsers and no parallel builds in this lane. Whoever has waited longest is next.
# OT3_LIST=1 is for long lists that come back again and again (mutate.py): they get only 2 of the 6 places and wait among themselves.
# Waits for a free slot and for 4 GB of free memory. Lets the command use OT3_JOBS workers.
set -u
[ $# -gt 0 ] || { sed -n '2,12p' "$0"; exit 2; }
dir=${XDG_RUNTIME_DIR:-/tmp}/ot3-heavy; mkdir -p "$dir"

case ${OT3_TEAM:-$PWD/} in
    core) team=core ;;
    interface | */.worktrees/integration-ui/* | */.worktrees/screen* | */.worktrees/web* | */.worktrees/firmware*) team=interface ;;
    */.worktrees/*) team=core ;;
    */scratchpad/link/* | */scratchpad/control/* | */scratchpad/hybrid/* | */scratchpad/settings/* | */scratchpad/simulation/* | */scratchpad/rev*) team=core ;;
    *) team=interface ;;
esac
priority=0; [ "${OT3_PRIORITY:-0}" = 1 ] && priority=1

free_mb() { awk '/MemAvailable/ {print int($2 / 1024)}' /proc/meminfo; }

# Is another command waiting whose marker matches the pattern? Markers of commands that no longer exist do not count.
someone_waits() {
    local marker
    for marker in "$dir"/wait.$1.*; do
        [ -e "$marker" ] && [ "${marker##*.}" != $$ ] || continue
        kill -0 "${marker##*.}" 2>/dev/null && return 0
        rm -f "$marker"    # its command was killed while it waited
    done
    return 1
}

# Does a command of the same kind (team and priority, or small lane) wait for longer? Then it is its turn. Without this a full gate could wait for ever behind
# many short commands.
older_waits() {
    local other
    for other in "$dir"/$kind.*; do
        [ "$other" -ot "$marker" ] && kill -0 "${other##*.}" 2>/dev/null && return 0
    done
    return 1
}

slots_now() {
    if [ $priority = 0 ] && someone_waits "$team.1"; then return; fi
    if older_waits; then return; fi
    if [ $team = interface ]; then
        echo 2 3
        someone_waits 'core.[01]' || echo 1 0
    else
        echo 0 1
        someone_waits 'interface.[01]' || echo 3 2
    fi
    echo 4 5
}

if [ "${OT3_SMALL:-0}" = 1 ]; then
    kind=smallwait.short places='0 1 2 3 4 5'
    [ "${OT3_LIST:-0}" = 1 ] && kind=smallwait.list places='4 5'
    marker=$dir/$kind.$$
    trap 'rm -f "$marker"' EXIT
    : >"$marker"
    while :; do
        if [ "$(free_mb)" -ge 4096 ] && ! older_waits; then
            for place in $places; do
                exec 9>"$dir/small$place"
                if flock -n 9; then
                    rm -f "$marker"
                    OT3_JOBS=1 nice -n 19 "$@"
                    exit $?
                fi
            done
        fi
        sleep 2
    done
fi

kind=wait.$team.$priority
marker=$dir/$kind.$$
trap 'rm -f "$marker"' EXIT
: >"$marker"
while :; do
    if [ "$(free_mb)" -ge 4096 ]; then
        for slot in $(slots_now); do
            exec 9>"$dir/slot$slot"
            if flock -n 9; then
                rm -f "$marker"
                cores=$((slot * 4))-$((slot * 4 + 3)); [ "$slot" -lt 4 ] || cores=0-15
                OT3_JOBS=4 nice -n 15 taskset -c "$cores" "$@"
                exit $?
            fi
        done
    fi
    sleep 2
done
