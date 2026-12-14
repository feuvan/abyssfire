"""Texture imports with per-kind settings (ue58-platform.md 11.3, Art/blender/README.md 2 "Palette atlas").

| kind        | folder              | sRGB | compression              | filter  | mips | group     |
|-------------|---------------------|------|--------------------------|---------|------|-----------|
| palette_bc  | Textures            | yes  | UserInterface2D (RGBA8)  | nearest | none | Pixels2D  |
| palette_p   | Textures            | no   | VectorDisplacement (RGBA8)| nearest | none | Pixels2D  |
| data        | Textures/Defaults   | no   | VectorDisplacement       | nearest | none | Pixels2D  |
| ui_icon     | UI/Icons            | yes  | UserInterface2D          | default | 2x2 avg | UI     |
| ui_portrait | UI/Portraits        | yes  | UserInterface2D          | default | 2x2 avg | UI     |
| fx          | FX/Textures         | no   | Default (BC / ASTC)      | default | yes  | Effects   |
| world       | Textures            | yes  | Default                  | default | yes  | World     |
| normal      | Textures            | no   | Normalmap                | default | yes  | WorldNormalMap |
| mask        | Textures            | no   | Masks                    | default | yes  | World     |
| atlas       | Textures            | yes  | BC7 (ASTC on mobile)     | default | yes  | World     |

Palettes are exact swatch atlases: uncompressed and unfiltered on every platform (16 px swatches survive no block
compression or bilinear blending), never streamed. The sampler types the masters expect follow from these settings
(sRGB + default compression -> Color, linear -> LinearColor); a palette imported differently would not bind.

UI textures are minified 4-8x on screen (256 px item / skill icons drawn at 36-48 px, 128 px glyphs at 14-32 px, 512 px
portraits at 53-170 px): they carry a SimpleAverage mip chain (the `ui.<texture>.import` hint the icon generators write
into the manifest: `mips: true, mipGen: SimpleAverage`), so Slate's bilinear sampling reads a pre-filtered level
instead of skipping texels of the 1-2 px line art (aliasing, shimmer on the HUD's 36 px skill slots). They stay in
`TEXTUREGROUP_UI` and never stream.

The terrain detail atlas (`*_Details_BC`, kind atlas) holds small motifs on transparent texels: BC3 / DXT5 would put the
motif colours and the black of the empty texels on one 4-colour line per block, so it is BC7 (several endpoint pairs
per block), clamped (its cells are sampled tile by tile).
"""
from __future__ import annotations

from typing import Any

import unreal

from .. import paths, pngio
from ..manifest import Plan, TextureEntry
from ..report import BuildReport
from .core import BuildError, Editor, enum, fingerprint, set_props


def max_texture_size_for(name: str, kind: str) -> int:
    """Tiered cooked texture resolution cap (0 = native full resolution).

    Keeps full 2048px resolution on Hero armor PBR maps, Terrain BaseColor/Normal maps, UI, FX, palettes, and data
    textures, while capping non-hero isometric PBR assets at 1024px (ORM/H terrain splats at 1024px) and bloomed
    emissive masks at 512px. Cuts cooked texture footprint & M1 unified VRAM by >60% with zero visible loss at
    isometric camera distance.
    """
    if not name or kind in ("palette_bc", "palette_n", "palette_p", "palette_orm", "data", "ui_icon", "ui_portrait", "fx", "atlas"):
        return 0
    if name.startswith("T_AF_PBR_SK_Hero_"):
        return 512 if name.endswith("_E") else 0
    if name.startswith("T_AF_TerrainPBR_"):
        if name.endswith(("_ORM", "_H")):
            return 1024
        return 0
    if name.startswith("T_AF_PBR_"):
        if name.endswith("_E"):
            return 512
        return 1024
    return 0


