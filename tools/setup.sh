#!/usr/bin/env bash
# Fetches what this project needs from its publishers into the folder .toolchain/ of this clone. Usage: tools/setup.sh PART...
#   pc         the tests on this computer: downloads nothing, only looks for the system packages
#   firmware   what firmware/build.sh house needs: ESP-IDF 5.5.7, its compiler, its Python packages, mdns, LovyanGFX
#   check      clang-format, clang-tidy, cppcheck and gcovr for tools/check/check.sh
#   emulator   Espressif's emulator and debugger for the ESP32-S3, and the part firmware
# Can be called again: what is there stays, what is missing is fetched. Installs nothing in the system and writes nothing outside the clone; to undo it, delete .toolchain/.
set -Eeuo pipefail
here=$(cd "$(dirname "$0")" && pwd)
stop() { echo "$*" >&2; exit 1; }
usage() { sed -n '2,7s/^# \{0,1\}//p' "$0"; exit 2; }

[ $# -gt 0 ] || usage
wanted=" $* "
for part in "$@"; do [[ $part =~ ^(pc|firmware|check|emulator)$ ]] || usage; done
[[ $wanted != *" emulator "* ]] || wanted+="firmware "
wants() { [[ $wanted == *" $1 "* ]]; }

common=$(git -C "$here" rev-parse --path-format=absolute --git-common-dir 2>/dev/null) || stop "This is not a git clone. Get the source with git clone, not as an archive."
toolchain=$(dirname "$common")/.toolchain   # of the main copy, also from a worktree, as in firmware/variant.sh
esp=$toolchain/esp

# ---------------------------------------------------------------- the system packages, all at once
missing=()
needs() { command -v "$1" >/dev/null || missing+=("$2"); }   # COMMAND PACKAGE
at_least() { [ "$(printf '%s\n' "$1" "$2" | sort -V | head -1)" = "$1" ]; }   # WANTED FOUND
needs git git; needs python3 python3
if wants pc || wants firmware; then needs cmake cmake; needs ninja ninja-build; fi
if wants pc; then needs g++ g++; fi
if wants firmware; then needs patch patch; fi
if wants firmware || wants check; then python3 -I -c 'import ensurepip, venv' 2>/dev/null || missing+=(python3-venv); fi
if wants emulator; then
    libraries=$(PATH=$PATH:/sbin:/usr/sbin ldconfig -p; ls "$esp/extra-lib" 2>/dev/null || true)
    for pair in libslirp.so.0:libslirp0 libpixman-1.so.0:libpixman-1-0 libgcrypt.so.20:libgcrypt20 libSDL2-2.0.so.0:libsdl2-2.0-0; do
        [[ $libraries == *"${pair%:*}"* ]] || missing+=("${pair#*:}")
    done
fi
[ ${#missing[@]} -eq 0 ] || stop "Missing system packages. On Debian or Ubuntu: sudo apt install ${missing[*]}"
if wants pc || wants firmware; then
    found=$(cmake --version | sed -n '1s/.* //p'); at_least 3.22 "$found" || stop "cmake 3.22 or newer is needed, this is $found"
fi
if wants pc; then
    found=$(g++ -dumpfullversion -dumpversion); at_least 13 "$found" || stop "g++ 13 or newer is needed (std::format), this is $found"
fi
if wants firmware; then
    python3 -I -c 'import sys; sys.exit(not (3, 11) <= sys.version_info[:2] <= (3, 14))' || stop "Python 3.11 to 3.14 is needed, this is $(python3 --version)"
fi

# ---------------------------------------------------------------- how much it is
echo "Into $toolchain, at most (what is there already is not fetched again):"
if wants pc; then echo "  pc         nothing to download"; fi
if wants firmware; then echo "  firmware   0.3 GB to download, 1.5 GB on the disk"; fi
if wants check; then echo "  check      0.06 GB to download, 0.2 GB on the disk"; fi
if wants emulator; then echo "  emulator   0.06 GB to download, 0.3 GB on the disk"; fi

# ---------------------------------------------------------------- the parts
export PIP_NO_CACHE_DIR=1 PIP_DISABLE_PIP_VERSION_CHECK=1 PYTHONNOUSERSITE=1   # nothing in ~/.cache or from ~/.local
export IDF_TOOLS_PATH=$esp/tools   # instead of ~/.espressif
trap 'echo "Not finished. The same call goes on where it stopped." >&2' ERR
step() { echo "== $*"; }
quiet=(--quiet); [ ! -t 2 ] || quiet=()   # shows how far it is, if somebody is looking

fetch_idf() {
    local version=5.5.7 commit=90072eb93770b5edeea9fe97456a240fc71645fd
    idf=$esp/esp-idf-v$version
    if [ ! -d "$idf" ]; then
        step "ESP-IDF $version"
        rm -rf "$idf.new"
        git -c advice.detachedHead=false clone "${quiet[@]}" --depth 1 --branch "v$version" --recurse-submodules --shallow-submodules --jobs 4 https://github.com/espressif/esp-idf.git "$idf.new"
        [ "$(git -C "$idf.new" rev-parse HEAD)" = $commit ] || stop "The tag v$version of ESP-IDF is not the commit $commit any more. Nothing was installed."
        mv "$idf.new" "$idf"   # git has checked every file against the commit, submodules included
    fi
    [ "$(git -C "$idf" rev-parse HEAD)" = $commit ] || stop "$idf is not ESP-IDF $version. Delete the folder and call this again."
}

fetch_tools() {   # NAME...: ESP-IDF's own tool fetches them in the version of its list and compares the checksums of that list
    step "$*"
    python3 "$idf/tools/idf_tools.py" --idf-path "$idf" --non-interactive install "$@" | grep -vE '^(Skipping|Installing|Selected|Downloading|Extracting|Current system platform|Destination|Done)' || [ "${PIPESTATUS[0]}" = 0 ]
}

fetch_python_packages() {
    local list=$here/esp/python-packages.txt folder
    folder=$esp/tools/python_env/idf5.5_py$(python3 -I -c 'import sys; print("%d.%d" % sys.version_info[:2])')_env
    step "Python packages"
    [ -x "$folder/bin/pip" ] || python3 -m venv "$folder"
    pip_install() { "$folder/bin/python" -m pip install --quiet --require-hashes --no-deps "$@"; }
    pip_install -r <(awk '/^setuptools==/, !/\\$/' "$list")   # first, because esptool comes as source and is built with it
    pip_install --no-build-isolation -r "$list"
}

fetch_mdns() {
    local version=1.11.3 sum=4c2759bf02adbb1b97c81f39ef9c482dd60a4a5f155fd82586146e308535b2c0 folder=$esp/components/mdns
    grep -qsx "version: $version" "$folder/idf_component.yml" && return
    step "mdns $version"
    rm -rf "$folder.new"; mkdir -p "$folder.new"
    python3 -I - "https://components-file.espressif.com/components/espressif/mdns/$version/espressif__mdns-v$version.zip" $sum "$folder.new" <<'PYTHON'
import hashlib, io, sys, urllib.request, zipfile
address, wanted, folder = sys.argv[1:]
with urllib.request.urlopen(address, timeout=60) as answer:
    data = answer.read()
if hashlib.sha256(data).hexdigest() != wanted:
    sys.exit(f'{address}: wrong checksum')
zipfile.ZipFile(io.BytesIO(data)).extractall(folder)
PYTHON
    rm -rf "$folder"; mv "$folder.new" "$folder"
}

fetch_lovyangfx() {
    local version=1.2.26 commit=3f78b7058fca0fd1fc1ddb32f75a18262e01d440 folder=$esp/components/LovyanGFX
    grep -qs "\"version\": \"$version\"" "$folder/library.json" && return
    step "LovyanGFX $version"
    rm -rf "$folder.new" "$folder.git"; mkdir -p "$folder.new"
    git init --quiet --bare "$folder.git"
    git -C "$folder.git" fetch "${quiet[@]}" --depth 1 https://github.com/lovyan03/LovyanGFX.git $commit   # by its commit, so git has checked every file
    git -C "$folder.git" archive $commit CMakeLists.txt README.md boards.cmake library.json license.txt src | tar -x -C "$folder.new"
    rm -rf "$folder" "$folder.git"; mv "$folder.new" "$folder"
}

put_env() {   # an env.sh that somebody wrote by hand stays
    local to=$esp/env.sh
    [ ! -e "$to" ] || grep -qx '# Written by tools/setup.sh' "$to" || { echo "$to is not from this script and stays as it is"; return; }
    cp "$here/esp/env.sh" "$to"
}

if wants firmware; then
    mkdir -p "$esp/components"
    fetch_idf
    fetch_tools xtensa-esp-elf esp-rom-elfs
    fetch_python_packages
    fetch_mdns
    fetch_lovyangfx
    put_env
fi
if wants emulator; then LD_LIBRARY_PATH=$esp/extra-lib fetch_tools qemu-xtensa xtensa-esp-elf-gdb; fi
if wants check; then step "tools of the quality check"; "$here/check/setup.sh"; fi
echo "Ready: ${wanted# }"
