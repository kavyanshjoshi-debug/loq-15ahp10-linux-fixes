# [620.85.02 / GB207M] `nvidia-powerd` latches GPU at `P4` (`9001 MHz` / `~75 W`) after AC unplug/replug in `custom` mode (cleared instantly by restarting `nvidia-powerd`)

## System Information
- **Laptop:** Lenovo LOQ 15AHP10 (`83JG`, SKU: `LENOVO_MT_83JG_BU_idea_FM_LOQ 15AHP10`)
- **BIOS / EC:** `R8CN26WW` (`04/10/2025`), Platform Firmware Revision `1.26`, EC Firmware Revision `1.26` (latest available from Lenovo)
- **dGPU:** NVIDIA GeForce RTX 5050 Laptop GPU (`GB207M`, `10de:2dd8`, subsystem `17aa:3ddc`)
- **iGPU:** AMD HawkPoint1 (`Radeon 760M / 780M Graphics`, `1002:1900`, `amdgpu`)
- **OS:** Fedora 45 (Wayland / GNOME)
- **Kernels tested:** `7.3.8-300.fc45.x86_64`, `7.3.9-300.fc45.x86_64`, `7.3.11-300.fc45.x86_64`
- **NVIDIA Driver:** `620.85.02` (NVIDIA UNIX Open Kernel Module, CUDA UMD `13.5`)
- **Power daemon:** `nvidia-powerd` 2.0 (build 1) enabled and running

## Summary
On Lenovo LOQ 15AHP10 (`83JG`), unplugging AC power while in `custom` platform profile under load (which auto-switches to `balanced` and triggers a `~2.003 s` `HW Power Braking` pulse) and replugging AC (returning to `custom`) causes **`nvidia-powerd`** to latch into a stale state that caps the RTX 5050 Laptop GPU at **`P4` (`9001 MHz` memory clock, `2932–2992 MHz` core, `74–76 W`)** despite `Current Power Limit: 100.00 W`, `ACAD=1`, `profile=custom`, and `53–55 °C`.

- The latch **survives**: `Fn+Q` / `platform_profile` cycling, `nvidia-smi --lock-memory-clocks=12001,12001`, `s2idle` suspend/resume, **full RTD3 GPU runtime suspend/resume**, fixing the `PlatformRequestHandler` / `PshareStatus` kernel log spam (`0` lines), and removing a userspace polling storm (`0` spurious ACPI notify events).
- The latch is **cleared immediately** by `systemctl restart nvidia-powerd.service` — no reboot, no driver reload, no EC reset required.

## Exact Reproduction Steps
1. Boot on AC with `nvidia-powerd` running (`P0` / `13001 MHz` / `98–107 W` works normally under `100%` SM load).
2. Switch to `custom` `platform_profile` and run a sustained GPU load (`~3388 MB` VRAM, `100%` SM).
3. Unplug AC (system auto-switches to `balanced`; fires a deterministic `~2.003 s` `HW Power Braking` pulse).
4. Replug AC (returns to `custom`, `ACAD=1`).
5. Run the GPU load again: GPU is latched at **`P4` (`9001 MHz`, `2932–2992 MHz`, `74–76 W / 100.00 W`, `SW Power Cap: Active`)**.
6. Run `sudo systemctl restart nvidia-powerd.service` and re-check the exact same load: GPU immediately returns to **`P0` (`13001 MHz`, `3150–3210 MHz`, `98–100 W / 100.00 W`)**.

## Verified Before / After (Same Boot `Dec 26`, Kernel `7.3.11`, No Reboot)
Baseline conditions during capture:
- `PlatformRequestHandler` / `PshareStatus` log spam count (`journalctl -k -b`): **`0`** (patched `620.85.02` with `fix_prh_pshare_status.patch`)
- Spurious ACPI notify/NVPCF events (`6 s` `bpftrace` capture): **`0` `NOTIFY_EVENT`, `0` `NVPCF_EVENT`, `0` `NPCF` calls**, only `2` DSM calls (`GPS fn=18`, `GPS fn=42`)
- `runtime_suspended_time` advanced `401583 → 406388 ms` (`+4.8 s` full RTD3 GPU power-off) between latch and load test — **latch survived RTD3**

| Metric | Latched (before `restart nvidia-powerd`) | Recovered (immediately after `restart nvidia-powerd`) |
|---|---|---|
| Performance State | **`P4`** | **`P0`** |
| Memory Clock | **`9001 MHz`** | **`13001 MHz`** |
| Graphics Clock | `2932–2992 MHz` | **`3150–3210 MHz`** |
| Power Draw / Limit | **`74–76 W / 100.00 W`** | **`99.42 W avg (98–100 W) / 100.00 W`** |
| GPU Temp / SM | `53–55 °C`, `92–100%` | `59–62 °C`, `91–100%` |
| `HW Power Braking` | `0 us` | `0 us` |
| Idle wake `mclk` at `1492 MHz` core | `9001 MHz` (`8.09 W`) | **`13001 MHz` (`9 W`)** |

## Raw `nvidia-smi dmon` Output
### Before `systemctl restart nvidia-powerd.service` (`12:17`, post-RTD3)
```text
# Idx      W      C      C      %      %      %      %      %      %    MHz    MHz     MB     MB     MB   MB/s   MB/s
    0     75     53      -    100     20      0      0      0      0   9001   2947   3388      4      0      6     15
    0     74     53      -    100     20      0      0      0      0   9001   2940   3388      4      0      5      1
    0     74     53      -     92     18      0      0      0      0   9001   2992   3388      4      0      6     16
    0     74     54      -    100     20      0      0      0      0   9001   2932   3388      4      0      5      1
    0     75     54      -    100     19      0      0      0      0   9001   2977   3388      4      0      5     14
    0     75     55      -    100     18      0      0      0      0   9001   2977   3388      4      0      5      1
```

