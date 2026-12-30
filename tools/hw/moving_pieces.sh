#!/usr/bin/env bash
# F11: the whole comparison of moving_all.py in pieces side by side, each in a small place of tools/run/heavy.sh and in a folder of its own. Start it directly, not through heavy.sh.
# Usage: [OT3_PIECES=4] tools/hw/moving_pieces.sh COMMIT PROGRAM IMAGE FOLDER [PIECE ...]
# COMMIT, PROGRAM, IMAGE: as for moving_all.py; run it from a clean working copy of that commit. FOLDER: gets PIECE.txt and the folder PIECE for each of them. PIECE: only these.
# A piece that has already passed there with the same commit and the same files (program, storage_cuts beside it, image: SHA-256 in the first line of PIECE.txt) is not run again, so a broken run goes on
# with the same command. The last lines say what each piece found, and which files were tested.
# Ends with 0 only if every piece (with PIECE: every chosen one) passed.
set -u
[ $# -ge 4 ] || { sed -n '2,7p' "$0"; exit 2; }
here=$(cd "$(dirname "$0")" && pwd)
heavy=$(dirname "$(git -C "$here" rev-parse --path-format=absolute --git-common-dir)")/tools/run/heavy.sh
commit=$1 program=$(realpath -m "$2") image=$(realpath -m "$3") folder=$(realpath -m "$4"); shift 4
[ ${#commit} -ge 7 ] || { echo "COMMIT needs at least 7 digits: '$commit'" >&2; exit 2; }
sum_of() { sha256sum "$1" 2>/dev/null | cut -c1-64 | grep . || echo missing; }
tested="commit $commit, device_moving $(sum_of "$program"), storage_cuts $(sum_of "$(dirname "$program")/../update/storage_cuts"), open_thermostat3.bin $(sum_of "$image/open_thermostat3.bin")"
case $tested in *missing*) echo "a file is not there: $tested" >&2; exit 2 ;; esac
mkdir -p "$folder"

# The longest first. A chain of whole images needs the storage that is made before it in the same piece.
pieces='full storage-full image-full-3-ours
fresh storage-fresh image-fresh-1-original
typical storage-typical image-typical-1-original
cuts case-cuts
flow_limits_pid case-flow_limits_pid
flow_limits_curve case-flow_limits_curve
flow_limits_constant case-flow_limits_constant
clock case-clock
bad_1 case-bad_1
bad_2 case-bad_2
bad_3 case-bad_3
limits case-limits
hold_limits case-hold_limits
too_high case-too_high
missing case-missing
brim_radio case-brim_radio
brim_0 case-brim_0 image-brim-0
brim_1 case-brim_1
brim_3 case-brim_3
brim_6 case-brim_6
brim_old case-brim_old
brim_long case-brim_long
first case-first
nobody case-nobody
crowded storage-crowded
overcrowded storage-overcrowded
login case-login
resets case-resets
cuts_house case-cuts_house
brim_reset case-brim_reset
brim_login case-brim_login'
# Every case has to belong to a piece, otherwise "all pieces passed" would leave one out.
python3 -I "$here/moving_all.py" --cases | sort | diff - <(cut -d' ' -f2- <<<"$pieces" | tr ' ' '\n' | sort) >&2 || { echo "the pieces above do not have every case of moving_all.py exactly once" >&2; exit 2; }
if [ $# -gt 0 ]; then pieces=$(for name; do grep "^$name " <<<"$pieces" || { echo "no such piece: $name" >&2; exit 2; }; done) || exit 2; fi

passed() { [ "$(head -n 1 "$folder/$1.txt" 2>/dev/null)" = "tested: $tested" ] && [ "$(tail -n 1 "$folder/$1.txt")" = "exit 0" ]; }
one_piece() {
    local name=$1; shift
    if passed "$name"; then return; fi
    echo "tested: $tested" >"$folder/$name.txt"
    OT3_SMALL=1 "$heavy" python3 -I "$here/moving_all.py" "$commit" "$program" "$image" "$folder/$name" "$@" >>"$folder/$name.txt" 2>&1
    echo "exit $?" >>"$folder/$name.txt"
}
export -f one_piece passed; export here heavy commit program image folder tested
xargs -P "${OT3_PIECES:-4}" -L 1 bash -c 'one_piece "$@"' _ <<<"$pieces"

failed=0
while read -r name _; do
    passed "$name" || { failed=1; grep '^  !\|^!' "$folder/$name.txt"; }
    echo "$name: $(grep -E '^[0-9]+ cases:' "$folder/$name.txt" || echo 'broken off'), $(grep -E '^[0-9]+ minutes$' "$folder/$name.txt")"
done <<<"$pieces"
[ $failed = 0 ] && echo "all $(wc -l <<<"$pieces") pieces passed, $tested"
exit $failed
