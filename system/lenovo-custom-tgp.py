#!/usr/bin/env python3
import glob
import os
import select
import signal
import subprocess
import time

PROF = "/sys/class/platform-profile/platform-profile-0/profile"
CTGP = "/sys/class/firmware-attributes/lenovo-wmi-other-0/attributes/gpu_nv_ctgp/current_value"
SPL  = "/sys/class/firmware-attributes/lenovo-wmi-other-0/attributes/ppt_pl1_spl/current_value"
SPPT = "/sys/class/firmware-attributes/lenovo-wmi-other-0/attributes/ppt_pl2_sppt/current_value"
FPPT = "/sys/class/firmware-attributes/lenovo-wmi-other-0/attributes/ppt_pl3_fppt/current_value"
SFAN_GLOB = "/sys/bus/wmi/devices/92549549-4BDE-4F06-AC04-CE8BF898DBAA-*/set_fan_table"
DGPU_RUNTIME_STATUS = "/sys/bus/pci/devices/0000:01:00.0/power/runtime_status"

AUTO_FAN_RPM = 0
CUSTOM_FAN_TABLE = "255 2 3 4 5 6 7 10 10 10 10"
FACTORY_FAN_INDICES = "1 2 3 4 5 6 7 7 7 7"
MODE_MAP = {
    "low-power": 1,
    "balanced": 2,
    "performance": 3,
    "custom": 255,
}

# Hybrid GPU thermal boost (active only in custom mode)
GPU_BOOST_ON_C = 84.0
GPU_BOOST_OFF_C = 55.0
GPU_BOOST_FAN1_RPM = 5200
GPU_BOOST_FAN2_RPM = 5500
GPU_POLL_INTERVAL_MS = 3000


def _handle_stop(signum, frame):
    raise SystemExit(0)


def find_hwmon(target_name):
    for path in glob.glob("/sys/class/hwmon/hwmon*/name"):
        try:
            with open(path) as f:
                if f.read().strip() == target_name:
                    return os.path.dirname(path)
        except OSError:
            continue
    return None


def find_sfan_path():
    matches = glob.glob(SFAN_GLOB)
    return matches[0] if matches else None


def read_str(path, default=""):
    try:
        with open(path) as f:
            return f.read().strip()
    except OSError:
        return default


def set_val(path, val, force=False):
    val_str = str(val)
    try:
        cur = None if force else read_str(path, None)
        if force or cur != val_str:
            with open(path, "w") as f:
                f.write(val_str)
            return True
    except OSError as e:
        print(f"Warning: could not update {path}: {e}", flush=True)
    return False


def write_sfan_table(spec):
    sfan = find_sfan_path()
    if not sfan:
        print("Warning: lenovo-sfan-wmi set_fan_table not found", flush=True)
        return False
    try:
        with open(sfan, "w") as f:
            f.write(spec + "\n")
        print(f"Applied EC hardware fan table: {spec}", flush=True)
        return True
    except OSError as e:
        print(f"Warning: could not write {sfan}: {e}", flush=True)
        return False


def set_fan_targets(fan1_rpm, fan2_rpm, force=False):
    hwmon = find_hwmon("lenovo_wmi_other")
    if not hwmon:
        return False
    changed = False
    for fan, rpm in (("fan1_target", fan1_rpm), ("fan2_target", fan2_rpm)):
        p = os.path.join(hwmon, fan)
        if os.path.exists(p) and set_val(p, rpm, force=force):
            changed = True
    return changed


def reset_fans_auto():
    if set_fan_targets(AUTO_FAN_RPM, AUTO_FAN_RPM):
        print("Applied fan1_target=0, fan2_target=0 (EC Auto)", flush=True)


def read_gpu_temp_c():
    # Never wake a runtime-suspended dGPU just to poll its temperature
    if read_str(DGPU_RUNTIME_STATUS) != "active":
        return None
    try:
        out = subprocess.check_output(
            [
                "nvidia-smi",
                "--query-gpu=temperature.gpu",
                "--format=csv,noheader,nounits",
            ],
            stderr=subprocess.DEVNULL,
            timeout=1.5,
            text=True,
        ).strip()
        if out:
            return float(out.splitlines()[0].strip())
    except (OSError, subprocess.SubprocessError, ValueError):
        pass
    return None


def read_profile(prof_fd):
    prof_fd.seek(0)
    return prof_fd.read().strip()


def apply_profile(prof_fd, prof):
    if prof == "max-power":
        with open(PROF, "w") as wf:
            wf.write("custom")
        time.sleep(0.05)
        prof = read_profile(prof_fd)

    reset_fans_auto()

    if prof == "custom":
        # Always force-write: NVDB() overwrites NPCF.ACBT on mode switches without
        # updating EC0.GTGP, so sysfs current_value can still read 100 while ACBT is stale.
        if set_val(CTGP, "100", force=True):
            print("Applied gpu_nv_ctgp=100 (forced) for profile=custom", flush=True)
        if set_val(SPL, "48", force=True):
            print("Applied ppt_pl1_spl=48 (forced) for profile=custom", flush=True)
        if set_val(SPPT, "43", force=True):
            print("Applied ppt_pl2_sppt=43 (forced) for profile=custom", flush=True)
        if set_val(FPPT, "53", force=True):
            print("Applied ppt_pl3_fppt=53 (forced) for profile=custom", flush=True)
        write_sfan_table(CUSTOM_FAN_TABLE)
    else:
        mode = MODE_MAP.get(prof, 2)
        write_sfan_table(f"{mode} {FACTORY_FAN_INDICES}")

    return prof


def main():
    signal.signal(signal.SIGTERM, _handle_stop)
    signal.signal(signal.SIGINT, _handle_stop)

    boost_active = False
    try:
        with open(PROF, "r") as f:
            poller = select.poll()
            poller.register(f.fileno(), select.POLLPRI | select.POLLERR)
            last_prof = apply_profile(f, read_profile(f))
            while True:
                timeout_ms = GPU_POLL_INTERVAL_MS if last_prof == "custom" else -1
                try:
                    events = poller.poll(timeout_ms)
                except InterruptedError:
                    continue

                if events:
                    prof = read_profile(f)
                    if prof != last_prof:
                        boost_active = False
                        last_prof = apply_profile(f, prof)
                        continue

                if last_prof == "custom":
                    gpu_c = read_gpu_temp_c()
                    if gpu_c is None:
                        if boost_active:
                            reset_fans_auto()
                            print("GPU boost OFF: dGPU suspended -> EC Auto (0)", flush=True)
                            boost_active = False
                    elif not boost_active and gpu_c >= GPU_BOOST_ON_C:
                        set_fan_targets(GPU_BOOST_FAN1_RPM, GPU_BOOST_FAN2_RPM, force=True)
                        print(
                            f"GPU boost ON: gpu={gpu_c:.1f}C >= {GPU_BOOST_ON_C:.0f}C -> "
                            f"fan1={GPU_BOOST_FAN1_RPM}, fan2={GPU_BOOST_FAN2_RPM} RPM",
                            flush=True,
                        )
                        boost_active = True
                    elif boost_active and gpu_c <= GPU_BOOST_OFF_C:
                        reset_fans_auto()
                        print(
                            f"GPU boost OFF: gpu={gpu_c:.1f}C <= {GPU_BOOST_OFF_C:.0f}C -> "
                            "EC Auto (0)",
                            flush=True,
                        )
                        boost_active = False
    finally:
        reset_fans_auto()


if __name__ == "__main__":
    main()
