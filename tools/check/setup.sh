#!/bin/bash
# Install the checking tools into .toolchain/check (not in git). Versions are fixed so that results do not change by themselves.
set -euo pipefail
cd "$(dirname "$0")/../.."
venv=.toolchain/check
export PIP_NO_CACHE_DIR=1 PIP_DISABLE_PIP_VERSION_CHECK=1   # nothing in ~/.cache
[ -x "$venv/bin/python" ] || python3 -m venv "$venv"
"$venv/bin/pip" -q install 'clang-format==23.1.8' 'clang-tidy==23.1.8' 'cppcheck==1.5.3' 'gcovr==8.9'
for tool in clang-format clang-tidy cppcheck gcovr; do "$venv/bin/$tool" --version | grep -m1 -iE '[0-9]+\.[0-9]+'; done
