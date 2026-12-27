#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
KVER="${KVER:-$(uname -r)}"
SRC="${SCRIPT_DIR}/open-gpu-kernel-modules/kernel-open"
DST="/lib/modules/${KVER}/extra/nvidia"
BAK="${SCRIPT_DIR}/backup-${KVER}"
SIGN="/usr/src/kernels/${KVER}/scripts/sign-file"
STAGE="/tmp/nvidia-patched-${KVER}"

# Locate akmods signing key & cert
PRIV="/etc/pki/akmods/private/private_key.priv"
PUB="/etc/pki/akmods/certs/public_key.der"
if [[ ! -r "$PRIV" || ! -r "$PUB" ]]; then
    PRIV="$(find /etc/pki/akmods/private -maxdepth 1 -name '*.priv' | head -n1)"
    PUB="$(find /etc/pki/akmods/certs -maxdepth 1 -name '*.der' | head -n1)"
fi
[[ -r "$PRIV" && -r "$PUB" ]] || { echo "ERROR: akmods MOK key/cert not found in /etc/pki/akmods/"; exit 1; }
[[ -x "$SIGN" ]] || { echo "ERROR: sign-file not found at $SIGN"; exit 1; }

echo "Using signing key: $PRIV"
echo "Using signing cert: $PUB"

# 1. Backup originals once
if [[ ! -d "$BAK" ]]; then
    mkdir -p "$BAK"
    cp -a "$DST"/*.ko.xz "$BAK/"
    echo "Backed up original modules to $BAK"
else
    echo "Backup already exists at $BAK (keeping original backup)"
fi

# 2. Stage, strip debug, sign, and xz-compress all 5 modules
rm -rf "$STAGE"
mkdir -p "$STAGE"
for m in nvidia nvidia-modeset nvidia-drm nvidia-uvm nvidia-peermem; do
    cp "$SRC/${m}.ko" "$STAGE/${m}.ko"
    strip --strip-debug "$STAGE/${m}.ko"
    "$SIGN" sha256 "$PRIV" "$PUB" "$STAGE/${m}.ko"
    xz --check=crc32 -T0 -z "$STAGE/${m}.ko"
done

# 3. Verify signature exists on staged nvidia.ko.xz
modinfo -F signer "$STAGE/nvidia.ko.xz"
modinfo -F sig_hashalgo "$STAGE/nvidia.ko.xz"

# 4. Install and refresh depmod
cp -f "$STAGE"/*.ko.xz "$DST/"
depmod -a "$KVER"
rm -rf "$STAGE"
echo "Installed patched modules to $DST. Reboot to load and test!"
