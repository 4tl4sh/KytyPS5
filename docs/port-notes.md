# KytyPS5 Saros Port Notes

This branch (`saros-port-upstream`) is built on top of upstream
[`CarRamRod-963/KytyPS5`](https://github.com/CarRamRod-963/KytyPS5) (`saros` branch)
and ports the unique improvements from
[`yumlevi/KytyPS5`](https://github.com/yumlevi/KytyPS5) (`saros-port` branch).

## Features Ported from `yumlevi/KytyPS5`

### Graphics, Upscaling & Frame Generation
- **DLSS Frame Generation (NVIDIA Streamline DLSS-G, Windows RTX 40+/50+)**:
  - Compiled with NVIDIA Streamline SDK headers (`_Build/deps/streamline/sdk/include`).
  - Enabled via the native Qt Launcher (**DLSS Frame Generation**), `run-windows.ps1 -FrameGen 1..5`, or `KYTY_FRAMEGEN=1..5`.
  - Requires NVIDIA Streamline runtime DLLs (`sl.interposer.dll`, `sl.dlss_g.dll`, etc. — not bundled in this repo) placed in a `streamline/` folder next to `kyty_emulator.exe` or pointed to by `KYTY_STREAMLINE_DIR` / the launcher's **Streamline folder** setting.
  - See [docs/frame-generation.md](frame-generation.md).
- **DLSS Super Resolution for Unreal Engine titles without PS5 Pro mode**:
  - `--upscaler DLSS` (plus `--upscaler-render-percent` presets: Quality `66.6667`, Balanced `58`, Performance `50`, UltraPerformance `33.3333`) and automatic `nvngx_dlss.dll` lookup inside the Streamline folder.
  - Exposed in the native Qt Launcher and `run-windows.ps1 -Dlss <mode>`.
  - See [docs/dlss-upscaling.md](dlss-upscaling.md).
- **Unreal Engine CVars & 3D Resolution Scale**:
  - `--unreal-cvar <name>=<value|xFactor>` and `--unreal-render-scale <10..200>` (also exposed in the native Qt Launcher).
  - See [docs/unreal-settings.md](unreal-settings.md).
- **Driver Address Space Reservation & Implicit Vulkan Layer Filtering**:
  - Reserves 64 GB below 1 TB (`KYTY_DRIVER_SPACE_GB`) before guest memory mappings so NVIDIA's Streamline/DLSS driver allocations succeed on Windows.
  - Filters implicit third-party Vulkan overlay layers when Frame Generation is active (`KYTY_VULKAN_LAYERS=1` to keep, `0` to force off).
- **VRAM Simulation & Small-VRAM Allocator Tuning**:
  - `KYTY_SIMULATE_VRAM_MB` and 64 MiB VMA memory blocks on GPUs with `< 13 GiB` VRAM.
- **Private NVIDIA Shader Disk Cache**:
  - Directs NVIDIA's driver cache to `_PipelineCache/nvidia` inside the emulator's data directory.

### Performance & Scheduling
- **Lane-Local Wave64 Compute Optimization (`KYTY_LANE_LOCAL=1`)**:
  - Runs eligible wave64 compute shaders at one lane per invocation instead of emulating two 32-lane halves (verified by `lane_local_tests`).
- **Backoff Spin Lock (`KYTY_LOCK_SLEEP=1`)**:
  - `BackoffSpinLock` keeps the GPU thread spinning while letting contending host threads yield/sleep after a short spin.
- **Buffer Cache Hot-Set Tuning, Working-Set Probe & Lazy Color Metadata Flushes**:
  - Tunable hot-set limits (`KYTY_HOT_PAGES_MAX=16384`, `KYTY_HOT_WINDOW=1280`), Windows working-set trimming/probing (`KYTY_HOT_PROBE=5`), and skipping host reads on unread color metadata ranges.
- **Non-Sleeping Deferred Queue Drain (`KYTY_POP_NO_WAIT=1`)**:
  - `CommandScheduler::TryPopPendingOperations` drains ready deferred GPU operations before draws/dispatches without blocking.
- **Background Shader Compilation on Efficiency Cores (`KYTY_BACKGROUND_ECORES=1`)**:
  - Pins background pipeline compilation workers to CPU efficiency cores on Windows hybrid CPUs.
- **Guest Address Space Last-Mapping Fast Path**:
  - Skips the red-black tree walk when a protection update stays inside the thread's last-looked-up mapping.
- **Windows `mimalloc` Allocator (`KYTY_MIMALLOC`)**:
  - Automatically routes host allocations through vendored `mimalloc` v2.5.2 on Windows PCs with >= 28 GiB RAM.
- **Presentation & Input Switches**:
  - `KYTY_FLIP_WHEN_DONE=1` (VRR / flip-when-done pacing), `KYTY_PRESENT_CROP`, `KYTY_HOST_GAMEPADS=0` (skip host gamepad polling), and clean `Common::FatalExit` / `Common::QuickExit` process termination on Windows.

## Intentionally Not Ported

- **`yumlevi`'s manifest-v7 shader/plan stores (`--import-shaders` / `ooz-decode` / `--shader-pairs`)**:
  Upstream `CarRamRod-963/KytyPS5` evolved the pipeline manifest to v9 with selection feedback, driver cache coverage/rebuild, and newer shader metadata. Keeping upstream's v9 pipeline cache avoids cache-format regressions.
- **`yumlevi`'s `liveControl.cpp` benchmark/replay harness**:
  Replaced by the lightweight header-only `Common::EnvSwitch` (`src/common/envSwitch.h`), preserving `KYTY_*` environment switches without the external profiling/replay server.
