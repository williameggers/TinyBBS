#!/bin/sh
# Collect the four firmware images for flashing route B (see BUILD.md) into
# firmware-for-host/ and pack it as firmware-for-host.tar.gz, the one file to
# download to a macOS or Windows host.
#
#   tools/pack-firmware.sh
#
# Run `pio run` first. Unpack the archive on the host and flash with the
# esptool command in BUILD.md.
set -e
repo=$(cd "$(dirname "$0")/.." && pwd)

build=""
for d in .pio-tinybbs/tinybbs_s3 .pio/tinybbs_s3; do        # project-local, then default
  [ -f "$repo/$d/firmware.bin" ] && { build="$repo/$d"; break; }
done
[ -n "$build" ] || { echo "No firmware build found. Run: pio run" >&2; exit 1; }

boot_app0="$HOME/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin"
[ -f "$boot_app0" ] || { echo "Missing $boot_app0 - is the Espressif32 platform installed?" >&2; exit 1; }

out="$repo/firmware-for-host"
rm -rf "$out" "$out.tar.gz"
mkdir -p "$out"
cp "$build/bootloader.bin" "$build/partitions.bin" "$build/firmware.bin" "$boot_app0" "$out/"
tar -czf "$out.tar.gz" -C "$repo" firmware-for-host

ls -lh "$out" "$out.tar.gz"
echo
echo "Download firmware-for-host.tar.gz, unpack it, and from its folder flash:"
echo "  0x0 bootloader.bin  0x8000 partitions.bin  0xe000 boot_app0.bin  0x10000 firmware.bin"
