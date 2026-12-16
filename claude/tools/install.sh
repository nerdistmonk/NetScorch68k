#!/bin/sh
# Install build/NetScorch.bin on a guest disk image, then check the image.
# Run only with the emulator stopped. Usage: install.sh [image]
set -e
here=$(cd "$(dirname "$0")/../.." && pwd)
img=${1:-$here/../system7-ab.img}
hmount "$img" >/dev/null
hdel NetScorch 2>/dev/null || true
hcopy -m "$here/build/NetScorch.bin" :NetScorch
humount
cp "$img" /tmp/install-check.img
fsck.hfs -y /tmp/install-check.img | tail -1
mv /tmp/install-check.img "$img"
