#!/usr/bin/env bash
# Abyssfire 3A Asset Forge toolchain bootstrap & health check (macOS Apple Silicon / M5).
#
# Usage:
#   unreal/Scripts/setup_3a_forge.sh                 # install/verify Pure-Rust 3D Forge (sculta/hullyeah/bonedry) + venvs (NO Blender)
#   unreal/Scripts/setup_3a_forge.sh --rust-only     # install/verify Pure-Rust 3D Forge binaries only
#   unreal/Scripts/setup_3a_forge.sh --legacy-blender # also verify/install deprecated Blender 5.x for legacy scripts
#   unreal/Scripts/setup_3a_forge.sh --check         # verify toolchain only (no installs, exits non-zero if missing)
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
UNREAL_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
REPO_DIR="$(cd "$UNREAL_DIR/.." && pwd)"

BLENDER_APP="/Applications/Blender.app"
BLENDER_BIN="$BLENDER_APP/Contents/MacOS/Blender"
VENV_3D="$UNREAL_DIR/Art/.venv-3d"
VENV_AUDIO="$UNREAL_DIR/Audio/.venv-audio"
CACHE_DIR="$UNREAL_DIR/Art/pipeline/cache"

CHECK_ONLY=0
INSTALL_TORCH=0
RUST_ONLY=0
LEGACY_BLENDER=0
RUST_BIN_DIR="$HOME/.local/bin"
for arg in "$@"; do
  case "$arg" in
    --check) CHECK_ONLY=1 ;;
    --with-torch) INSTALL_TORCH=1 ;;
    --rust-only|--skip-blender) RUST_ONLY=1 ;;
    --legacy-blender) LEGACY_BLENDER=1 ;;
    -h|--help)
      sed -n '2,10p' "$0"
      exit 0
      ;;
    *)
      echo "setup_3a_forge.sh: unknown option: $arg" >&2
      exit 2
      ;;
  esac
done

log() { printf '[3a-forge] %s\n' "$*"; }
warn() { printf '[3a-forge] WARN: %s\n' "$*" >&2; }
fail() { printf '[3a-forge] ERROR: %s\n' "$*" >&2; exit 1; }

