#!/usr/bin/env bash
# Starts a built image in the emulator. Usage: firmware/emulate.sh [variant of build.sh] [seconds] [more options of QEMU]
# Prints the console. The flash is made new from the build each time; OT3_KEEP_FLASH=1 goes on with the flash of the last run (settings, crash dump).
# OT3_SETTINGS=FILE: stored settings of the new flash, a table for ESP-IDF's nvs_partition_gen. OT3_OWN_SETTINGS=FILE: the same for those of our own area.
# OT3_FIRST_SERIAL: what UART 0 is connected to instead of the console.
# OT3_BOOTLOADER=FILE: the new flash gets this boot loader instead of the one from the build.
# OT3_WEB_PORT=8080: the web page of the emulated unit is at http://127.0.0.1:8080; the unit reaches nothing else.
# OT3_BROKER_PORT=1883: the unit reaches an MQTT broker at 127.0.0.1:1883 of this PC, and still nothing else. For the unit its address is 10.0.2.100:1883.
# OT3_WEATHER=1: every address of this PC and its name server, only from run_unit.sh, which leaves no way out (weather_check.py).
# OT3_FRAMES_PORT=8081: whoever connects to this port is one more member of the unit's network and sends the frames of Ethernet itself (ipv6_check.py).
#   Every frame since the start is in firmware/build/<variant>/frames.pcap.
# Start it through tools/run/heavy.sh.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
variant=${1:-emulator}; seconds=${2:-20}; shift $(($# < 2 ? $# : 2))
. "$here/variant.sh" "$variant"
flash=$out/emulated_flash.bin; efuse=$out/emulated_efuse.bin
if [ "${OT3_KEEP_FLASH:-0}" != 1 ] || [ ! -f "$flash" ]; then
    (cd "$out" && python -m esptool --chip esp32s3 merge_bin --output "$flash" --fill-flash-size 8MB @flash_args >"$out.merge.log" 2>&1) || { tail "$out.merge.log"; exit 1; }
    if [ -n "${OT3_BOOTLOADER:-}" ]; then
        [ "$(stat -c %s "$OT3_BOOTLOADER")" -le 32768 ] || { echo "too long for a boot loader: $OT3_BOOTLOADER" >&2; exit 1; }
        dd if="$OT3_BOOTLOADER" of="$flash" conv=notrunc status=none
    fi
    # A valid first entry in "otadata" (sequence 1, state "valid"), as on a unit that has started before. Without it the bootloader writes one, and the emulator's
    # model of octal PSRAM crashes at that: it takes the write command of the flash for its own.
    python -I -c '
import struct, sys, zlib
sequence = struct.pack("<I", 1)
entry = sequence + bytes([255] * 20) + struct.pack("<II", 2, zlib.crc32(sequence, 0xFFFFFFFF) & 0xFFFFFFFF)
with open(sys.argv[1], "r+b") as flash:
    flash.seek(0xE000)
    flash.write(entry)' "$flash"
    if [ -n "${OT3_SETTINGS:-}" ]; then
        python -m esp_idf_nvs_partition_gen generate "$OT3_SETTINGS" "$out/emulated_settings.bin" 0x5000 >/dev/null
        dd if="$out/emulated_settings.bin" of="$flash" bs=4096 seek=9 conv=notrunc status=none   # the partition nvs
    fi
    if [ -n "${OT3_OWN_SETTINGS:-}" ]; then
        python -m esp_idf_nvs_partition_gen generate "$OT3_OWN_SETTINGS" "$out/emulated_settings.bin" 0x5000 >/dev/null
        dd if="$out/emulated_settings.bin" of="$flash" bs=4096 seek=1968 conv=notrunc status=none   # the partition nvs1, namespace ot3
    fi
fi
# 1024 bytes of fuses, all zero except byte 38: chip revision 0.3, as ESP-IDF's own start of the emulator has it
[ -f "$efuse" ] || python -I -c 'import sys; b = bytearray(1024); b[38] = 0x0C; open(sys.argv[1], "wb").write(b)' "$efuse"
# The variants for the emulator end at the start without its network card.
nic=none; [ $for_emulator = OFF ] || nic=user,model=open_eth,restrict=on${OT3_WEB_PORT:+,hostfwd=tcp:127.0.0.1:$OT3_WEB_PORT-:80}
[ -z "${OT3_BROKER_PORT:-}" ] || nic="${nic/#none/user,model=open_eth,restrict=on},guestfwd=tcp:10.0.2.100:1883-cmd:python3 -I $here/../tests/network/emulated/reach_broker.py $((OT3_BROKER_PORT))"
# Out of the emulator the unit may only where this computer has no way out itself: in the network that run_unit.sh makes.
if [ -n "${OT3_WEATHER:-}" ]; then
    [ "$(ip -o link | wc -l)" = 1 ] || { echo "OT3_WEATHER only in a network without a way out (tests/network/emulated/run_unit.sh)" >&2; exit 1; }
    nic=${nic/restrict=on/restrict=off}
fi
network=(-nic "$nic")
if [ -n "${OT3_FRAMES_PORT:-}" ]; then
    network=(-nic hubport,hubid=0,model=open_eth -netdev "${nic/,model=open_eth/,id=lan}" -netdev hubport,hubid=0,id=to_lan,netdev=lan -object "filter-dump,id=record,netdev=lan,file=$out/frames.pcap"
        -netdev "socket,id=member,listen=127.0.0.1:$OT3_FRAMES_PORT" -netdev hubport,hubid=0,id=to_member,netdev=member)
fi
code=0
timeout "$seconds" "$here/../tools/esp/qemu-esp32s3.sh" -m 8M -global driver=ssi_psram,property=is_octal,value=true \
    -drive "file=$flash,if=mtd,format=raw" -drive "file=$efuse,if=none,format=raw,id=efuse" -global driver=nvram.esp32s3.efuse,property=drive,value=efuse \
    -global driver=timer.esp32s3.timg,property=wdt_disable,value=true "${network[@]}" -display none -monitor none -serial "${OT3_FIRST_SERIAL:-file:/dev/stdout}" "$@" </dev/null || code=$?
[ $code = 124 ] || exit $code   # 124: stopped after the given time, as intended
