#!/usr/bin/env bash
set -euo pipefail

ACAD="/sys/class/power_supply/ACAD/online"
STATE="/run/nvidia-powerd-ac-state"
LOCK="/run/nvidia-powerd-ac-reset.lock"

[[ -r "$ACAD" ]] || exit 0

exec 9>"$LOCK"
flock 9

cur="$(<"$ACAD")"
prev="1"
if [[ -r "$STATE" ]]; then
    prev="$(<"$STATE")"
fi

if [[ "$cur" == "0" ]]; then
    printf '0\n' > "$STATE"
    exit 0
fi

if [[ "$cur" == "1" && "$prev" == "0" ]]; then
    printf '1\n' > "$STATE"
    sleep 2
    if [[ "$(<"$ACAD")" == "1" ]]; then
        logger -t nvidia-powerd-ac-reset "AC transitioned 0->1; running systemctl try-restart nvidia-powerd.service"
        /usr/bin/systemctl try-restart nvidia-powerd.service
    fi
fi
