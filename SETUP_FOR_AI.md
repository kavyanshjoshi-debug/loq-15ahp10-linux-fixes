# Autonomous Setup Runbook (For AI Assistants)

When the user resets/reinstalls Linux on this laptop and hands you this repo, execute the steps below **in order**, checking every verification step before moving on.

## Hard Safety Rules (Never Violate)
- **Ask / explain before running `sudo` or `pkexec`** commands that modify system files, kernel modules, or services.
- **Check hardware compatibility first** (Step 1). Do **not** blindly apply `83JG` power limits (`100 / 48 / 43 / 53 W`) or `SFAN` tables to a different laptop model or BIOS without checking its DSDT and `lenovo-wmi-other-0` `max_value` files.
- **Always compress signed `.ko` modules with `xz --check=crc32`** (plain `xz` defaults to CRC64 and silently fails to load on Linux).
- **Never stop/disable `nvidia-powerd.service`** (it drops the dGPU power limit to `35 W`).
- **Never force-unload modules** (`modprobe -r -f`) and never suggest `NVreg_EnableGpuFirmware=0`.
- **Never poke raw EC registers** (`/dev/ec`, `ec_sys`). Use only `lenovo-sfan-wmi` / `lenovo_wmi_other` / `platform_profile`.
- **Never poll `platform_profile` in a loop** without `POLLPRI` wakeup (triggers a ~10 Hz `GetSmartFanMode` ACPI storm).
- **Never overwrite an existing `backup-$(uname -r)/` directory.**

---

## Step 1: Preflight Check (Read-Only)
Verify the environment matches (or identify what changed after the reset):
```bash
uname -r
cat /sys/class/dmi/id/product_name /sys/class/dmi/id/product_version /sys/class/dmi/id/bios_version
mokutil --sb-state 2>/dev/null || true
ls /etc/pki/akmods/private/*.priv /etc/pki/akmods/certs/*.der 2>/dev/null || true
ls /sys/bus/wmi/devices/92549549-4BDE-4F06-AC04-CE8BF898DBAA-* 2>/dev/null || true
ls /sys/bus/wmi/devices/DC2A8805-3A8C-41BA-A6F7-092E0089CD3B-* 2>/dev/null || true
ls /sys/class/firmware-attributes/lenovo-wmi-other-0/attributes/ 2>/dev/null || true
for d in /sys/class/firmware-attributes/lenovo-wmi-other-0/attributes/*; do
  echo "$(basename "$d"): min=$(cat "$d/min_value" 2>/dev/null) def=$(cat "$d/default_value" 2>/dev/null) max=$(cat "$d/max_value" 2>/dev/null) cur=$(cat "$d/current_value" 2>/dev/null)"
done
nvidia-smi -q -d PERFORMANCE,POWER | grep -E "Driver Version|Performance State|Current Power Limit|Default Power Limit|Max Power Limit"
systemctl status nvidia-powerd.service --no-pager -l | head -n 15
```
Expected on Lenovo LOQ 15AHP10 (`83JG`, BIOS `R8CN26WW`):
- `gpu_nv_ctgp` `max=100`, `ppt_pl1_spl` `max=48`, `ppt_pl2_sppt` `max=43`, `ppt_pl3_fppt` `max=53`
- Both WMI GUIDs (`92549549-...` and `DC2A8805-...`) exist
- `nvidia-smi` shows `Default Power Limit: 35.00 W`, `Max Power Limit: 115.00 W`
- If Secure Boot is **ON** and `/etc/pki/akmods/` keys are missing, install `akmods`/`rpmfusion` and enroll the MOK key (`sudo kmodgenca -a && sudo mokutil --import /etc/pki/akmods/certs/public_key.der`, then reboot to enroll) **before** Step 3.
- Ensure `kernel-devel-$(uname -r)`, `gcc`, `make`, and `python3` are installed.
- If `lenovo-wmi-other-0` attributes differ from `100 / 48 / 43 / 53`, update `system/lenovo-custom-tgp.py` to match the machine's actual `max_value`s first.

---

## Step 2: Check Whether `PlatformRequestHandler` Spam Patch Is Still Needed
```bash
journalctl -k -b --no-pager | grep -cE "PlatformRequestHandler|PshareStatus|NV_ERR_INVALID_DATA" || true
```
- **If `0`:** Upstream driver already includes PR `#1596` — **skip** `fix_prh_pshare_status.patch`!
- **If hundreds/thousands of lines:** Check NVIDIA open driver version; if it lacks PR `#1596`, clone `NVIDIA/open-gpu-kernel-modules` matching the installed driver version, apply `fix_prh_pshare_status.patch` (or upstream PR `#1596` commit `f6cc64d`), build `modules`, update `KVER` and paths in `install_test_kmod.sh`, install (backs up originals to `backup-<KVER>/`), and reboot. Keep `rollback_kmod.sh` handy.

---

## Step 3: Build, Sign & Load `lenovo-sfan-wmi`
Update `KVER` in `lenovo-sfan-wmi/install_sfan.sh` if `$(uname -r)` is no longer `7.3.11-300.fc45.x86_64`, then:
```bash
cd lenovo-sfan-wmi
make clean && make
sudo bash install_sfan.sh
```
*(Note: if Secure Boot is OFF and no akmods key exists, install the `.ko` without signing or update `install_sfan.sh` accordingly. Always keep `xz --check=crc32`.)*

