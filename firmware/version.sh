#!/usr/bin/env bash
# Prints the version of a build of this working copy, as the web page, the screen and Home Assistant show it: the commit, with "-dirty" if files are changed.
# With --release: the number of a release, 0.9.0, from the tag of the same name on exactly this commit. Exit code 1 with a sentence if anything stands against it.
# A number belongs to one build only, also after a failed attempt: browsers keep the page's scripts for a week below it, and the guard against an endless
# return to an old version knows a version by it (core/src/update/version_guard.cpp). So a tag is never moved; the next attempt gets the next number.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
in_git() { git -C "$here" "$@"; }
if ! in_git rev-parse --quiet --verify HEAD >/dev/null 2>&1; then
    echo "This folder has no history of git, so nobody could tell which program this is. Get the source with git clone, not as an archive." >&2; exit 1
fi
if [ "${1:-}" != --release ]; then
    in_git describe --always --dirty --exclude='*'
    exit
fi
refuse() { echo "No release: $*" >&2; exit 1; }
changes=$(in_git status --porcelain)
[ -z "$changes" ] || refuse "the working copy has $(wc -l <<<"$changes") changed or new files, the first: $(head -1 <<<"$changes" | cut -c4-)"
mapfile -t tags < <(in_git tag --points-at HEAD)
[ ${#tags[@]} -gt 0 ] || refuse "commit $(in_git rev-parse --short HEAD) has no tag. The number has to be a tag on exactly this commit, such as 0.9.0"
[ ${#tags[@]} -eq 1 ] || refuse "commit $(in_git rev-parse --short HEAD) has more than one tag: ${tags[*]}"
[[ ${tags[0]} =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || refuse "the tag ${tags[0]} is not a number of the form 0.9.0"
echo "${tags[0]}"
