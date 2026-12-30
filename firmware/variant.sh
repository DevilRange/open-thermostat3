# Source this with the name of a variant: sets `out`, `elf`, `defaults`, `own_options`, `switches`, `patches` and the environment of its ESP-IDF. Used by build.sh and by
# everything that starts a built image.
#   compare          ESP-IDF and options of the original: for comparing with it, never for a thermostat
#   emulator         the same for tools/esp/qemu-esp32s3.sh
#   bluetooth        that one with the radio on a serial line (sdkconfig.bluetooth), for tests/device/emulator_radio.py
#   house            what goes on a thermostat (decision 0004): newer ESP-IDF, plus the differences in sdkconfig.house
#   house-emulator, house-bluetooth   the same for the emulator
#   hanging-display  `house` with a display task that hangs, for bench test B19 only (components/app/src/hang_for_test.h)
# Every variant has a build folder of its own and gets its version here, whatever the caller's environment says, so that no file of one gets into another.
firmware=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
defaults=$firmware/sdkconfig.defaults own_options=() patches=() program=open_thermostat3
case ${1:-} in
    compare | emulator | bluetooth) OT3_IDF=5.5.5 ;;
    house | house-emulator | house-bluetooth | hanging-display) OT3_IDF=5.5.7 own_options=("$firmware/sdkconfig.house") defaults="$defaults;$firmware/sdkconfig.house" ;;
    *) echo "unknown variant: ${1:-none}" >&2; exit 2 ;;
esac
for_emulator=OFF hanging=OFF
case $1 in   # the names are those of firmware/CMakeLists.txt
    *emulator | *bluetooth) for_emulator=ON program=open_thermostat3_emulator defaults="$defaults;$firmware/sdkconfig.emulator" ;;
    hanging-display) hanging=ON program=open_thermostat3_test ;;
esac
[[ $1 != *bluetooth ]] || defaults="$defaults;$firmware/sdkconfig.bluetooth"
switches=(-DOT3_FOR_EMULATOR=$for_emulator -DOT3_TEST_HANGING_DISPLAY=$hanging)
out=$firmware/build/$1; elf=$out/$program.elf
export OT3_IDF OT3_PATCHED_COMPONENTS=
[ "$OT3_IDF" != 5.5.7 ] || { patches=("nvs_flash $firmware/patches/nvs_interrupted_update.patch"); OT3_PATCHED_COMPONENTS=$out/patched; }
toolchain=$(dirname "$(git -C "$firmware" rev-parse --path-format=absolute --git-common-dir)")/.toolchain
[ -f "$toolchain/esp/env.sh" ] || { echo "ESP-IDF and its compiler are not set up. Run: tools/setup.sh firmware" >&2; exit 2; }
. "$toolchain/esp/env.sh"
