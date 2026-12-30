# Source this in bash: ESP-IDF and its tools from the folder this file lies in, .toolchain/esp, and nothing from the system.
# tools/setup.sh copies it there from tools/esp/env.sh. A changed copy, without the next line, is left as it is.
# Written by tools/setup.sh
# OT3_IDF chooses the version: 5.5.7, which tools/setup.sh fetches, or 5.5.5 for the comparison with the original, which it does not fetch.
case ${OT3_IDF:=5.5.7} in
5.5.5) ot3_gcc=esp-14.2.0_20260121 ot3_rom=20241011 ;;
5.5.7) ot3_gcc=esp-14.4.0_20261030 ot3_rom=20260528 ;;
*) echo "OT3_IDF: only 5.5.5 or 5.5.7" >&2; return 1 ;;
esac
esp=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
export IDF_PATH=$esp/esp-idf-v$OT3_IDF IDF_TOOLS_PATH=$esp/tools ESP_IDF_VERSION=5.5
[ -d "$IDF_PATH" ] || { echo "This needs ESP-IDF $OT3_IDF, which is not in $esp. tools/setup.sh firmware fetches 5.5.7, for: firmware/build.sh house" >&2; return 1; }
IDF_PYTHON_ENV_PATH=$esp/tools/python_env/idf5.5_py$(python3 -I -c 'import sys; print("%d.%d" % sys.version_info[:2])')_env   # the name that ESP-IDF gives it
export IDF_PYTHON_ENV_PATH
[ -x "$IDF_PYTHON_ENV_PATH/bin/python" ] || { echo "No Python packages of ESP-IDF for this version of Python. Run: tools/setup.sh firmware" >&2; return 1; }
export ESP_ROM_ELF_DIR=$esp/tools/tools/esp-rom-elfs/$ot3_rom/
export IDF_COMPONENT_MANAGER=0 IDF_COMPONENT_NO_HINTS=1   # no silent downloads by the component manager
export IDF_CCACHE_ENABLE=0   # firmware/build.sh switches it on if there is one
PATH=$IDF_PATH/tools:$PATH
for ot3_folder in "$esp"/tools/tools/{qemu-xtensa/*/qemu,xtensa-esp-elf-gdb/*/xtensa-esp-elf-gdb,"xtensa-esp-elf/$ot3_gcc/xtensa-esp-elf"}/bin "$IDF_PYTHON_ENV_PATH/bin"; do
    [ ! -d "$ot3_folder" ] || PATH=$ot3_folder:$PATH
done
export PATH
export OT3_ESP_COMPONENTS=$esp/components   # mdns and LovyanGFX