### After `systemctl restart nvidia-powerd.service` (`12:19`, same load)
```text
# Idx      W      C      C      %      %      %      %      %      %    MHz    MHz     MB     MB     MB   MB/s   MB/s
    0     99     59      -     98     15      0      0      0      0  13001   3157   3388      4      0      6     14
    0     99     60      -    100     15      0      0      0      0  13001   3150   3388      4      0      5      1
    0    100     61      -    100     14      0      0      0      0  13001   3202   3388      4      0      5     15
    0     99     61      -    100     14      0      0      0      0  13001   3195   3388      4      0      5      4
    0    100     62      -     91     14      0      0      0      0  13001   3210   3388      4      0      5     14
    0     98     62      -    100     15      0      0      0      0  13001   3165   3388      4      0      5      2
```

## ACPI / Driver Isolation Checks
- **AC hotplug events do fire inside the NVIDIA driver (`bpftrace`):**
  - Unplug (`01:04:55`): `nv_acpi_powersource_hotplug_event(0x80)` and `(0x0)` fired and called `acpi_evaluate_integer("_PSR")`.
  - Replug (`01:05:04`): `nv_acpi_powersource_hotplug_event(0x80)` and `(0x0)` fired and called `acpi_evaluate_integer("_PSR")`.
  - `ACAD/online` reads `1` (the single `_PSR` device in DSDT); `HW Power Braking` incremented by `+2,003,250 us` (`4015351 → 6018601 us`).
  - `NOTIFY_EVENT` was `0xd1` (`AUX_POWER_STATE_P0`) only — **never `0xd5` (`P4`)**.
  - *(Note: `kretprobe` does not fire on kernel `7.3.11`, so the literal `_PSR` return value inside the hotplug callback could not be printed; however `ACAD/online` evaluates the same `_PSR` method and `s2idle` resume re-runs `_PSR` + `RmPowerSourceChangeEvent` without clearing the latch.)*
- **Separate open-source driver issue (FIXED locally, NOT the cause of `P4`):**
  - In `src/nvidia/src/kernel/platform/platform_request_handler_ctrl.c:2468-2491` (`_pfmreqhndlrCallPshareStatus`), missing `&& !bInit` (Issue `#1360`) and missing `PFM_REQ_HNDLRShareParamsAvailMask` checks for `_STATUS_TGPU` / `_STATUS_PPMD` caused ~1,360 lines / 5 s of `NV_ERR_INVALID_DATA (0x25)` assertions because `GPS fn=32` returns `NLIM=1` while `GPS fn=42` returns `RETN=0x0102` (`_STATUS_TGPU=1`, `_STATUS_PPMD=0`, `TGPU=87 °C`).
  - Patching those checks reduced kernel log spam to **`0` lines**, but did **not** prevent the `P4` latch (submitted separately as a PR).
- **Separate Lenovo `R8CN26WW` BIOS quirks (for completeness):**
  - `ssdt10.dsl:1500` (`PEGP.GPS` `Case (0x13)`): bare `NVD1` is missing the `\_SB.PCI0.LPC0.EC0.` prefix (causes a single boot-time `AE_NOT_FOUND` abort, skipping initial `Notify 0xD1..0xD5`).
  - `dsdt.dsl:17231` (`NVDB()`): `GZ44 == 0x03` (`custom`) only sets `DBAC = 0` and inherits `ACBT/ATPP/AMAT/AMIT` from the previous mode (`balanced`: `TGPA=30W, TPPA=30W, MAGA=+15W, MIGA=-10W`; `performance`: `TGPA=50W, TPPA=40W, MAGA=+15W, MIGA=0W`). Live `NPCF fn=2` confirmed `TGPA` changed from `50.0 W (90 01)` to `30.0 W (f0 00)` on unplug and remained `30.0 W` immediately after replug.
- **Unrelated host configuration notes:**
  - Stopping `nvidia-powerd` drops `Current Power Limit` to `35.00 W` (default floor), so keeping it running is required.
  - Same NVML clock offsets (`+400 MHz` core / `+2000 MHz` mem on `NVML_PSTATE_0`) were active on both `P4` and `P0` runs.
  - `s2idle` resume resets `HW Power Braking` to `0 us` but does **not** clear `P4` because `nvidia-powerd` keeps running across `s2idle` and RTD3.
  - A separate local userspace script (`lenovo-custom-tgp.py`) previously had an unread `POLLPRI` bug causing ~10 Hz `GetSmartFanMode` / `0xD1` / `0xC0` polling; fixing it reduced spurious events to `0`, and `P4` still reproduced identically.

## Expected Behavior
After AC is unplugged and replugged (and `profile` returns to `custom` / `Current Power Limit: 100.00 W`), `nvidia-powerd` should release any transient battery / power-brake clamp so the GPU boosts to `P0` (`13001 MHz` memory, `~100 W`) without requiring a manual `systemctl restart nvidia-powerd.service`.

## Workaround
```bash
sudo systemctl restart nvidia-powerd.service
```
Immediately restores `P0` (`13001 MHz`, `~100 W`) without rebooting.
