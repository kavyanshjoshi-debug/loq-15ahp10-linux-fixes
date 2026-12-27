#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
KVER="${KVER:-$(uname -r)}"
SRC="${SCRIPT_DIR}/lenovo_sfan_wmi.ko"
DST="/lib/modules/${KVER}/extra/lenovo-sfan-wmi"
SIGN="/usr/src/kernels/${KVER}/scripts/sign-file"
STAGE="/tmp/lenovo-sfan-stage"

PRIV="$(find /etc/pki/akmods/private -maxdepth 1 -name '*.priv' | head -n1)"
PUB="$(find /etc/pki/akmods/certs -maxdepth 1 -name '*.der' | head -n1)"
[[ -r "$PRIV" && -r "$PUB" ]] || { echo "ERROR: akmods MOK key/cert not found"; exit 1; }
[[ -x "$SIGN" ]] || { echo "ERROR: sign-file not found"; exit 1; }
[[ -f "$SRC" ]] || { echo "ERROR: $SRC not built"; exit 1; }

rm -rf "$STAGE"
mkdir -p "$STAGE" "$DST"
cp "$SRC" "$STAGE/lenovo_sfan_wmi.ko"
strip --strip-debug "$STAGE/lenovo_sfan_wmi.ko"
"$SIGN" sha256 "$PRIV" "$PUB" "$STAGE/lenovo_sfan_wmi.ko"
xz --check=crc32 -T0 -z "$STAGE/lenovo_sfan_wmi.ko"

modinfo -F signer "$STAGE/lenovo_sfan_wmi.ko.xz"
modinfo -F sig_hashalgo "$STAGE/lenovo_sfan_wmi.ko.xz"

rmmod lenovo_sfan_wmi 2>/dev/null || true
cp -f "$STAGE/lenovo_sfan_wmi.ko.xz" "$DST/"
depmod -a "$KVER"
modprobe lenovo_sfan_wmi
rm -rf "$STAGE"
echo "Loaded lenovo_sfan_wmi cleanly!"
