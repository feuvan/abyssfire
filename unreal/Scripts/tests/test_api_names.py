"""Static check of every Unreal editor-API name the content build uses, against a generated UE Python stub.

Without Unreal installed the editor-side code cannot run; this test parses abyss_content/ue/*.py and build_content.py
and checks that each `unreal.<Name>`, each subsystem / library method, each editor property name, each enum member and
each material-expression property exists in the stub. Skipped when no stub is available (tests/fetch_ue_stub.py, or
UE_PY_STUB=<path to unreal.py>). ContentLibraryContractTests (no stub needed) keep the C++ helper's UFUNCTIONs, the
Python list core.CONTENT_LIB_FUNCTIONS and the calls in the scripts in step.
"""
from __future__ import annotations

import ast
import os
import re
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
SCRIPTS = HERE.parent
STUB_CANDIDATES = [os.environ.get("UE_PY_STUB", ""), str(SCRIPTS / ".cache" / "unreal_stub" / "unreal.py")]

# Editor wrapper attributes (core.Editor) -> stub class.
EDITOR_ATTRS = {
    "assets": "EditorAssetSubsystem", "mel": "MaterialEditingLibrary", "skm": "SkeletalMeshEditorSubsystem",
    "smes": "StaticMeshEditorSubsystem", "levels": "LevelEditorSubsystem", "actors": "EditorActorSubsystem",
    "unreal_editor": "UnrealEditorSubsystem", "tools": "AssetTools", "interchange": "InterchangeManager",
}
# Names that are ours (C++ helper, Python builtins / our own objects), not stub API.
OWN_METHODS = {
    "configure_skeletal_mesh_socket", "mesh_has_bone", "finish_compilation",          # AbyssContentBuildLibrary
    "set_skeletal_mesh_lod_screen_size", "get_skeletal_mesh_lod_screen_size",
    "set_material_instance_texture_parameter", "get_texture_parameter_infos",
    "set_material_instance_scalar_parameter", "set_material_instance_vector_parameter", "get_material_compile_errors",
}
HELPER_HEADER = SCRIPTS.parent / "Source" / "Abyssfire" / "Public" / "ContentBuild" / "AbyssContentBuildLibrary.h"

PY_BUILTIN_METHODS = {"append", "items", "keys", "values", "get", "split", "strip", "lower", "upper", "startswith",
                      "endswith", "replace", "join", "format", "pop", "update", "extend", "copy", "is_file", "is_dir",
                      "read_text", "write_text", "read_bytes", "write_bytes", "mkdir", "with_suffix", "relative_to",
                      "as_posix", "exists", "rsplit", "setdefault", "sort", "index", "count", "add", "note", "error",
                      "warning", "begin", "end", "skip", "asset", "resolve", "fingerprint", "rglob", "glob", "decode",
                      "encode", "hexdigest", "digest", "rstrip", "isupper",
                      # stdlib / our own plan objects
                      "spec_from_file_location", "module_from_spec", "exec_module", "sha256", "ArgumentParser",
                      "add_argument", "parse_args", "summary"}


def find_stub() -> Path | None:
    for c in STUB_CANDIDATES:
        if c and Path(c).is_file():
            return Path(c)
    return None


class Stub:
    def __init__(self, path: Path) -> None:
        text = path.read_text(encoding="utf-8-sig")
        self.lines = text.split("\n")
        self.classes: dict[str, tuple[int, int]] = {}
        self.bases: dict[str, list[str]] = {}
        starts = []
        for i, line in enumerate(self.lines):
            m = re.match(r"^class (\w+)\((.*?)\):", line)
            if m:
                starts.append((i, m.group(1)))
                self.bases[m.group(1)] = [b.strip() for b in m.group(2).split(",") if b.strip()]
        for (i, name), nxt in zip(starts, starts[1:] + [(len(self.lines), "")]):
            self.classes[name] = (i, nxt[0])
        self.functions = set(re.findall(r"^def (\w+)\(", text, re.M))
        self.all_defs = set(re.findall(r"^\s+def (\w+)\(", text, re.M))
        self.all_props = set(re.findall(r"^\s+- ``(\w+)`` \(", text, re.M))

    def _section(self, cls: str) -> list[str]:
        if cls not in self.classes:
            return []
        a, b = self.classes[cls]
        return self.lines[a:b]

    def class_has(self, cls: str, member: str, kind: str) -> bool:
        seen = set()
        stack = [cls]
        while stack:
            c = stack.pop()
            if c in seen:
                continue
            seen.add(c)
            for line in self._section(c):
                if kind == "def" and re.match(rf"^\s+def {re.escape(member)}\(", line):
                    return True
                if kind == "prop" and re.match(rf"^\s+- ``{re.escape(member)}`` \(", line):
                    return True
            stack += self.bases.get(c, [])
        return False

    def enum_has(self, enum: str, member: str) -> bool:
        return any(re.match(rf"^\s+{re.escape(member)}: {re.escape(enum)} = ", line) for line in self._section(enum))


