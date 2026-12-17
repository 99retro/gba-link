#!/bin/sh
# Puts what the project hands out into docs/ and kernel/: the ESP32 firmware the site's installer
# writes (docs/firmware/), and the two kernels built from 99retro/omega-de-kernel (kernel/).
# Needs PlatformIO and Docker.   tools/release.sh [firmware|kernel]
set -e
root=$(cd "$(dirname "$0")/.." && pwd)
what=${1:-all}
KERNEL=0665a98      # agent v2: reads only. The one tested on the cartridge.
KERNEL_V4=1a15828   # agent v4: also writes (each byte checked against its offset) and resets.

if [ "$what" = all ] || [ "$what" = firmware ]; then
    (cd "$root/firmware" && "${PIO:-pio}" run -e link)
    out=$root/firmware/.pio/build/link
    boot=$(find "$HOME/.platformio/packages" -name boot_app0.bin | head -1)
    mkdir -p "$root/docs/firmware"
    cp "$out/bootloader.bin" "$out/partitions.bin" "$out/firmware.bin" "$boot" "$root/docs/firmware/"
    version=$(sed -n 's/.*FW_VERSION=\\"\([^\\]*\)\\".*/\1/p' "$root/firmware/platformio.ini")
    cat > "$root/docs/firmware/manifest.json" <<JSON
{
  "name": "GBA Link",
  "version": "$version",
  "new_install_prompt_erase": true,
  "builds": [
    {
      "chipFamily": "ESP32-S3",
      "parts": [
        { "path": "bootloader.bin", "offset": 0 },
        { "path": "partitions.bin", "offset": 32768 },
        { "path": "boot_app0.bin", "offset": 57344 },
        { "path": "firmware.bin", "offset": 65536 }
      ]
    }
  ]
}
JSON
    echo "docs/firmware: $version"
fi

if [ "$what" = all ] || [ "$what" = kernel ]; then
    mkdir -p "$root/kernel"
    "$root/tools/build_kernel.sh" $KERNEL "$root/kernel/ezkernelnew-link-1.03.bin"
    "$root/tools/build_kernel.sh" $KERNEL_V4 "$root/kernel/ezkernelnew-link-1.03-v4.bin"
    # the same bytes as the files tested (on the cartridge / in mGBA)
    (cd "$root/kernel" && printf '%s\n' \
        "cb2000848cb493c2d8a9a5d1ba31c46e61b4f6d7  ezkernelnew-link-1.03.bin" \
        "cf2096c8a20d58f9e830302cec4a5a9747170a33  ezkernelnew-link-1.03-v4.bin" | shasum -c -)
fi
