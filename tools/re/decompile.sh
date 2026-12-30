#!/bin/bash
# decompile.sh <version>: reference/firmware/<version>.bin -> reference/decomp/<version>/*.c and index.tsv
set -euo pipefail
cd "$(dirname "$0")/../.."; v=$1; T=$PWD/.toolchain; W=$PWD/reference/ghidra/$v; rm -rf "$W"; mkdir -p "$W" "reference/decomp/$v"
export JAVA_HOME=$T/jdk PATH=$T/jdk/bin:$PATH
python3 -I tools/re/build_elf.py "reference/firmware/$v.bin" "$W/fw.elf"
"$T/ghidra/support/analyzeHeadless" "$W" t -import "$W/fw.elf" -processor Xtensa:LE:32:default -scriptPath tools/re/ghidra_scripts \
  -postScript FindEntries.java -postScript DecompAll.java "$PWD/reference/decomp/$v" -analysisTimeoutPerFile 2400 > "$W/log.txt" 2>&1 || { tail -5 "$W/log.txt"; exit 1; }
grep -E 'DONE|ERROR|created' "$W/log.txt" | tail -3; ls "reference/decomp/$v" | wc -l