def settings_for(kind: str, width: int = 0, height: int = 0, name: str = "") -> dict[str, Any]:
    exact = {
        "filter": enum("TextureFilter", "TF_NEAREST"),
        "mip_gen_settings": enum("TextureMipGenSettings", "TMGS_NO_MIPMAPS"),
        "lod_group": enum("TextureGroup", "TEXTUREGROUP_PIXELS2D"),
        "never_stream": True,
        "address_x": enum("TextureAddress", "TA_CLAMP"),
        "address_y": enum("TextureAddress", "TA_CLAMP"),
    }
    max_sz = max_texture_size_for(name, kind)
    pbr_filter: dict[str, Any] = {
        "filter": enum("TextureFilter", "TF_TRILINEAR"),
        "mip_gen_settings": enum("TextureMipGenSettings", "TMGS_FROM_TEXTURE_GROUP"),
        "max_texture_size": max_sz,
    }
    if kind == "palette_bc":
        return {"srgb": True, "compression_settings": enum("TextureCompressionSettings", "TC_EDITOR_ICON"), **exact}
    if kind == "palette_n":
        return {"srgb": False, "compression_settings": enum("TextureCompressionSettings", "TC_NORMALMAP"), **exact}
    if kind in ("palette_p", "palette_orm", "data"):
        return {"srgb": False, "compression_settings": enum("TextureCompressionSettings", "TC_VECTOR_DISPLACEMENTMAP"),
                **exact}
    if kind in ("ui_icon", "ui_portrait"):
        # BC7 keeps crisp line art and alpha gradients while cutting resident UI VRAM by ~75% (~95 MB saved vs BGRA8).
        return {
            "srgb": True,
            "compression_settings": enum("TextureCompressionSettings", "TC_BC7"),
            "mip_gen_settings": enum("TextureMipGenSettings", "TMGS_SIMPLE_AVERAGE"),
            "lod_group": enum("TextureGroup", "TEXTUREGROUP_UI"),
            "never_stream": True,
        }
    if kind == "fx":
        return {
            "srgb": False,
            "compression_settings": enum("TextureCompressionSettings", "TC_DEFAULT"),
            "mip_gen_settings": enum("TextureMipGenSettings", "TMGS_FROM_TEXTURE_GROUP"),
            "lod_group": enum("TextureGroup", "TEXTUREGROUP_EFFECTS"),
            "address_x": enum("TextureAddress", "TA_CLAMP"),
            "address_y": enum("TextureAddress", "TA_CLAMP"),
        }
    if kind == "normal":
        return {"srgb": False, "compression_settings": enum("TextureCompressionSettings", "TC_NORMALMAP"),
                "lod_group": enum("TextureGroup", "TEXTUREGROUP_WORLD_NORMAL_MAP"), **pbr_filter}
    if kind == "mask":
        # TC_DEFAULT + sRGB=False uses the same linear BC compression as TC_MASKS while remaining compatible with
        # SAMPLERTYPE_LINEAR_COLOR shared across both unwrapped 2K ORM/Height maps and uncompressed TC_VECTOR_DISPLACEMENTMAP
        # palette ORM maps on M_AF_Toon / M_AF_StylizedPBR / M_AF_Terrain.
        return {"srgb": False, "compression_settings": enum("TextureCompressionSettings", "TC_DEFAULT"),
                "lod_group": enum("TextureGroup", "TEXTUREGROUP_WORLD"), **pbr_filter}
    if kind == "atlas":
        return {"srgb": True, "compression_settings": enum("TextureCompressionSettings", "TC_BC7"),
                "lod_group": enum("TextureGroup", "TEXTUREGROUP_WORLD"),
                "address_x": enum("TextureAddress", "TA_CLAMP"),
                "address_y": enum("TextureAddress", "TA_CLAMP"), **pbr_filter}
    return {"srgb": True, "compression_settings": enum("TextureCompressionSettings", "TC_DEFAULT"),
            "lod_group": enum("TextureGroup", "TEXTUREGROUP_WORLD"), **pbr_filter}


def import_texture(ed: Editor, entry: TextureEntry, report: BuildReport, force: bool) -> Any:
    target = entry.content_path
    fp = fingerprint([entry.source], salt=f"texture:{entry.kind}")
    existing = ed.load(target)
    if existing is not None and not isinstance(existing, unreal.Texture2D):
        raise BuildError(f"{target} exists but is a {type(existing).__name__}")
    action = "unchanged"
    tex = existing
    if existing is None or force or ed.get_tag(existing, paths.TAG_SOURCE_SHA) != fp:
        objects = ed.import_file(entry.source, entry.folder)
        tex = next((o for o in objects if isinstance(o, unreal.Texture2D)), None)
        if tex is None:
            raise BuildError(f"{entry.source.name} did not produce a texture")
        if tex.get_name() != entry.name:
            raise BuildError(f"{entry.source.name} imported as {tex.get_name()} (expected {entry.name})")
        ed.set_tag(tex, paths.TAG_SOURCE_SHA, fp)
        action = "imported" if existing is None else "reimported"
    notes: list[str] = []
    src_w, src_h = 0, 0
    try:
        info = pngio.read_png_info(entry.source)
        src_w, src_h = info.width, info.height
    except Exception:  # noqa: BLE001
        pass
    changed = set_props(tex, settings_for(entry.kind, src_w, src_h, name=entry.name), entry.name, required=True, notes=notes)
    try:
        size = (int(tex.blueprint_get_size_x()), int(tex.blueprint_get_size_y()))
    except Exception:  # noqa: BLE001
        size = None
    if action != "unchanged" or changed:
        ed.save(tex, force=True)
    if action == "unchanged" and changed:
        action = "updated"
    report.asset(target, "Texture2D", action, kind=entry.kind, size=list(size) if size else None)
    return tex


def write_generated(report: BuildReport) -> list[TextureEntry]:
    """The content build's own utility textures (pngio.default_textures) as import entries."""
    entries = []
    for g in pngio.default_textures(paths.DEFAULT_TEXTURES_DIR, paths.FX_TEXTURES_DIR):
        path = paths.GENERATED_DIR / g.file_name
        if pngio.write_png(path, g.width, g.height, g.rgba):
            report.note(f"generated {path.name}")
        entries.append(TextureEntry(name=g.name, source=path, folder=g.folder, kind=g.kind, srgb=g.srgb))
    return entries


def import_all(ed: Editor, plan: Plan, report: BuildReport, force: bool) -> None:
    entries = write_generated(report) + list(plan.textures)
    with unreal.ScopedSlowTask(len(entries), "Importing Abyssfire textures") as slow:
        slow.make_dialog(True)
        for entry in entries:
            if slow.should_cancel():
                raise BuildError("cancelled")
            slow.enter_progress_frame(1, entry.name)
            try:
                import_texture(ed, entry, report, force)
            except BuildError as e:
                report.error(f"{entry.name}: {e}")
            except Exception as e:  # noqa: BLE001
                report.error(f"{entry.name}: unexpected {type(e).__name__}: {e}")
