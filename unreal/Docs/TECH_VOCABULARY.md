# Abyssfire UE 5.8 — Technical Vocabulary & Non-Goals

> Authoritative glossary of the actual rendering, animation, combat, audio, asset-forge, and profiling architecture used by **Abyssfire (*The Burning March*, UE 5.8)**. Keep prompts, design specs, and code reviews aligned to these exact terms—do not import generic realistic open-world 3A buzzwords.

## 1. Active Architecture & Canonical Terms

| Domain | Canonical Abyssfire Term | Implementation Location |
| --- | --- | --- |
| **Core / UE Split** | **Pure C++20 `AbyssCore` Simulation** (deterministic 60 Hz, ASCII-only, zero UE headers, `Snapshot` + `Ev*` bus) | `unreal/Source/AbyssCore/` |
| **Presentation Rules** | **Pure UE-Free `Abyss*Rules.h` Headers** (Windows-macro-safe, verified by `PureMacroShim` & `PresentationTests`) | `unreal/Source/Abyssfire/Private/**/Abyss*Rules.h` |
| **Shading & Materials** | **`AF_StylizedPBR`** (25% stylized dark-fantasy ramp floor in Emissive + 75% physically lit `MSM_DEFAULT_LIT` BaseColor + ORM) | `unreal/Scripts/abyss_content/hlsl.py`, `ue/materials.py` |
| **Terrain Shading** | **`AF_TerrainPBR`** (2K Height-Lerp splat blend + world-space Triplanar steep-slope strata detail via `T_AF_DetailNoise`) | `unreal/Scripts/abyss_content/hlsl.py`, `Private/World/AbyssTerrain.cpp` |
| **Stylized Ink** | **Inverted-Hull Screen-Space Outline** (`M_AF_Outline`, width scaled via `MPC_AF_Lighting.InkScale`, dual-slot meshes) | `unreal/Scripts/abyss_content/hlsl.py`, `Art/pipeline/immersion_pack.py` |
| **Micro-Surface Detail** | **`AF_NormalStrength` Bind-Pose Triplanar Noise** (samples shared tileable 256×256 `T_AF_DetailNoise` in `PreSkinnedPosition` space for palette meshes — zero UV swimming) | `unreal/Scripts/abyss_content/hlsl.py`, `Art/pipeline/noise_lut.py` |
| **Occlusion / Visibility** | **Temporal Bayer Dither & `FadeGhost`** (camera-to-hero screen-door occlusion fade on foreground trees/props) | `unreal/Source/Abyssfire/Private/World/AbyssZoneActor.cpp` |
| **Dynamic Lighting** | **Candela-Calibrated Hearth Lights (`<= 145 cd`) + MPC Light Slots + Shadow-Casting Spell Pool (12 lights / 2 shadow casters on Epic)** | `AbyssChapter1PresentationRules.h`, `AbyssCombatSpectacleRules.h` |
| **Texture Compression** | **Tiered BCn (Desktop) / ASTC (Mobile) + Uncompressed `TF_NEAREST` Palettes (`TMGS_NO_MIPMAPS`) + `TMGS_SIMPLE_AVERAGE` BC7 UI** | `unreal/Scripts/abyss_content/ue/textures.py`, `texture_budget.py` |
| **3D Asset Forge** | **Pure-Rust 3D Asset Forge** (`sculta` SDF sculpt → `hullyeah` manifold/normals → `bonedry` + `bonedry-ue` rigged `.ue.glb`, Blender decommissioned) | `unreal/Art/pipeline/rust_forge.py`, `immersion_pack.py` |
| **Character Animation** | **Native Worker-Thread `FAbyssAnimProxy`** (no AnimBP; Spine01 upper/lower split, `TorsoAimYawDeg`, analytic Two-Bone Foot IK, 8-way hysteresis strafe, zero-Chaos procedural bone springs) | `Private/Anim/AbyssAnimInstance.cpp`, `AbyssFootIkRules.h`, `AbyssLocomotionBlendRules.h` |
| **Combat Kinesthetics** | **Unified Priority Action Input Buffer (`Dodge > Skill > Primary`), Recovery Cancel Window, Archetype Hit-Stop (22–72 ms), Directional Camera Kick** | `AbyssCore/Private/combat/CombatInput.cpp`, `Combat.cpp`, `AbyssCombatSpectacleRules.h` |
| **VFX & Destructibles** | **Code-Driven Pooled ISM Particles + Pooled ISM Fractured Debris (`DebrisIsmPools`) + Hollow Ring Telegraph Mesh (`SM_FX_RingAnnulus`)** | `Private/Vfx/AbyssVfxSystem.cpp`, `AbyssTelegraphs.cpp`, `ue/fxmeshes.py` |
| **Spatial Acoustics** | **4-Stem Adaptive Combat Music + `ZoneGrid` Deterministic DDA Wall-Occlusion LPF + Distance Attenuation + Optional HRTF + Physiological Low-HP Heartbeat/LPF** | `Private/Audio/AbyssAudioSystem.cpp`, `AbyssAmbienceRules.h` |
| **Profiling & Smoothness** | **`AbyssPerfProbe` + Non-Play Tagged `AbyssSmoothnessRules` + `InputToDispatchMs` + `SAbyssDebugOverlay` + Xcode Metal Frame Capture** | `Private/Framework/AbyssSmoothnessRules.h`, `SAbyssDebugOverlay.cpp`, `Docs/METAL_PROFILING.md` |

---

## 2. Explicit Non-Goals Blacklist (Do NOT Recommend or Enable)

The following technologies conflict directly with Abyssfire's **stylized oblique ARPG camera (`-34°..-58°`), deterministic `AbyssCore` world generation, Pure-Rust light-mesh forge, and cross-platform Apple Silicon / iOS / Android budgets**:

- **No Nanite / Virtualized Geometry** (`r.Nanite.ProjectEnabled=False`, `build_nanite=False`): breaks `Inverted-Hull` extruded outline materials and is unsupported on mobile targets.
- **No Hardware Ray Tracing / Real-Time Path Tracing** (`r.RayTracing=False`, `r.Lumen.HardwareRayTracing=False`): incompatible with cross-platform mobile budgets and unnecessary for stylized dark-fantasy lighting.
- **No UE Physics `PhysicsAsset` Ragdolls or World Collision Meshes**: all zone terrain/walls/props run `NoCollision`; deterministic `AbyssCorpses` ash husks & `Rise` animations require pose determinism, not Chaos ragdolls. (Use worker-thread bone springs and `ZoneGrid` DDA queries instead.)
- **No World Partition / Open-World Streaming / Mass ECS**: `L_Main` is a single minimal persistent map; zones are deterministically built/torn down by `UAbyssWorldBuilder` from `AbyssCore::ZoneGrid`.
- **No FFT Ocean / Navier-Stokes / SPH Fluids**: water is shallow stylized streams/pools (`TileWater=3`) shaded with vertex-depth & procedural foam.
- **No Pivot Painter / Interactive Grass Physics / Heavy Physical Sky Scattering**: oblique camera rarely views sky domes; concise vertex wind sway + culled HISM dressing (28–42 m) matches the art style at a fraction of the cost.
- **No Motion Blur / Auto-Exposure / Chromatic Aberration / Film Grain** (`DefaultEngine.ini`): intentionally disabled to preserve combat readability, outline crispness, and 120 Hz clarity.
- **No Neural Materials / Black-Box AI Scene Assembly**: Abyssfire's strength is reproducible, unit-tested, deterministic code + Pure-Rust procedural forging.