def sources() -> list[Path]:
    return sorted((SCRIPTS / "abyss_content" / "ue").glob("*.py")) + [SCRIPTS / "build_content.py"]


def _str(node: ast.AST) -> str | None:
    return node.value if isinstance(node, ast.Constant) and isinstance(node.value, str) else None


@unittest.skipIf(find_stub() is None, "no UE Python stub (run tests/fetch_ue_stub.py or set UE_PY_STUB)")
class ApiNameTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.stub = Stub(find_stub())
        cls.trees = {p: ast.parse(p.read_text(encoding="utf-8")) for p in sources()}

    def test_unreal_attributes_exist(self):
        missing = []
        for path, tree in self.trees.items():
            for node in ast.walk(tree):
                if isinstance(node, ast.Attribute) and isinstance(node.value, ast.Name) and node.value.id == "unreal":
                    name = node.attr
                    if name not in self.stub.classes and name not in self.stub.functions:
                        missing.append(f"{path.name}:{node.lineno} unreal.{name}")
        self.assertFalse(missing, "unknown unreal names:\n" + "\n".join(missing))

    def test_subsystem_methods_exist(self):
        missing = []
        for path, tree in self.trees.items():
            for node in ast.walk(tree):
                if not (isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute)):
                    continue
                owner = node.func.value
                method = node.func.attr
                if isinstance(owner, ast.Attribute) and owner.attr in EDITOR_ATTRS:
                    cls = EDITOR_ATTRS[owner.attr]
                    if not self.stub.class_has(cls, method, "def"):
                        missing.append(f"{path.name}:{node.lineno} {cls}.{method}")
                elif isinstance(owner, ast.Attribute) and isinstance(owner.value, ast.Name) and owner.value.id == "unreal":
                    cls = owner.attr
                    if cls in self.stub.classes and not self.stub.class_has(cls, method, "def"):
                        missing.append(f"{path.name}:{node.lineno} unreal.{cls}.{method}")
        self.assertFalse(missing, "unknown methods:\n" + "\n".join(missing))

    def test_other_methods_exist_somewhere(self):
        """Weak check for calls on UE objects held in variables: the method must exist in some stub class."""
        missing = []
        for path, tree in self.trees.items():
            for node in ast.walk(tree):
                if not (isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute)):
                    continue
                method = node.func.attr
                owner = node.func.value
                if isinstance(owner, ast.Attribute) and owner.attr in EDITOR_ATTRS:
                    continue
                if isinstance(owner, ast.Name) and owner.id in ("unreal", "report", "ed", "g", "graph", "dry", "core",
                                                                 "materials", "meshes", "textures", "level", "audio",
                                                                 "fxmeshes", "paths", "pngio", "hlsl", "args", "json",
                                                                 "os", "sys", "re", "math", "time", "shlex", "slow",
                                                                 "importlib", "traceback", "lib", "spec", "module",
                                                                 "h", "f", "mel", "self", "platform"):
                    continue
                if method in PY_BUILTIN_METHODS or method in OWN_METHODS or method.startswith("_"):
                    continue
                if method not in self.stub.all_defs and method not in self.stub.functions:
                    missing.append(f"{path.name}:{node.lineno} .{method}()")
        self.assertFalse(missing, "methods not found in any stub class:\n" + "\n".join(sorted(set(missing))))

    def test_editor_property_names_exist(self):
        missing = []
        for path, tree in self.trees.items():
            for node in ast.walk(tree):
                if not isinstance(node, ast.Call):
                    continue
                names: list[tuple[str, int]] = []
                func = node.func
                fname = func.attr if isinstance(func, ast.Attribute) else (func.id if isinstance(func, ast.Name) else "")
                if fname in ("set_editor_property", "get_editor_property") and node.args:
                    s = _str(node.args[0])
                    if s:
                        names.append((s, node.lineno))
                if fname == "set_props" and len(node.args) >= 2 and isinstance(node.args[1], ast.Dict):
                    names += [(_str(k), node.lineno) for k in node.args[1].keys if _str(k)]
                if fname == "node" and node.args and _str(node.args[0]):
                    cls = _str(node.args[0])
                    for kw in node.keywords:
                        if kw.arg and not self.stub.class_has(cls, kw.arg, "prop"):
                            missing.append(f"{path.name}:{node.lineno} {cls}.{kw.arg}")
                for name, line in names:
                    if name not in self.stub.all_props:
                        missing.append(f"{path.name}:{line} property {name}")
            # dict literals of settings (materials.py *_SETTINGS / WORLD_SETTINGS, textures.settings_for)
            for node in ast.walk(tree):
                if isinstance(node, ast.Call) and isinstance(node.func, ast.Name) and node.func.id == "_surface":
                    for kw in node.keywords:
                        if kw.arg and kw.arg not in self.stub.all_props:
                            missing.append(f"{path.name}:{node.lineno} property {kw.arg}")
        self.assertFalse(missing, "unknown editor properties:\n" + "\n".join(missing))

    def test_settings_dicts(self):
        """Keys of the property dicts handed to set_props: module-level *_SETTINGS and textures.settings_for()."""
        missing = []
        for path, tree in self.trees.items():
            dicts: list[ast.Dict] = []
            for node in tree.body:
                if isinstance(node, ast.Assign) and isinstance(node.value, ast.Dict) and any(
                        isinstance(t, ast.Name) and t.id.endswith("SETTINGS") for t in node.targets):
                    dicts.append(node.value)
                if isinstance(node, ast.FunctionDef) and node.name in ("settings_for", "set_anim_range"):
                    dicts += [n for n in ast.walk(node) if isinstance(n, ast.Dict)]
            for d in dicts:
                for k in d.keys:
                    key = _str(k) if k is not None else None
                    if key and key not in self.stub.all_props:
                        missing.append(f"{path.name}:{d.lineno} property {key}")
        self.assertFalse(missing, "unknown editor properties:\n" + "\n".join(missing))

    def test_versioned_settings_keep_a_56_spelling(self):
        """meshes.VERSIONED_SETTINGS: the last (oldest) spelling of every entry is a property of the UE 5.6 API, so the
        older engines keep a setting the newer ones renamed."""
        tree = self.trees[SCRIPTS / "abyss_content" / "ue" / "meshes.py"]
        table = next(n.value for n in tree.body if isinstance(n, ast.AnnAssign) and isinstance(n.target, ast.Name)
                     and n.target.id == "VERSIONED_SETTINGS")
        missing = []
        for entry in table.elts:
            spellings = [(_str(t.elts[0]), _str(t.elts[1])) for t in entry.elts]
            if spellings[-1][1] not in self.stub.all_props:
                missing.append(f"{spellings[-1][0]}.{spellings[-1][1]}")
        self.assertTrue(table.elts)
        self.assertFalse(missing, "versioned settings without a UE 5.6 spelling:\n" + "\n".join(missing))

    def test_enum_members_exist(self):
        missing = []
        for path, tree in self.trees.items():
            for node in ast.walk(tree):
                if isinstance(node, ast.Call) and isinstance(node.func, ast.Name) and node.func.id in ("E", "enum") \
                        and len(node.args) == 2 and _str(node.args[0]) and _str(node.args[1]):
                    enum, member = _str(node.args[0]), _str(node.args[1])
                    if not self.stub.enum_has(enum, member):
                        missing.append(f"{path.name}:{node.lineno} {enum}.{member}")
        # members chosen at runtime from data
        from_data = [("AdditiveBasePoseType", m) for m in ("ABPT_LOCAL_ANIM_FRAME", "ABPT_ANIM_FRAME", "ABPT_ANIM_SCALED",
                                                            "ABPT_REF_POSE")]
        from_data += [("InterchangeForceMeshType", m) for m in ("IFMT_SKELETAL_MESH", "IFMT_STATIC_MESH", "IFMT_NONE")]
        from_data += [("CustomMaterialOutputType", m) for m in ("CMOT_FLOAT1", "CMOT_FLOAT2", "CMOT_FLOAT3", "CMOT_FLOAT4")]
        from_data += [("MaterialProperty", m) for m in ("MP_EMISSIVE_COLOR", "MP_OPACITY", "MP_OPACITY_MASK",
                                                        "MP_BASE_COLOR", "MP_SPECULAR", "MP_ROUGHNESS",
                                                        "MP_WORLD_POSITION_OFFSET", "MP_NORMAL", "MP_METALLIC",
                                                        "MP_AMBIENT_OCCLUSION")]
        # shading models handed to _surface(shading_model=...) (the shadow-catcher toon and the terrain are lit)
        from_data += [("MaterialShadingModel", m) for m in ("MSM_UNLIT", "MSM_DEFAULT_LIT")]
        from_data += [("MaterialSamplerType", m) for m in ("SAMPLERTYPE_COLOR", "SAMPLERTYPE_LINEAR_COLOR",
                                                           "SAMPLERTYPE_NORMAL")]
        from_data += [("SamplerSourceMode", m) for m in ("SSM_FROM_TEXTURE_ASSET", "SSM_WRAP_WORLD_GROUP_SETTINGS")]
        for enum, member in from_data:
            if not self.stub.enum_has(enum, member):
                missing.append(f"(data) {enum}.{member}")
        self.assertFalse(missing, "unknown enum members:\n" + "\n".join(missing))


