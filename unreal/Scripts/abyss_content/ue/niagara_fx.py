"""UE 5.8 Native `UNiagaraSystem` GPU VFX Builder (`unreal/Scripts/abyss_content/ue/niagara_fx.py`).

Authors cooked `UNiagaraSystem` assets under `/Game/Abyssfire/VFX/Niagara/`:
- Weapon trails: `NS_WeaponTrail_Ember`, `NS_WeaponTrail_Frost`, `NS_WeaponTrail_Shadow`
- Combat impacts & elemental reactions: `NS_ParryClash`, `NS_ShatterIce`, `NS_DetonateFire`, `NS_OverloadArc`
- Class awakening & tiered loot pillars: `NS_Awakening_Burst`, `NS_LootBeam_Legendary`, `NS_LootBeam_Set`, `NS_LootBeam_Rare`

Duplicates verified UE 5.8 engine Niagara System templates (`/Niagara/DefaultAssets/Templates/Systems/*`) so every
system ships with real active emitters (never an empty 0-emitter shell), binds a dedicated additive FX Material
Instance (`MI_AF_FX_<System>`, parent `M_AF_FX_Additive`) referencing the 8x8 pyro/ice/lightning flipbooks or glow/
spark/beam sprites, configures `User.Color` for C++ runtime tint overrides (`UAbyssVfxSystem`), and verifies
`emitter_count >= 1`.
"""
from __future__ import annotations

import hashlib
import json
from dataclasses import dataclass
from typing import Any

import unreal

from .. import paths
from ..manifest import hex_to_linear
from ..report import BuildReport
from .core import Editor, linear_color

TAG_NIAGARA = "AbyssNiagaraFingerprint"
TAG_NIAGARA_SPEC = "AbyssNiagaraSpec"
NIAGARA_VERSION = "niagara-3a-v2"

# Verified UE 5.8 engine Niagara System templates under /Niagara/DefaultAssets/Templates/Systems/
TEMPLATE_CANDIDATES: dict[str, tuple[str, ...]] = {
    "ribbon": (
        "/Niagara/DefaultAssets/Templates/Systems/AttributeReaderTrails",
        "/Niagara/DefaultAssets/Templates/Systems/DirectionalBurst",
    ),
    "burst": (
        "/Niagara/DefaultAssets/Templates/Systems/DirectionalBurst",
        "/Niagara/DefaultAssets/Templates/Systems/RadialBurst",
    ),
    "flipbook": (
        "/Niagara/DefaultAssets/Templates/Systems/SimpleExplosion",
        "/Niagara/DefaultAssets/Templates/Systems/RadialBurst",
    ),
    "beam": (
        "/Niagara/DefaultAssets/Templates/Systems/DirectionalBurst",
        "/Niagara/DefaultAssets/Templates/Systems/RadialBurst",
    ),
}


@dataclass(frozen=True)
class NiagaraSystemSpec:
    name: str
    emitter_kind: str              # "ribbon" | "burst" | "flipbook" | "beam"
    color_hex: str
    secondary_hex: str
    flipbook_texture: str          # T_FX_Flipbook_*_8x8 or T_FX_Glow / T_FX_Spark / T_FX_Beam
    curl_texture: str              # T_FX_CurlNoise_512 or ""
    spawn_count: int
    lifetime_sec: float
    subuv_grid: tuple[int, int] = (1, 1)


