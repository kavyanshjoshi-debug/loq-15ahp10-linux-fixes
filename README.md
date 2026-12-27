# Lenovo LOQ 15AHP10 Linux Fixes

> **Custom personal project** built for my own laptop — **not** an official Lenovo or NVIDIA tool. Shared as-is so others with similar hardware can inspect, learn from, or adapt it at their own risk.
>
> **Resetting your laptop?** Point your AI coding assistant at this repo and tell it to follow **[SETUP_FOR_AI.md](SETUP_FOR_AI.md)**.

## Tested Hardware & Environment
- **Laptop:** Lenovo LOQ 15AHP10 (`83JG`, SKU `LENOVO_MT_83JG_BU_idea_FM_LOQ 15AHP10`)
- **BIOS / EC:** `R8CN26WW` (`1.26`)
- **CPU / iGPU:** AMD Ryzen 7 250 w/ Radeon 780M Graphics (`8C/16T`)
- **dGPU:** NVIDIA GeForce RTX 5050 Laptop GPU (`GB207M`, `10de:2dd8`, subsys `17aa:3ddc`)
- **OS:** Fedora 45 (GNOME/Wayland, UEFI Secure Boot ON)
- **Kernel:** `7.3.11-300.fc45.x86_64`
- **NVIDIA Open Driver:** `620.85.02` (CUDA UMD `13.5`)

## What This Repo Fixes
1. **Unlocks full `115 W` GPU power (`100 W` cTGP + `15 W` Dynamic Boost)** — fixes Lenovo's `NVDB()` overwriting `NPCF.ACBT` on profile switches without updating `EC0.GTGP`, by unconditionally force-writing `gpu_nv_ctgp=100` (and `48 / 43 / 53 W` CPU limits) whenever entering `custom`.
2. **Smooth native EC hardware fan curve (`lenovo-sfan-wmi/`)** — uploads `255 2 3 4 5 6 7 10 10 10 10` via Lenovo `GZFD WMAB` `SFAN` (`0x06`) instead of a steppy userspace loop (skips duplicate `4100/4400 RPM` slot `9` so `4500/4600 RPM` engages under load). Also exposes `full_fan` (`FFON`) via `WMAE`.
3. **Hybrid `84 °C → 55 °C` max-RPM latch (`system/lenovo-custom-tgp.py`)** — keeps smooth EC `SFAN` control normally; latches `fan1_target=5200, fan2_target=5500` (hits the hardware/EC cap of `4600–4700 RPM`) at `gpu_temp >= 84 °C` and holds until `<= 55 °C`, then resets to `0` (EC Auto).
4. **Fixes `nvidia-powerd` `P4` (`74–76 W`) latch on AC unplug/replug (`system/nvidia-powerd-ac-reset.*`)** — auto-restarts `nvidia-powerd` `2 s` after AC transitions `0 → 1`, and disables systemd's `StartLimitIntervalSec=infinity` / burst=5 limit (`10-no-start-limit.conf`) so repeated replugs don't leave the GPU stuck at `35 W`.
5. **Eliminates `PlatformRequestHandler` / `PshareStatus` log spam (`fix_prh_pshare_status.patch`)** — open-kernel-module patch (only needed on driver builds without upstream PR `#1596`).

## Repo Layout
| Path | Purpose |
|---|---|
| `SETUP_FOR_AI.md` | Autonomous step-by-step restore & verification runbook for AI agents |
| `lenovo-sfan-wmi/` | `lenovo_sfan_wmi.c`, `Makefile`, `install_sfan.sh` (source only) |
| `system/` | Live daemon, systemd units, udev rule, and `nvidia-powerd` drop-in |
| `fix_prh_pshare_status.patch` | Open-kernel-module spam fix (PR `#1596`) |
| `nv-acpi-log.patch` | Diagnostic ACPI logging patch used during debugging |
| `install_test_kmod.sh` / `rollback_kmod.sh` | Build/sign/install and rollback helpers for patched `nvidia` kmods |
| `bug_report.md` / `pr_description.md` | Full technical investigation notes |

## Verified Results (`llama-bench` `pp4096 -r 150`, RTX 5050 Laptop GPU)
| Config | Avg / Max avg / Peak inst | Clock avg / max | `pp4096` (tok/s) | GPU peak / steady | Fans max |
|---|---:|---:|---:|---:|---:|
| `100 W` (stale `ACBT=50W`) | `99.45 / 101.80 / 104.81 W` | `3121 / 3195 MHz` | `5699.76 ± 42.73` | `81.22 / 78.8 °C` | `4100 / 4400` |
| `115 W` (`4100/4400`) | `109.13 / 114.92 / 115.79 W` | `3159 / 3232 MHz` | `5765.09 ± 22.61` | `86.62 / 84.9 °C` | `4100 / 4400` |
| `115 W` (`4500/4600` `SFAN`) | `109.43 / 115.15 / 119.68 W` | `3163 / 3210 MHz` | `5766.79 ± 20.66` | `86.06 / 84.2 °C` | `4500 / 4600` |
| `115 W` (`84 °C → 55 °C` latch) | `109.19 / 114.78 / 114.94 W` | `3159 / 3232 MHz` | `5764.23 ± 24.70` | `85.97 °C` | `4600 / 4600` (`4700` peak) |

*(On this `83JG` RTX 5050 unit, `SFAN`, `FFON=1`, and `fan*_target=5200/5500` all cap physically at `4500–4700 RPM`.)*

## Safety Notes
- Always keep `nvidia-powerd.service` enabled — stopping it drops GPU power to `35 W`.
- Always compress signed Linux kernel modules with **`xz --check=crc32`** (plain `xz` uses CRC64 and silently fails to load).
- Never poke raw EC registers or force-unload NVIDIA kernel modules (`modprobe -r -f`).
- Personal experimental repo — no warranty; verify WMI GUIDs and power limits against your own machine's DSDT before adapting.