def _snake(name: str) -> str:
    return re.sub(r"(?<!^)(?=[A-Z])", "_", name).lower()


@unittest.skipIf(find_stub() is None, "no UE Python stub (run tests/fetch_ue_stub.py or set UE_PY_STUB)")
class ArtPassApiTests(unittest.TestCase):
    """The engine names the art pass relies on (DECISIONS P11 revised: a lit toon with a world-space normal from the
    MPC; the Custom node's additional output pin; the AO composite)."""

    @classmethod
    def setUpClass(cls) -> None:
        cls.stub = Stub(find_stub())

    def test_names(self):
        st = self.stub
        self.assertIn("CustomOutput", st.classes)
        self.assertTrue(st.class_has("CustomOutput", "output_name", "prop"))
        self.assertTrue(st.class_has("CustomOutput", "output_type", "prop"))
        self.assertTrue(st.class_has("MaterialExpressionCustom", "additional_outputs", "prop"))
        self.assertTrue(st.class_has("Material", "tangent_space_normal", "prop"))
        self.assertTrue(st.class_has("Material", "shading_model", "prop"))
        self.assertTrue(st.class_has("MaterialExpressionMultiply", "const_b", "prop"))
        for prop in ("r", "g", "b", "a"):
            self.assertTrue(st.class_has("MaterialExpressionComponentMask", prop, "prop"), prop)
        for enum, member in (("CustomMaterialOutputType", "CMOT_FLOAT3"), ("MaterialShadingModel", "MSM_DEFAULT_LIT"),
                             ("MaterialProperty", "MP_NORMAL"), ("MaterialProperty", "MP_METALLIC"),
                             ("SceneTextureId", "PPI_AMBIENT_OCCLUSION"),
                             ("BlendableLocation", "BL_SCENE_COLOR_AFTER_DOF")):
            self.assertTrue(st.enum_has(enum, member), f"{enum}.{member}")