NIAGARA_SYSTEMS: tuple[NiagaraSystemSpec, ...] = (
    NiagaraSystemSpec("NS_WeaponTrail_Ember", "ribbon", "#FF8A2A", "#FFD08A", "T_FX_Glow", "T_FX_CurlNoise_512", 48, 0.24),
    NiagaraSystemSpec("NS_WeaponTrail_Frost", "ribbon", "#76C4E8", "#E2F8FF", "T_FX_Glow", "T_FX_CurlNoise_512", 44, 0.26),
    NiagaraSystemSpec("NS_WeaponTrail_Shadow", "ribbon", "#6C2E9C", "#D896FF", "T_FX_Glow", "T_FX_CurlNoise_512", 44, 0.28),
    NiagaraSystemSpec("NS_ParryClash", "burst", "#FFD878", "#FFF6DC", "T_FX_Spark", "T_FX_CurlNoise_512", 64, 0.35),
    NiagaraSystemSpec("NS_ShatterIce", "flipbook", "#78D0FA", "#FFFFFF", "T_FX_Flipbook_Ice_8x8", "T_FX_CurlNoise_512", 40, 0.65, (8, 8)),
    NiagaraSystemSpec("NS_DetonateFire", "flipbook", "#FF5E22", "#FFE088", "T_FX_Flipbook_Pyro_8x8", "T_FX_CurlNoise_512", 52, 0.85, (8, 8)),
    NiagaraSystemSpec("NS_OverloadArc", "flipbook", "#A878FF", "#EEF4FF", "T_FX_Flipbook_Lightning_8x8", "T_FX_CurlNoise_512", 36, 0.45, (8, 8)),
    NiagaraSystemSpec("NS_Awakening_Burst", "flipbook", "#FF9A2E", "#FFD68A", "T_FX_Flipbook_Pyro_8x8", "T_FX_CurlNoise_512", 96, 1.20, (8, 8)),
    NiagaraSystemSpec("NS_LootBeam_Legendary", "beam", "#FF9E2C", "#FFF0B8", "T_FX_Beam", "T_FX_CurlNoise_512", 32, 1.60),
    NiagaraSystemSpec("NS_LootBeam_Set", "beam", "#4CE07A", "#D8FFE6", "T_FX_Beam", "T_FX_CurlNoise_512", 28, 1.50),
    NiagaraSystemSpec("NS_LootBeam_Rare", "beam", "#5CA8FF", "#DCEEFF", "T_FX_Beam", "T_FX_CurlNoise_512", 24, 1.40),
    # Wave 2 — Abyss Labyrinth 2.0, Run Boons & Boss Unique Active Proc GPU VFX
    NiagaraSystemSpec("NS_AF_LabyrinthRiftPortal", "flipbook", "#8E3BFF", "#FF7A26", "T_FX_Flipbook_Lightning_8x8", "T_FX_CurlNoise_512", 72, 1.80, (8, 8)),
    NiagaraSystemSpec("NS_AF_BoonAcquire", "beam", "#FFD25A", "#FFF4CC", "T_FX_Beam", "T_FX_CurlNoise_512", 64, 1.35),
    NiagaraSystemSpec("NS_AF_Unique_EmberbrandWave", "flipbook", "#FF6A1E", "#FFE082", "T_FX_Flipbook_Pyro_8x8", "T_FX_CurlNoise_512", 80, 0.90, (8, 8)),
    NiagaraSystemSpec("NS_AF_Unique_OathNova", "flipbook", "#FF8E2B", "#FFF0B8", "T_FX_Flipbook_Pyro_8x8", "T_FX_CurlNoise_512", 88, 0.95, (8, 8)),
    NiagaraSystemSpec("NS_AF_Unique_BellToll", "burst", "#9C4EFF", "#E6C8FF", "T_FX_Spark", "T_FX_CurlNoise_512", 72, 0.85),
    NiagaraSystemSpec("NS_AF_Unique_GraveEruption", "flipbook", "#C4A478", "#FF6228", "T_FX_Flipbook_Pyro_8x8", "T_FX_CurlNoise_512", 68, 0.90, (8, 8)),
    NiagaraSystemSpec("NS_AF_Unique_AbyssVolley", "ribbon", "#A448FF", "#F0D8FF", "T_FX_Glow", "T_FX_CurlNoise_512", 56, 0.45),
    NiagaraSystemSpec("NS_AF_Unique_AshPhoenix", "flipbook", "#FFAA2E", "#FFF5C8", "T_FX_Flipbook_Pyro_8x8", "T_FX_CurlNoise_512", 112, 1.45, (8, 8)),
    # Wave 3 — Dynamic Breach Fissure Incursions & Visual Armor Tier Progression GPU VFX
    NiagaraSystemSpec("NS_AF_BreachFissureIdle", "flipbook", "#B8245E", "#9E3BFF", "T_FX_Flipbook_Lightning_8x8", "T_FX_CurlNoise_512", 76, 2.20, (8, 8)),
    NiagaraSystemSpec("NS_AF_BreachWavePulse", "burst", "#A632E8", "#E6284C", "T_FX_Spark", "T_FX_CurlNoise_512", 96, 0.95),
    NiagaraSystemSpec("NS_AF_BreachSealBurst", "flipbook", "#FFD058", "#B456FF", "T_FX_Flipbook_Pyro_8x8", "T_FX_CurlNoise_512", 120, 1.50, (8, 8)),
    NiagaraSystemSpec("NS_AF_ArmorTierForge", "beam", "#FFAE34", "#FFF4C4", "T_FX_Beam", "T_FX_CurlNoise_512", 84, 1.40),
    # Wave 4 — Chapter 2 Hanging Wood, Volgan Eclipse Boss & Boss Unique GPU VFX
    NiagaraSystemSpec("NS_AF_EclipseMoonRing", "flipbook", "#8C52FF", "#D8E4F8", "T_FX_Flipbook_Lightning_8x8", "T_FX_CurlNoise_512", 96, 2.20, (8, 8)),
    NiagaraSystemSpec("NS_AF_MoonbitePool", "flipbook", "#6A34CC", "#B8D8F2", "T_FX_Flipbook_Ice_8x8", "T_FX_CurlNoise_512", 64, 1.85, (8, 8)),
    NiagaraSystemSpec("NS_AF_Unique_EclipseHowl", "burst", "#9E4EFF", "#E8EEFF", "T_FX_Spark", "T_FX_CurlNoise_512", 104, 1.05),
    NiagaraSystemSpec("NS_AF_Unique_CantorChoir", "beam", "#B48CFF", "#EFF4FF", "T_FX_Beam", "T_FX_CurlNoise_512", 80, 1.30),
)


