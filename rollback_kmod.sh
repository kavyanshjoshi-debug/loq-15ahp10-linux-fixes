#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
KVER="${KVER:-$(uname -r)}"
DST="/lib/modules/${KVER}/extra/nvidia"
BAK="${SCRIPT_DIR}/backup-${KVER}"

[[ -d "$BAK" ]] || { echo "ERROR: Backup directory $BAK not found"; exit 1; }
cp -f "$BAK"/*.ko.xz "$DST/"
depmod -a "$KVER"
echo "Restored original Fedora modules to $DST. Reboot to load originals."