class ContentLibraryContractTests(unittest.TestCase):
    """AbyssContentBuildLibrary: header UFUNCTIONs == core.CONTENT_LIB_FUNCTIONS ⊇ every helper the scripts call."""

    @classmethod
    def setUpClass(cls) -> None:
        core = ast.parse((SCRIPTS / "abyss_content" / "ue" / "core.py").read_text(encoding="utf-8"))
        node = next(n for n in core.body if isinstance(n, ast.Assign) and any(
            isinstance(t, ast.Name) and t.id == "CONTENT_LIB_FUNCTIONS" for t in n.targets))
        cls.listed = [_str(e) for e in node.value.elts]

    def test_header_matches_the_list(self):
        text = HELPER_HEADER.read_text(encoding="utf-8")
        decls = re.findall(r"UFUNCTION\(([^)]*)\)\s*(static\s+)?[\w<>:*&\s]+?\b(\w+)\s*\(", text)
        self.assertTrue(decls)
        for spec, static, name in decls:
            self.assertIn("BlueprintCallable", spec, name)
            self.assertTrue(static, f"{name} must be static")
        self.assertEqual(sorted(_snake(name) for _, _, name in decls), sorted(self.listed))
        self.assertEqual(len(set(self.listed)), len(self.listed))
        self.assertLessEqual(set(self.listed), OWN_METHODS)

    def test_scripts_only_call_listed_helpers(self):
        used = set()
        for path in sources():
            tree = ast.parse(path.read_text(encoding="utf-8"))
            for node in ast.walk(tree):
                if isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute):
                    if node.func.attr == "helper" and node.args:
                        name = _str(node.args[0])
                        if name is None and isinstance(node.args[0], ast.JoinedStr):
                            # f"set_material_instance_{kind}_parameter": every kind
                            name = "".join(v.value if isinstance(v, ast.Constant) else "{}"
                                           for v in node.args[0].values)
                        if name and "{}" in name:
                            used |= {name.format(k) for k in ("texture", "scalar", "vector")}
                        elif name:
                            used.add(name)
                    owner = node.func.value
                    if (isinstance(owner, ast.Name) and owner.id == "lib") or (
                            isinstance(owner, ast.Attribute) and owner.attr == "content_lib"):
                        used.add(node.func.attr)
        self.assertTrue(used)
        self.assertLessEqual(used, set(self.listed), "helpers called but not in core.CONTENT_LIB_FUNCTIONS")


if __name__ == "__main__":
    unittest.main()