def _fingerprint(spec: NiagaraSystemSpec) -> str:
    payload = (f"{NIAGARA_VERSION}:{spec.name}:{spec.emitter_kind}:{spec.color_hex}:{spec.secondary_hex}:"
               f"{spec.flipbook_texture}:{spec.curl_texture}:{spec.spawn_count}:{spec.lifetime_sec:.3f}:{spec.subuv_grid}")
    return hashlib.sha256(payload.encode("utf-8")).hexdigest()


def _fx_material_name(spec: NiagaraSystemSpec) -> str:
    """Computes clean MI_AF_FX_<Stem> name without double-prefixing NS_AF_* systems."""
    stem = spec.name.removeprefix("NS_AF_").removeprefix("NS_")
    return f"MI_AF_FX_{stem}"


def _ensure_fx_material_instance(ed: Editor, spec: NiagaraSystemSpec, report: BuildReport) -> Any | None:
    """Creates/updates MI_AF_FX_<Name> (parent M_AF_FX_Additive) binding the system's flipbook/sprite texture."""
    mi_name = _fx_material_name(spec)
    parent = ed.load(f"{paths.FX_MATERIALS_DIR}/{paths.M_FX_ADDITIVE}")
    if parent is None:
        return None
    mi, created = ed.create(
        mi_name,
        paths.INSTANCES_DIR,
        unreal.MaterialInstanceConstant,
        unreal.MaterialInstanceConstantFactoryNew(),
    )
    changed = created
    if mi.get_editor_property("parent") != parent:
        ed.mel.set_material_instance_parent(mi, parent)
        changed = True
    tex = ed.load(f"{paths.FX_TEXTURES_DIR}/{spec.flipbook_texture}")
    if tex is None:
        tex = ed.load(f"{paths.FX_TEXTURES_DIR}/{paths.T_DEFAULT_GLOW}")
    if tex is not None:
        ed.mel.set_material_instance_texture_parameter_value(mi, "Sprite", tex)
        changed = True
    cells = float(max(1, spec.subuv_grid[0]))
    ed.mel.set_material_instance_scalar_parameter_value(mi, "Cells", cells)
    if changed:
        ed.mel.update_material_instance(mi)
        ed.save(mi, force=True)
    report.asset(f"{paths.INSTANCES_DIR}/{mi_name}", "MaterialInstanceConstant",
                 "created" if created else ("updated" if changed else "unchanged"), parent=paths.M_FX_ADDITIVE)
    return mi


