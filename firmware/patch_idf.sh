#!/usr/bin/env bash
# Puts a component of ESP-IDF with one of our patches into a folder; ESP-IDF itself stays as it is. Used by build.sh and by tests/update.
# Usage: firmware/patch_idf.sh IDF_FOLDER COMPONENT PATCH TARGET_FOLDER
# The patch is Espressif's own file. It names each file and the Git number of the version it was made for; with any other version this ends with an error.
set -euo pipefail
idf=$1 component=$2 patch=$3 target=$4
mkdir -p "$(dirname "$target")"; rm -rf "$target"; cp -a "$idf/components/$component" "$target"
while read -r file before; do
    [[ $(git hash-object --no-filters "$idf/$file") == "$before"* ]] ||
        { echo "${patch##*/} was not made for this $file. Does this ESP-IDF contain the repair?" >&2; exit 1; }
done < <(awk '/^diff --git/ { file = substr($3, 3) } /^index/ { print file, substr($2, 1, index($2, ".") - 1) }' "$patch")
patch --silent --batch --forward --fuzz=0 --strip=3 --directory="$target" <"$patch"
find "$target" -newer "$patch" -type f -exec touch --reference="$patch" {} +   # or every call would compile the changed files again
