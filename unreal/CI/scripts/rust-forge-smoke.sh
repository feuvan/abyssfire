#!/usr/bin/env bash
# CI job `art:rust-forge-smoke` — Pure-Rust 3D Asset Forge smoke test (zero Blender / zero GPU).
# Replaces the deprecated `art:blender-smoke` (`bpy 5.0`) job: verifies sculta + hullyeah + bonedry,
# runs the E2E static + skeletal + pure-Python outline-hull pipeline, and runs `test_rust_forge.py`.
#
# Environment:
#   AF_PYTHON     Python 3.11+ interpreter (default: python3)
#   AF_OUT_DIR    artifact directory (default: unreal/CI/out)
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/lib/common.sh"

py="${AF_PYTHON:-python3}"
export PATH="$HOME/.local/bin:$HOME/.cargo/bin:$PATH"

af_section_start "rust_forge_smoke" "Pure-Rust 3D Forge smoke test (sculta + hullyeah + bonedry)"
"$py" "$AF_UNREAL_DIR/Art/pipeline/rust_forge.py" --check

out_demo="$AF_OUT_DIR/rust-forge-previews"
mkdir -p "$out_demo"
"$py" "$AF_UNREAL_DIR/Art/pipeline/rust_forge.py" --demo --out-dir "$out_demo"

"$py" -m unittest "$AF_UNREAL_DIR/Scripts/tests/test_rust_forge.py"
af_section_end "rust_forge_smoke"
af_log "rust-forge-smoke PASS -> $out_demo"
