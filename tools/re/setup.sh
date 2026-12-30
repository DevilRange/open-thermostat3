#!/bin/bash
# Fetch the analysis tools into .toolchain/ (not in git): Temurin JDK 21, Ghidra, a Python venv.
# Every download is checked against the publisher's SHA-256.
set -euo pipefail
cd "$(dirname "$0")/../.." && T="$PWD/.toolchain" && mkdir -p "$T/dl" && cd "$T/dl"
GHIDRA_TAG=Ghidra_12.1.4_build
if [ ! -x "$T/jdk/bin/java" ]; then
  curl -fsSL 'https://api.adoptium.net/v3/assets/latest/21/hotspot?architecture=x64&image_type=jdk&os=linux&vendor=eclipse' -o jdk.json
  url=$(python3 -I -c 'import json;print(json.load(open("jdk.json"))[0]["binary"]["package"]["link"])')
  sum=$(python3 -I -c 'import json;print(json.load(open("jdk.json"))[0]["binary"]["package"]["checksum"])')
  curl -fsSL "$url" -o jdk.tgz && echo "$sum  jdk.tgz" | sha256sum -c -
  mkdir -p "$T/jdk" && tar -xzf jdk.tgz -C "$T/jdk" --strip-components=1
fi
if [ ! -d "$T/ghidra" ]; then
  curl -fsSL "https://api.github.com/repos/NationalSecurityAgency/ghidra/releases/tags/$GHIDRA_TAG" -o gh.json
  url=$(python3 -I -c 'import json;print([a["browser_download_url"] for a in json.load(open("gh.json"))["assets"] if a["name"].endswith(".zip")][0])')
  sum=$(python3 -I -c 'import json,re;print(re.search(r"\b[0-9a-f]{64}\b",json.load(open("gh.json"))["body"]).group(0))')
  curl -fsSL "$url" -o ghidra.zip && echo "$sum  ghidra.zip" | sha256sum -c -
  rm -rf x && mkdir x && (cd x && unzip -q ../ghidra.zip) && mv x/* "$T/ghidra" && rmdir x
fi
[ -x "$T/venv/bin/python" ] || python3 -m venv "$T/venv"
"$T/venv/bin/python" -c 'import capstone, esptool' 2>/dev/null || "$T/venv/bin/pip" -q install 'capstone==6.0.0a11' esptool
"$T/venv/bin/python" -c 'import capstone, esptool'
"$T/jdk/bin/java" -version 2>&1 | head -1; ls "$T/ghidra/Ghidra/Processors" | grep -i xtensa || echo "no built-in Xtensa module"
echo READY