def _emitter_count(sys_obj: Any) -> int | None:
    """Returns emitter count when the UE Niagara Python binding exposes handles, else None."""
    for attr in ("get_emitter_handles",):
        fn = getattr(sys_obj, attr, None)
        if callable(fn):
            try:
                handles = fn()
                return len(handles) if handles is not None else 0
            except Exception:  # noqa: BLE001
                pass
    try:
        handles = sys_obj.get_editor_property("emitter_handles")
        if handles is not None:
            return len(handles)
    except Exception:  # noqa: BLE001
        pass
    return None


def _configure_niagara_system(sys_obj: Any, spec: NiagaraSystemSpec, fx_mi: Any | None) -> list[str]:
    """Applies UE 5.8 Niagara system, renderer material, SubUV, and User.Color defaults when exposed."""
    notes: list[str] = []
    try:
        sys_obj.set_editor_property("warmup_time", 0.0)
    except Exception:  # noqa: BLE001
        pass

    # Bind User.Color default so C++ UAbyssVfxSystem::SetVariableLinearColor("User.Color", ...) works out of the box
    r, g, b = hex_to_linear(spec.color_hex)
    col = linear_color((r, g, b, 1.0))
    set_col_fn = getattr(sys_obj, "set_user_parameter_color", None)
    if callable(set_col_fn):
        try:
            set_col_fn("User.Color", col)
            notes.append("user_color=bound")
        except Exception:  # noqa: BLE001
            pass

    # Bind MI_AF_FX_* material & SubUV grid onto every exposed emitter renderer
    handles = None
    if callable(getattr(sys_obj, "get_emitter_handles", None)):
        try:
            handles = sys_obj.get_emitter_handles()
        except Exception:  # noqa: BLE001
            handles = None
    if handles is None:
        try:
            handles = sys_obj.get_editor_property("emitter_handles")
        except Exception:  # noqa: BLE001
            handles = None

    if handles and fx_mi is not None:
        for h in handles:
            emitter = None
            for fn_name in ("get_emitter_data", "get_instance"):
                fn = getattr(h, fn_name, None)
                if callable(fn):
                    try:
                        emitter = fn()
                        if emitter is not None:
                            break
                    except Exception:  # noqa: BLE001
                        pass
            if emitter is None:
                continue
            renderers = None
            if callable(getattr(emitter, "get_renderers", None)):
                try:
                    renderers = emitter.get_renderers()
                except Exception:  # noqa: BLE001
                    renderers = None
            for rend in renderers or []:
                try:
                    rend.set_editor_property("material", fx_mi)
                    if spec.subuv_grid != (1, 1) and hasattr(unreal, "Vector2D"):
                        rend.set_editor_property(
                            "sub_image_size",
                            unreal.Vector2D(float(spec.subuv_grid[0]), float(spec.subuv_grid[1])),
                        )
                    notes.append("renderer_material=bound")
                except Exception:  # noqa: BLE001
                    pass
    return notes


def _scan_niagara_templates() -> None:
    """Ensures plugin Niagara template systems are indexed in the Asset Registry during headless commandlet runs."""
    helpers = getattr(unreal, "AssetRegistryHelpers", None)
    if helpers is None:
        return
    try:
        reg = helpers.get_asset_registry()
        if reg is not None and hasattr(reg, "scan_paths_synchronous"):
            reg.scan_paths_synchronous(["/Niagara/DefaultAssets/Templates/Systems"], True)
    except Exception:  # noqa: BLE001
        pass


def _duplicate_from_template(ed: Editor, spec: NiagaraSystemSpec, pkg_path: str) -> tuple[Any | None, str]:
    """Duplicates the first available UE 5.8 Niagara template system into `pkg_path`."""
    asset_tools = None
    tools_helpers = getattr(unreal, "AssetToolsHelpers", None)
    if tools_helpers is not None:
        try:
            asset_tools = tools_helpers.get_asset_tools()
        except Exception:  # noqa: BLE001
            asset_tools = None

    for tpl in TEMPLATE_CANDIDATES.get(spec.emitter_kind, TEMPLATE_CANDIDATES["burst"]):
        dup = ed.assets.duplicate_asset(tpl, pkg_path)
        if dup is not None:
            return dup, tpl
        if asset_tools is not None:
            src_obj = ed.load(tpl)
            if src_obj is not None:
                try:
                    dup = asset_tools.duplicate_asset(spec.name, paths.NIAGARA_DIR, src_obj)
                    if dup is not None:
                        return dup, tpl
                except Exception:  # noqa: BLE001
                    pass
    return None, ""


