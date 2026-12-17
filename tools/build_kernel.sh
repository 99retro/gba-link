#!/bin/sh
# Builds the GBA Link kernel (the EZ-Flash Omega DE kernel with the link agent) from
# 99retro/omega-de-kernel at a given commit, with devkitARM in Docker, into the upgrade file the
# cartridge takes (kernel padded to 1 MiB + image.bin).
#   tools/build_kernel.sh <commit> <out.bin>
set -e
ref=$1; out=$2
[ -n "$ref" ] && [ -n "$out" ] || { echo "usage: $0 <commit> <out.bin>"; exit 1; }
tmp=$(mktemp -d)
git clone -q https://github.com/99retro/omega-de-kernel.git "$tmp/src"
git -C "$tmp/src" checkout -q "$ref"
docker run --rm --platform linux/amd64 -v "$tmp/src":/src -w /src devkitpro/devkitarm make -s >/dev/null
python3 "$tmp/src/tools/link_kernel.py" "$tmp/src/src.gba" "$tmp/src/image.bin" "$out"
rm -rf "$tmp"