Verify:
```bash
lsmod | grep lenovo_sfan_wmi
ls -la /sys/bus/wmi/devices/92549549-4BDE-4F06-AC04-CE8BF898DBAA-*/
cat /sys/bus/wmi/devices/92549549-4BDE-4F06-AC04-CE8BF898DBAA-*/fan_table
cat /sys/bus/wmi/devices/92549549-4BDE-4F06-AC04-CE8BF898DBAA-*/full_fan
```
Expected: `fan_table`, `set_fan_table`, and `full_fan` exist; `full_fan` reads `0`; no `ACPI Error` in `dmesg`.

---

## Step 4: Install `lenovo-custom-tgp` Daemon (`115 W` + `SFAN` + `84 °C → 55 °C` Latch)
Verify syntax first:
```bash
python3 -m py_compile system/lenovo-custom-tgp.py
```
Install and enable:
```bash
sudo install -m 0755 system/lenovo-custom-tgp.py /usr/local/bin/lenovo-custom-tgp.py
sudo install -m 0644 system/lenovo-custom-tgp.service /etc/systemd/system/lenovo-custom-tgp.service
sudo systemctl daemon-reload
sudo systemctl enable --now lenovo-custom-tgp.service
```
Verify:
```bash
systemctl status lenovo-custom-tgp.service --no-pager -l
journalctl -u lenovo-custom-tgp.service -n 10 --no-pager
```
When `platform_profile` is `custom`, logs must show:
- `Applied gpu_nv_ctgp=100 (forced) for profile=custom`
- `Applied ppt_pl1_spl=48 (forced) for profile=custom`
- `Applied ppt_pl2_sppt=43 (forced) for profile=custom`
- `Applied ppt_pl3_fppt=53 (forced) for profile=custom`
- `Applied EC hardware fan table: 255 2 3 4 5 6 7 10 10 10 10`

---

## Step 5: Install `nvidia-powerd` AC Replug Workaround (`P4` Latch Fix)
```bash
sudo install -m 0755 system/nvidia-powerd-ac-reset.sh /usr/local/bin/nvidia-powerd-ac-reset.sh
sudo install -m 0644 system/nvidia-powerd-ac-reset.service /etc/systemd/system/nvidia-powerd-ac-reset.service
sudo install -m 0644 system/99-nvidia-powerd-ac-reset.rules /etc/udev/rules.d/99-nvidia-powerd-ac-reset.rules
sudo install -D -m 0644 system/10-no-start-limit.conf /etc/systemd/system/nvidia-powerd.service.d/10-no-start-limit.conf
sudo systemctl daemon-reload
sudo udevadm control --reload-rules
sudo systemctl reset-failed nvidia-powerd.service
sudo systemctl enable --now nvidia-powerd.service
```
Verify:
```bash
systemctl show nvidia-powerd.service -p ActiveState -p StartLimitIntervalUSec
```
Expected: `ActiveState=active`, `StartLimitIntervalUSec=0` (or `infinity` overridden to `0`).

---

## Step 6: End-to-End Verification
1. Switch to `custom` (`echo custom | sudo tee /sys/class/platform-profile/platform-profile-0/profile`).
2. Confirm idle `nvidia-smi -q -d POWER | grep "Current Power Limit"` shows **`100.00 W`** (not `85.00 W` or `35.00 W`!).
3. Under sustained GPU load (e.g., `llama-bench` or a game), confirm:
   - `Performance State : P0`
   - `Current Power Limit : 115.00 W`
   - `SW Power Cap : Not Active`
   - `fan1_input / fan2_input` smoothly ramp up to `4500 / 4600 RPM` (and latch `fan1_target=5200, fan2_target=5500` → `4600–4700 RPM` at `>= 84 °C`, releasing at `<= 55 °C`).
4. Confirm `lenovo-sfan-wmi` auto-loads after a reboot and `lenovo-custom-tgp.service` applies all limits cleanly.

## Step 7: Optional Tuning (Only If User Asks)
- **Fan curve:** edit `CUSTOM_FAN_TABLE` in `/usr/local/bin/lenovo-custom-tgp.py` (mode `255` + 10 indices in `[1..10]`) and `sudo systemctl restart lenovo-custom-tgp.service`.
- **Boost latch thresholds:** edit `GPU_BOOST_ON_C` (`84.0`), `GPU_BOOST_OFF_C` (`55.0`), `GPU_BOOST_FAN1_RPM` (`5200`), `GPU_BOOST_FAN2_RPM` (`5500`).
- **Kernel updates:** rebuild/re-sign `lenovo-sfan-wmi` with the new `KVER`. Check `journalctl -k -b` for `PshareStatus` spam after `akmod-nvidia` updates.
- **Note on `custom` Dynamic Boost inheritance:** `NVDB()` leaves `AMAT/ATPP/MIGA` from whichever profile was active before `custom` (`performance` seeds `tpp=40000, max=15000, min=0`). If you only get `110 W` after `balanced → custom`, toggle `performance → custom` once.

## Rollback
```bash
sudo systemctl disable --now lenovo-custom-tgp.service
sudo rm -f /etc/udev/rules.d/99-nvidia-powerd-ac-reset.rules /etc/systemd/system/nvidia-powerd-ac-reset.service /etc/systemd/system/nvidia-powerd.service.d/10-no-start-limit.conf
sudo systemctl daemon-reload && sudo udevadm control --reload-rules
sudo rmmod lenovo_sfan_wmi
# If patched nvidia kmod was installed:
sudo bash rollback_kmod.sh
```
