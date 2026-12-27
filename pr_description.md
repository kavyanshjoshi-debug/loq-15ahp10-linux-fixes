# PR Title
`kernel/platform: guard PshareStatus runtime updates with !bInit and avail mask`

## Summary
Fixes continuous `NV_ERR_INVALID_DATA (0x25)` assertion spam (~1,360 lines / 5 s) in `_pfmreqhndlrCallPshareStatus()` on laptops whose SBIOS reports `NLIM=1` (GPS `fn=32`) and `_STATUS_TGPU=1` / `_STATUS_PPMD=0` (GPS `fn=42`), such as the Lenovo LOQ 15AHP10 (`83JG`, BIOS `R8CN26WW`).

Related issues: `#1360` (and similar `PlatformRequestHandler` / `PshareStatus` reports `#1549`, `#1687`).

## Root Cause
In `src/nvidia/src/kernel/platform/platform_request_handler_ctrl.c` (`_pfmreqhndlrCallPshareStatus`), the `bSystemParamLimitUpdate` block:
1. Ran even when `bInit == NV_TRUE`, unlike the `bEDPpeakLimitUpdateRequest` and `bUserConfigTGPmodeRequest` checks directly above it (which already guard with `&& !bInit`).
2. Unconditionally reset and queried both `TGPU` and `PPMD` sensors without checking `pPfmreqhndlrData->PFMREQHNDLRShareParamsAvailMask`.

On systems where `_STATUS_PPMD` is `0` (not supported by SBIOS), `_pfmreqhndlrUpdatePpmdLimit()` repeatedly returns `NV_ERR_INVALID_DATA (0x25)` and triggers continuous assertions at `platform_request_handler_ctrl.c:2118` and `:1505`.

## Change
- Add `&& !bInit` to the `if (pPfmreqhndlrData->PFMREQHNDLRACPIData.bSystemParamLimitUpdate)` guard.
- Gate the `TGPU` counter reset and `_pfmreqhndlrUpdateTgpuLimit()` call on `FLD_TEST_DRF(0000_CTRL_PFM_REQ_HNDLR, _PSHARE_PARAMS_STATUS, _TGPU, _TRUE, pPfmreqhndlrData->PFMREQHNDLRShareParamsAvailMask)`.
- Gate the `PPMD` counter reset and `_pfmreqhndlrUpdatePpmdLimit()` call on `FLD_TEST_DRF(0000_CTRL_PFM_REQ_HNDLR, _PSHARE_PARAMS_STATUS, _PPMD, _TRUE, pPfmreqhndlrData->PFMREQHNDLRShareParamsAvailMask)`.

## Testing
- Built against `620.85.02` (`f6913565e860631c94879f463d0f3e0a7e7da9e2`) on Fedora 45, kernel `7.3.11-300.fc45.x86_64`, RTX 5050 Laptop GPU (`GB207M`, `10de:2dd8`, subsys `17aa:3ddc`), BIOS `R8CN26WW`.
- Before patch: `~1,360` kernel log lines / 5 s of:
  ```text
  NVRM: nvAssertOkFailedNoLog: Assertion failed: Invalid data passed [NV_ERR_INVALID_DATA] (0x00000025) returned from PlatformRequestHandler failed to get platform power mode from SBIOS @ platform_request_handler_ctrl.c:2118
  NVRM: nvAssertOkFailedNoLog: Assertion failed: Invalid data passed [NV_ERR_INVALID_DATA] (0x00000025) returned from PshareStatus @ platform_request_handler_ctrl.c:1505
  ```
- After patch (booted under UEFI Secure Boot, running continuously for >2 hours):
  ```text
  $ journalctl -k -b --no-pager | grep -cE "PlatformRequestHandler|PshareStatus"
  0
  ```
- Normal GPU operation, `nvidia-powerd`, RTD3 runtime suspend/resume, and `P0` (`13001 MHz`, `100 W`) boost verified unaffected.
- Also verified via `bpftrace` on the affected laptop that `GPS fn=32` returns `INT=0x1` (`NLIM=1, PSLS=0`) and `GPS fn=42` (`Arg3=02 01 00 00`) returns `RETN=0x0102` (`_STATUS_TGPU=1, _STATUS_PPMD=0, TGPU=0x57` = `87 °C`).

*(Note: A separate `nvidia-powerd` `P4` clock-latch bug on AC unplug/replug in `custom` mode is NOT caused by this code and will be filed as a separate issue.)*