pick_python() {
  # Prefer Homebrew Python 3.11-3.13 (best wheel availability for scipy/soundfile/trimesh/torch),
  # then Blender's bundled Python 3.13, then python3.14 / python3.
  for cand in \
    /opt/homebrew/bin/python3.12 \
    /opt/homebrew/bin/python3.13 \
    /opt/homebrew/bin/python3.11 \
    /Applications/Blender.app/Contents/Resources/*/python/bin/python3.* \
    /opt/homebrew/bin/python3.14 \
    /opt/homebrew/bin/python3 \
    python3; do
    if [[ -x "$cand" ]] || command -v "$cand" >/dev/null 2>&1; then
      local ver
      ver="$("$cand" -c 'import sys; print(f"{sys.version_info.major}.{sys.version_info.minor}")' 2>/dev/null || true)"
      if [[ -n "$ver" ]]; then
        local minor="${ver#*.}"
        local major="${ver%%.*}"
        if (( major == 3 && minor >= 11 )); then
          echo "$cand"
          return 0
        fi
      fi
    fi
  done
  return 1
}

check_rust_forge() {
  mkdir -p "$RUST_BIN_DIR"
  export PATH="$RUST_BIN_DIR:$HOME/.cargo/bin:$PATH"

  local tmp_dir="/tmp/abyss_rust_forge_bootstrap"

  if ! command -v hullyeah >/dev/null 2>&1; then
    (( CHECK_ONLY )) && fail "hullyeah not found (run unreal/Scripts/setup_3a_forge.sh --rust-only)"
    log "Installing hullyeah v0.4.0 (darwin-arm64-metal) into $RUST_BIN_DIR..."
    rm -rf "$tmp_dir/hullyeah" && mkdir -p "$tmp_dir/hullyeah"
    curl -fsSL -o "$tmp_dir/hullyeah.tar.gz" \
      "https://github.com/wrong-nebula/hullyeah/releases/download/v0.4.0/hullyeah-v0.4.0-darwin-arm64-metal.tar.gz"
    tar -xzf "$tmp_dir/hullyeah.tar.gz" -C "$tmp_dir/hullyeah"
    find "$tmp_dir/hullyeah" -type f -name 'hullyeah' -exec cp {} "$RUST_BIN_DIR/hullyeah" \;
    chmod +x "$RUST_BIN_DIR/hullyeah"
    xattr -dr com.apple.quarantine "$RUST_BIN_DIR/hullyeah" 2>/dev/null || true
  fi

  if ! command -v bonedry >/dev/null 2>&1; then
    (( CHECK_ONLY )) && fail "bonedry not found (run unreal/Scripts/setup_3a_forge.sh --rust-only)"
    log "Installing bonedry v0.2.0 (macos-arm64) into $RUST_BIN_DIR..."
    rm -rf "$tmp_dir/bonedry" && mkdir -p "$tmp_dir/bonedry"
    curl -fsSL -o "$tmp_dir/bonedry.tar.gz" \
      "https://github.com/wrong-nebula/bonedry/releases/download/v0.2.0/bonedry-macos-arm64.tar.gz"
    tar -xzf "$tmp_dir/bonedry.tar.gz" -C "$tmp_dir/bonedry"
    find "$tmp_dir/bonedry" -type f -name 'bonedry' -exec cp {} "$RUST_BIN_DIR/bonedry" \;
    chmod +x "$RUST_BIN_DIR/bonedry"
    xattr -dr com.apple.quarantine "$RUST_BIN_DIR/bonedry" 2>/dev/null || true
  fi

  if ! command -v sculta >/dev/null 2>&1; then
    (( CHECK_ONLY )) && fail "sculta not found (run unreal/Scripts/setup_3a_forge.sh --rust-only)"
    command -v cargo >/dev/null 2>&1 || fail "cargo not found; install Rust to build sculta from wrong-nebula/sculta"
    log "Building native arm64 sculta from wrong-nebula/sculta..."
    rm -rf "$tmp_dir/sculta"
    git clone --depth 1 https://github.com/wrong-nebula/sculta.git "$tmp_dir/sculta"
    (cd "$tmp_dir/sculta" && cargo build --release --bin sculta)
    cp "$tmp_dir/sculta/target/release/sculta" "$RUST_BIN_DIR/sculta"
    chmod +x "$RUST_BIN_DIR/sculta"
  fi

  log "Rust 3D Forge OK: $(sculta --version) | $(hullyeah --version) | $(bonedry --version)"
}

check_blender() {
  if [[ ! -x "$BLENDER_BIN" ]]; then
    if (( CHECK_ONLY )); then
      fail "Blender not found at $BLENDER_BIN (run unreal/Scripts/setup_3a_forge.sh)"
    fi
    command -v brew >/dev/null 2>&1 || fail "Homebrew not found; install Blender 5.0+ manually into /Applications/Blender.app"
    log "Installing Blender 5.x via Homebrew cask..."
    brew install --cask blender
  fi
  local bver
  bver="$("$BLENDER_BIN" --background --version 2>/dev/null | head -n 1 || true)"
  [[ -n "$bver" ]] || fail "Blender failed headless --version check at $BLENDER_BIN"
  log "Blender OK: $bver"
}

check_cli_tools() {
  local missing=0
  for tool in magick ffmpeg; do
    if command -v "$tool" >/dev/null 2>&1; then
      log "CLI tool OK: $tool ($(command -v "$tool"))"
    else
      warn "CLI tool missing: $tool (install via: brew install imagemagick ffmpeg)"
      missing=1
    fi
  done
  if (( CHECK_ONLY && missing )); then
    fail "Required CLI tools missing (magick / ffmpeg)"
  fi
}

bootstrap_venv() {
  local venv_dir="$1"
  local label="$2"
  shift 2
  local pkgs=("$@")

  if [[ ! -x "$venv_dir/bin/python" ]]; then
    if (( CHECK_ONLY )); then
      fail "$label venv missing at $venv_dir"
    fi
    log "Creating $label venv at $venv_dir..."
    if command -v uv >/dev/null 2>&1; then
      local py_bin
      py_bin="$(pick_python || true)"
      if [[ -n "$py_bin" ]]; then
        uv venv --python "$py_bin" --seed "$venv_dir"
      else
        uv venv --python 3.12 --seed "$venv_dir"
      fi
    else
      local py_bin
      py_bin="$(pick_python)" || fail "Python >= 3.11 required to bootstrap $label"
      "$py_bin" -m venv "$venv_dir"
    fi
  fi

  if (( ! CHECK_ONLY )); then
    log "Installing $label packages: ${pkgs[*]}"
    if command -v uv >/dev/null 2>&1; then
      uv pip install --python "$venv_dir/bin/python" "${pkgs[@]}"
    else
      "$venv_dir/bin/pip" install --upgrade "${pkgs[@]}"
    fi
  fi
}

verify_venv_3d() {
  "$VENV_3D/bin/python" -c '
import importlib
for mod in ("PIL", "numpy", "scipy", "trimesh"):
    importlib.import_module(mod)
mps = False
try:
    import torch
    mps = bool(getattr(torch.backends, "mps", None) and torch.backends.mps.is_available())
except Exception:
    pass
print(f"3D venv OK (PIL/numpy/scipy/trimesh; torch_mps={mps})")
' || fail "3D venv ($VENV_3D) missing required packages"
}

verify_venv_audio() {
  "$VENV_AUDIO/bin/python" -c '
import importlib
for mod in ("numpy", "scipy", "soundfile", "pytest"):
    importlib.import_module(mod)
print("Audio venv OK (numpy/scipy/soundfile/pytest)")
' || fail "Audio venv ($VENV_AUDIO) missing required packages"
}

check_ue_plugins() {
  local uproj="$UNREAL_DIR/Abyssfire.uproject"
  if [[ -f "$uproj" ]]; then
    log "UE project found: $uproj"
  fi
  if [[ -d "/Users/Shared/Epic Games/UE_5.8" ]]; then
    log "UE 5.8 installation detected at /Users/Shared/Epic Games/UE_5.8"
  else
    log "UE 5.8 installation not at default path (offline/CI mode supported)"
  fi
}

mkdir -p "$CACHE_DIR"

check_rust_forge
if (( RUST_ONLY )); then
  log "Pure-Rust 3D Forge check passed (--rust-only, zero Blender dependency)."
  exit 0
fi

if (( LEGACY_BLENDER )); then
  check_blender
else
  log "Blender skipped (deprecated; Pure-Rust 3D Forge is active — pass --legacy-blender only if editing legacy scripts)"
fi
check_cli_tools

bootstrap_venv "$VENV_3D" "3D Forge" "pillow>=10.0" "numpy>=2.0" "scipy>=1.13" "trimesh>=4.0"
if (( INSTALL_TORCH && ! CHECK_ONLY )); then
  log "Installing optional Apple M5 MPS PyTorch stack into $VENV_3D..."
  if command -v uv >/dev/null 2>&1; then
    uv pip install --python "$VENV_3D/bin/python" torch torchvision
  else
    "$VENV_3D/bin/pip" install torch torchvision
  fi
fi
verify_venv_3d

bootstrap_venv "$VENV_AUDIO" "Audio Forge" "numpy>=2.0" "scipy>=1.13" "soundfile>=0.12" "pytest>=8" "matplotlib>=3.8"
verify_venv_audio

check_ue_plugins

if [[ -n "${TRIPO_API_KEY:-}" || -n "${MESHY_API_KEY:-}" ]]; then
  log "Cloud 3D API key detected (optional cloud adapter enabled)"
else
  log "Local-first Pure-Rust 3D Forge mode active (sculta + hullyeah + bonedry, zero Blender dependency)"
fi

log "All 3A Asset Forge checks passed."
