# Apple Silicon Metal Frame Capture & GPU Profiling Runbook

Practical runbook for capturing and inspecting GPU frames, shader stalls, overdraw, and unified-memory budgets in *Abyssfire* (UE 5.8.3 / Metal SM6 / Apple Silicon arm64).

## 1. Quick In-Game Telemetry (No Xcode Required)

Toggle the runtime debug overlay with **`` ` ``** (tilde/backtick) or **F3** (`Settings -> Gameplay -> Perf & Debug`):

- **Line 1 (`FPS / 1% Low / ms`)**: 120-frame rolling average and P99 frame time.
- **Line 2 (`GT / RT / GPU`)**: Game Thread, Render Thread, and RHI GPU frame times.
- **Line 3 (`Draw / Tris / Tier`)**: Total RHI draw calls, triangle count, quality tier, viewport size, and `r.ScreenPercentage`.
- **Line 4 (`RAM / Camera`)**: Physical unified memory footprint and camera zoom/yaw/pitch.
- **Line 5 (`TexPool / Debris / InLat`)**: `r.Streaming.PoolSize`, active ISM fractured-debris batch/chunk count (`<= 4` batches for 48 shards), and live combat `Input-to-Dispatch` p50/p95 latency (ms).

Useful UE console commands (`~` in Development builds):

```text
stat unit
stat gpu
stat rhi
stat Streaming
stat Niagara
ProfileGPU
r.VisualizeOverdraw 1       // 0 to disable; verify boss arena interior is clean with SM_FX_RingAnnulus
```

## 2. Capturing a Metal `.gputrace` in Xcode

1. Open Xcode -> **File -> Open** `/Users/feuvan/src/feuvan/abyssfire/unreal/Abyssfire.xcodeproj` (or attach directly to a running Development/Test `.app` via **Debug -> Attach to Process**).
2. Alternatively, launch Development from terminal with Metal capture enabled:
   ```bash
   MTL_CAPTURE_ENABLED=1 "/Users/Shared/Epic Games/UE_5.8/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor" \
     "/Users/feuvan/src/feuvan/abyssfire/unreal/Abyssfire.uproject" -game -windowed -ResX=1920 -ResY=1080
   ```
   To validate shader bounds & Metal API contracts during shader edits, append `-metaldebuglayer` (or set `r.Metal.ShaderValidation=1` — note: adds significant CPU overhead, turn off for timing captures).
3. Trigger a capture via Xcode's **Capture GPU Workload** button (camera icon in Debug bar) during a high-load scenario:
   - Boss arena ring active (`SM_FX_RingAnnulus`) + 20+ enemies + 3+ destructible props shattering (`AbyssDebrisISM_*`) + dynamic spell lights.

## 3. What to Inspect in Metal Counters & Dependencies

| Check | Target (M1 / M2 / M3 1080p High) | Where to Look in `.gputrace` |
| --- | --- | --- |
| **Total GPU Frame Time** | `< 14.0 ms` (60 FPS locked) | Summary -> GPU Timeline |
| **BasePass Fragment Cost** | `< 4.5 ms` | Pass List -> `BasePass` -> Shader Profiler (`AF_TerrainPBR`, `AF_NormalStrength`, `AF_StylizedPBR`) |
| **Translucent Overdraw** | Zero interior fill on `Arena` / `Ring` decals | `Translucency` pass -> Geometry viewer on `SM_FX_RingAnnulus` vs `SM_FX_Quad` |
| **Debris Draw Calls** | `<= 4` ISM draws for up to 48 chunks | `BasePass` -> filter `AbyssDebrisISM_` |
| **Shadow Pass (`VSM` / CSM)** | `< 2.5 ms`; Early-Z active on opaque `M_AF_Toon` / `M_AF_Outline` | `ShadowDepths` -> verify opaque characters do NOT invoke masked `OpacityMask` |
| **Unified Memory / Textures** | Resident cooked textures `< 450 MiB` Desktop (`< 225 MiB` Mobile ASTC) | Memory viewer + CI `test_texture_budget.py` |
| **Input-to-Dispatch Latency** | `p50 < 16.7 ms`, `p95 < 25 ms` | F3 HUD `InLat` / autotest `report.json` |

## 4. Common Bottleneck Signatures & Fixes

- **Spike in `BasePass` on steep canyon walls**: check `SlopeStrataStrength` and `DetailNoise` sample divergence in `AF_TerrainPBR` (`ddx`/`ddy` must stay outside `if (stAmp > 0.005)`).
- **High `Translucency` fragment time during Valdras / boss fights**: confirm `SM_FX_RingAnnulus` is cooked under `/Game/Abyssfire/FX/SM_FX_RingAnnulus` (`build_content.sh --only fxquad`) and bound on Arena/Ring decals.
- **Shadow draw-call spikes when props shatter**: verify `DebrisIsmPools` batches shards by `UStaticMesh` (`Debris <= 4b` in F3 overlay) rather than spawning per-chunk components.
- **Shader hitch on first hit / dissolve / telegraph**: verify PSO precaching (`WarmAshPipelines` / hidden telegraph quad warm-up) and run `build_content.sh --shaders` to populate the local DDC.