def ensure_system(ed: Editor, spec: NiagaraSystemSpec, report: BuildReport, force: bool) -> Any | None:
    ns_cls = getattr(unreal, "NiagaraSystem", None)
    if ns_cls is None:
        return None

    pkg_path = f"{paths.NIAGARA_DIR}/{spec.name}"
    fp = _fingerprint(spec)
    existing = ed.load(pkg_path)
    existing_emitters = _emitter_count(existing) if existing is not None else None
    if (existing is not None and not force and ed.get_tag(existing, TAG_NIAGARA) == fp
            and (existing_emitters is None or existing_emitters >= 1)):
        report.asset(pkg_path, "NiagaraSystem", "unchanged", kind=spec.emitter_kind, emitters=existing_emitters)
        return existing

    # Always ensure dedicated FX material instance is up to date
    fx_mi = _ensure_fx_material_instance(ed, spec, report)

    created = existing is None
    tpl_used = ""
    if existing is not None and (force or existing_emitters == 0):
        ed.assets.delete_asset(pkg_path)
        existing = None

    sys_obj = existing
    if sys_obj is None:
        sys_obj, tpl_used = _duplicate_from_template(ed, spec, pkg_path)
        if sys_obj is None:
            report.error(
                f"{pkg_path}: failed to duplicate any UE 5.8 Niagara template for kind={spec.emitter_kind} "
                f"(tried {TEMPLATE_CANDIDATES.get(spec.emitter_kind)}); refusing to ship an empty 0-emitter shell"
            )
            return None

    notes = _configure_niagara_system(sys_obj, spec, fx_mi)
    emitters = _emitter_count(sys_obj)
    if emitters is not None and emitters < 1:
        report.error(f"{pkg_path}: NiagaraSystem has {emitters} emitters after template build (expected >= 1)")
        return None

    meta_json = json.dumps({
        "kind": spec.emitter_kind,
        "template": tpl_used,
        "emitters": emitters,
        "material": fx_mi.get_path_name() if fx_mi is not None else "",
        "userColor": spec.color_hex,
        "secondary": spec.secondary_hex,
        "flipbook": f"{paths.FX_TEXTURES_DIR}/{spec.flipbook_texture}",
        "curl": f"{paths.FX_TEXTURES_DIR}/{spec.curl_texture}" if spec.curl_texture else "",
        "spawnCount": spec.spawn_count,
        "lifetimeSec": spec.lifetime_sec,
        "subUvGrid": list(spec.subuv_grid),
        "notes": notes,
    }, separators=(",", ":"))
    ed.set_tag(sys_obj, TAG_NIAGARA_SPEC, meta_json)
    ed.set_tag(sys_obj, TAG_NIAGARA, fp)
    ed.save(sys_obj, force=True)
    report.asset(pkg_path, "NiagaraSystem", "created" if created else "rebuilt",
                 kind=spec.emitter_kind, flipbook=spec.flipbook_texture, emitters=emitters, template=tpl_used)
    return sys_obj


def build_all(ed: Editor, report: BuildReport, force: bool = False) -> list[Any]:
    """Builds all cooked UNiagaraSystem assets under /Game/Abyssfire/VFX/Niagara/."""
    if getattr(unreal, "NiagaraSystem", None) is None:
        report.note("NiagaraSystem API unavailable in this environment; skipped Niagara VFX generation")
        return []
    ed.ensure_dir(paths.NIAGARA_DIR)
    _scan_niagara_templates()
    built: list[Any] = []
    for spec in NIAGARA_SYSTEMS:
        obj = ensure_system(ed, spec, report, force)
        if obj is not None:
            built.append(obj)
    return built
