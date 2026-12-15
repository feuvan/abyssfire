"""Abyssfire 3A Hybrid Sample-Layered Foley & 4-Stem Interactive Music (`abyss_audio/recipes/foley_3a.py`).

Synthesizes and mixes:
1. High-definition 48 kHz transient foley WAV sample bank (`unreal/Audio/samples/*.wav`: steel blade rings,
   anvil/shield parry clangs, bowstring snaps, shattering ice crystals, heavy armor footsteps, wood splinters,
   thermobaric fire bursts) layered with physical-modeling modal resonators, sub-bass impacts, and FFT convolution
   stone-cathedral impulse response reverb.
2. 16 new 3A combat SFX cues registered in `audio_manifest.json`:
   - `SW_SFX_ParryClang_01..04.ogg` (`parry_clang`)
   - `SW_SFX_PoiseBreak.ogg` (`poise_break`)
   - `SW_SFX_ExecutionHit.ogg` (`execution_hit`)
   - `SW_SFX_Awaken_{Warrior,Mage,Rogue}.ogg` (`awaken_warrior`, `awaken_mage`, `awaken_rogue`)
   - `SW_SFX_Reaction_{Shatter,Detonate,Overload}.ogg` (`reaction_shatter`, `reaction_detonate`, `reaction_overload`)
   - `SW_SFX_WeaponSwap.ogg` (`weapon_swap`)
   - `SW_SFX_PropSmash_01..03.ogg` (`prop_smash`)
3. 4 sample-synchronized seamless looping interactive combat music stems (16 bars @ 120 BPM = 32.0 s, 1,536,000
   frames @ 48 kHz stereo, circular convolution reverb so seam_ratio < 0.25):
   - `SW_MUS_MarchStem_Ambient.ogg`
   - `SW_MUS_MarchStem_Tension.ogg`
   - `SW_MUS_MarchStem_Percussion.ogg`
   - `SW_MUS_MarchStem_Choir.ogg`
"""
from __future__ import annotations

import math
import pathlib
from typing import Callable

import numpy as np
import soundfile as sf
from scipy import signal

SR = 48000
AUDIO_ROOT = pathlib.Path(__file__).resolve().parents[3]
SAMPLES_DIR = AUDIO_ROOT / "samples"

STEM_BARS = 16
STEM_BPM = 120.0
STEM_SECONDS = STEM_BARS * 4.0 * (60.0 / STEM_BPM)  # 32.0 s exact
STEM_FRAMES = int(round(STEM_SECONDS * SR))          # 1,536,000 samples exact


# ---------------------------------------------------------------------------------------------------------------------
# Physical-Modeling DSP & Convolution Reverb Primitives
# ---------------------------------------------------------------------------------------------------------------------
def _rng(seed: int) -> np.random.Generator:
    return np.random.Generator(np.random.PCG64(seed & 0xFFFFFFFF))


def _bandpass(x: np.ndarray, lo: float, hi: float, order: int = 2) -> np.ndarray:
    nyq = SR * 0.5
    sos = signal.butter(order, [max(20.0, lo) / nyq, min(nyq * 0.96, hi) / nyq], btype="bandpass", output="sos")
    return signal.sosfilt(sos, x)


def _lowpass(x: np.ndarray, cutoff: float, order: int = 2) -> np.ndarray:
    nyq = SR * 0.5
    sos = signal.butter(order, min(nyq * 0.96, max(25.0, cutoff)) / nyq, btype="lowpass", output="sos")
    return signal.sosfilt(sos, x)


def _highpass(x: np.ndarray, cutoff: float, order: int = 2) -> np.ndarray:
    nyq = SR * 0.5
    sos = signal.butter(order, max(15.0, min(nyq * 0.9, cutoff)) / nyq, btype="highpass", output="sos")
    return signal.sosfilt(sos, x)


def _cathedral_ir(dur_sec: float = 0.85, decay: float = 5.5, seed: int = 9001, stereo: bool = False) -> np.ndarray:
    n = int(dur_sec * SR)
    t = np.arange(n, dtype=np.float64) / SR
    env = np.exp(-t * decay)
    # Early stone-wall reflections
    early_ms = (7, 13, 21, 34, 49, 68)
    if not stereo:
        r = _rng(seed)
        ir = r.standard_normal(n) * env * 0.35
        ir = _lowpass(ir, 4800.0)
        for ms in early_ms:
            idx = int(ms * SR / 1000)
            if idx < n:
                ir[idx] += 0.45 * math.exp(-ms / 45.0)
        ir[0] += 1.0
        return ir / (np.sqrt(np.sum(ir * ir)) + 1e-9)
    ch = []
    for c in range(2):
        r = _rng(seed + c * 313)
        x = r.standard_normal(n) * env * 0.35
        x = _lowpass(x, 4200.0)
        for j, ms in enumerate(early_ms):
            idx = int((ms + c * 2.5 + j * 0.7) * SR / 1000)
            if idx < n:
                x[idx] += 0.42 * math.exp(-ms / 45.0)
        x[0] += 1.0
        x /= (np.sqrt(np.sum(x * x)) + 1e-9)
        ch.append(x)
    return np.stack(ch, axis=0)


def _convolve_reverb(x: np.ndarray, wet: float = 0.25, ir_sec: float = 0.7, seed: int = 9001) -> np.ndarray:
    ir = _cathedral_ir(ir_sec, decay=6.0, seed=seed, stereo=False)
    wet_sig = signal.fftconvolve(x, ir, mode="full")[: len(x)]
    return x * (1.0 - wet) + wet_sig * wet


def _circular_convolve_stereo(x: np.ndarray, wet: float = 0.28, ir_sec: float = 1.4, seed: int = 9010) -> np.ndarray:
    """Circular FFT convolution so a loop's reverb tail wraps seamlessly into frame 0."""
    n = x.shape[1]
    ir = _cathedral_ir(ir_sec, decay=3.6, seed=seed, stereo=True)
    out = np.zeros_like(x)
    for c in range(2):
        ir_pad = np.zeros(n, dtype=np.float64)
        ir_pad[: min(n, ir.shape[1])] = ir[c, : min(n, ir.shape[1])]
        conv = np.fft.irfft(np.fft.rfft(x[c]) * np.fft.rfft(ir_pad), n=n)
        out[c] = x[c] * (1.0 - wet) + conv * wet
    return out


def _modal_bank(
    dur_sec: float,
    base_hz: float,
    ratios: list[float],
    amps: list[float],
    decays: list[float],
    seed: int,
    strike_noise: float = 0.35,
) -> np.ndarray:
    """Physical-modeling inharmonic modal resonator (steel blades, anvils, ice shards, shields)."""
    n = int(dur_sec * SR)
    t = np.arange(n, dtype=np.float64) / SR
    r = _rng(seed)
    y = np.zeros(n, dtype=np.float64)
    for ratio, amp, dec in zip(ratios, amps, decays):
        f = base_hz * ratio * (1.0 + r.uniform(-0.004, 0.004))
        if f >= SR * 0.45:
            continue
        phase = r.uniform(0.0, 2.0 * math.pi)
        # Subtle nonlinear pitch drop on heavy metallic strike
        pitch_mod = 1.0 + 0.015 * np.exp(-t * 45.0)
        inst_phase = 2.0 * math.pi * f * np.cumsum(pitch_mod) / SR + phase
        y += amp * np.sin(inst_phase) * np.exp(-t * dec) * (1.0 - np.exp(-t * 900.0))
    if strike_noise > 0.0:
        imp = _bandpass(r.standard_normal(n), 1800.0, 11000.0) * np.exp(-t * 65.0)
        y += imp * strike_noise
    return y


def _sub_impact(dur_sec: float, f_start: float, f_end: float, decay: float = 8.0) -> np.ndarray:
    n = int(dur_sec * SR)
    t = np.arange(n, dtype=np.float64) / SR
    freq = f_end + (f_start - f_end) * np.exp(-t * 24.0)
    phase = 2.0 * math.pi * np.cumsum(freq) / SR
    env = (1.0 - np.exp(-t * 450.0)) * np.exp(-t * decay)
    return np.tanh(np.sin(phase) * 1.45) * env


def _soft_clip_fade(x: np.ndarray, tail_fade_sec: float = 0.04) -> np.ndarray:
    y = np.tanh(x * 0.92)
    y = _highpass(y, 26.0, order=2)  # DC & subsonic cleanup
    n_fade = min(len(y), int(tail_fade_sec * SR))
    if n_fade > 0:
        y[-n_fade:] *= np.cos(np.linspace(0.0, math.pi * 0.5, n_fade)) ** 2
    peak = float(np.max(np.abs(y))) + 1e-9
    return (y / peak * 0.72).reshape(1, -1)


# ---------------------------------------------------------------------------------------------------------------------
# High-Definition 48 kHz Foley Transient Sample Bank (`unreal/Audio/samples/`)
# ---------------------------------------------------------------------------------------------------------------------
def ensure_foley_samples() -> dict[str, np.ndarray]:
    """Ensures 48 kHz mono WAV foley transient layers exist in `unreal/Audio/samples/` and returns loaded arrays."""
    SAMPLES_DIR.mkdir(parents=True, exist_ok=True)
    bank_builders: dict[str, Callable[[], np.ndarray]] = {
        "foley_steel_clang": lambda: _modal_bank(
            0.55, 780.0,
            [1.0, 1.58, 2.756, 4.12, 5.404, 7.21, 9.85],
            [0.8, 0.55, 0.95, 0.45, 0.60, 0.35, 0.25],
            [5.2, 7.0, 6.4, 9.5, 11.0, 14.0, 18.0],
            seed=101, strike_noise=0.55,
        ),
        "foley_bow_snap": lambda: (
            _modal_bank(0.28, 240.0, [1.0, 2.01, 3.04, 5.1], [0.9, 0.5, 0.3, 0.15], [14, 18, 24, 30], seed=102, strike_noise=0.4)
            + _bandpass(_rng(103).standard_normal(int(0.28 * SR)), 1400, 6200) * np.exp(-np.arange(int(0.28 * SR)) / (0.025 * SR)) * 0.65
        ),
        "foley_ice_shatter": lambda: _build_ice_transient(0.65, 104),
        "foley_fire_whoosh": lambda: _build_fire_transient(0.75, 105),
        "foley_armor_step": lambda: (
            _sub_impact(0.24, 145.0, 48.0, decay=18.0) * 0.7
            + _modal_bank(0.24, 940.0, [1.0, 2.31, 4.18], [0.4, 0.35, 0.25], [22, 28, 35], seed=106, strike_noise=0.45) * 0.55
        ),
        "foley_wood_splinter": lambda: _build_wood_splinter_transient(0.50, 107),
    }
    loaded: dict[str, np.ndarray] = {}
    for name, fn in bank_builders.items():
        path = SAMPLES_DIR / f"{name}.wav"
        if not path.is_file():
            y = fn()
            y = y / (float(np.max(np.abs(y))) + 1e-9) * 0.85
            sf.write(str(path), y.astype(np.float32), SR, subtype="PCM_24")
        data, sr = sf.read(str(path), dtype="float64", always_2d=False)
        if data.ndim == 2:
            data = data.mean(axis=1)
        loaded[name] = data
    return loaded


def _build_ice_transient(dur_sec: float, seed: int) -> np.ndarray:
    n = int(dur_sec * SR)
    r = _rng(seed)
    y = np.zeros(n, dtype=np.float64)
    # 18 staggered crystalline fracture pings
    for i in range(18):
        off = int(r.uniform(0.0, 0.26) * SR)
        seg = int(0.18 * SR)
        if off + seg > n:
            seg = n - off
        if seg <= 16:
            continue
        t = np.arange(seg, dtype=np.float64) / SR
        f0 = r.uniform(2200.0, 7400.0)
        ping = (np.sin(2.0 * math.pi * f0 * t) + 0.5 * np.sin(2.0 * math.pi * f0 * 1.414 * t)) * np.exp(-t * r.uniform(18.0, 42.0))
        y[off : off + seg] += ping * r.uniform(0.25, 0.85)
    t_all = np.arange(n, dtype=np.float64) / SR
    crack = _highpass(r.standard_normal(n), 3200.0) * np.exp(-t_all * 28.0) * 0.75
    return y + crack


def _build_fire_transient(dur_sec: float, seed: int) -> np.ndarray:
    n = int(dur_sec * SR)
    r = _rng(seed)
    t = np.arange(n, dtype=np.float64) / SR
    roar = _bandpass(r.standard_normal(n), 110.0, 1400.0) * (1.0 - np.exp(-t * 32.0)) * np.exp(-t * 4.5)
    crackle = _bandpass(r.standard_normal(n), 2800.0, 9500.0) * (r.uniform(0.0, 1.0, n) > 0.988) * np.exp(-t * 3.2) * 2.2
    return roar * 0.9 + crackle * 0.65


def _build_wood_splinter_transient(dur_sec: float, seed: int) -> np.ndarray:
    n = int(dur_sec * SR)
    r = _rng(seed)
    y = np.zeros(n, dtype=np.float64)
    for i in range(12):
        off = int(r.uniform(0.0, 0.22) * SR)
        seg = int(0.09 * SR)
        if off + seg > n:
            seg = n - off
        if seg <= 16:
            continue
        t = np.arange(seg, dtype=np.float64) / SR
        snap = _bandpass(r.standard_normal(seg), r.uniform(450.0, 1200.0), r.uniform(2200.0, 5800.0))
        y[off : off + seg] += snap * np.exp(-t * r.uniform(35.0, 75.0)) * r.uniform(0.35, 1.0)
    return y


def _mix_sample(dst: np.ndarray, src: np.ndarray, gain: float, offset_sec: float = 0.0, rate: float = 1.0) -> None:
    if abs(rate - 1.0) > 1e-4:
        new_len = max(8, int(round(len(src) / rate)))
        src = np.interp(np.linspace(0, len(src) - 1, new_len), np.arange(len(src)), src)
    off = int(offset_sec * SR)
    if off >= len(dst):
        return
    take = min(len(src), len(dst) - off)
    dst[off : off + take] += src[:take] * gain


# ---------------------------------------------------------------------------------------------------------------------
# 16 New 3A Combat SFX Cues (Sample-Layered Foley + Physical Modeling + Convolution Reverb)
# ---------------------------------------------------------------------------------------------------------------------
def _render_parry_clang(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 0.85
    y = np.zeros(int(dur * SR), dtype=np.float64)
    pitch = (1.0, 1.07, 0.93, 1.13)[v % 4]
    # Layered steel transient sample + resonant anvil/sword modal overtones + sub punch + stone reverb
    _mix_sample(y, samples["foley_steel_clang"], 0.85, 0.0, rate=pitch)
    y += _modal_bank(
        dur, 1120.0 * pitch,
        [1.0, 1.87, 2.76, 4.35, 6.12],
        [0.85, 0.65, 0.90, 0.50, 0.35],
        [4.2, 5.8, 4.9, 8.2, 11.5],
        seed=seed, strike_noise=0.40,
    ) * 0.72
    y += _sub_impact(dur, 240.0 * pitch, 72.0, decay=16.0) * 0.45
    y = _convolve_reverb(y, wet=0.28, ir_sec=0.65, seed=seed + 19)
    return _soft_clip_fade(y)


def _render_poise_break(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.15
    y = np.zeros(int(dur * SR), dtype=np.float64)
    _mix_sample(y, samples["foley_steel_clang"], 0.75, 0.0, rate=0.68)
    _mix_sample(y, samples["foley_wood_splinter"], 0.65, 0.02, rate=0.82)
    y += _sub_impact(dur, 175.0, 34.0, decay=5.8) * 1.15
    y += _modal_bank(dur, 310.0, [1.0, 1.49, 2.38, 3.91], [0.8, 0.55, 0.45, 0.3], [3.5, 4.8, 6.2, 8.5], seed=seed, strike_noise=0.5) * 0.65
    y = _convolve_reverb(y, wet=0.35, ir_sec=0.85, seed=seed + 23)
    return _soft_clip_fade(y)


def _render_execution_hit(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.35
    y = np.zeros(int(dur * SR), dtype=np.float64)
    _mix_sample(y, samples["foley_steel_clang"], 0.80, 0.0, rate=0.86)
    _mix_sample(y, samples["foley_wood_splinter"], 0.85, 0.03, rate=0.72)
    _mix_sample(y, samples["foley_armor_step"], 0.70, 0.14, rate=0.78)
    y += _sub_impact(dur, 195.0, 30.0, decay=4.6) * 1.35
    # Visceral low brass / blade resonance drop
    t = np.arange(len(y), dtype=np.float64) / SR
    drop = np.sin(2.0 * math.pi * np.cumsum(92.0 * np.exp(-t * 1.8) + 32.0) / SR) * np.exp(-t * 3.8)
    y += drop * 0.55
    y = _convolve_reverb(y, wet=0.38, ir_sec=0.95, seed=seed + 29)
    return _soft_clip_fade(y)


def _render_awaken_warrior(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.80
    y = np.zeros(int(dur * SR), dtype=np.float64)
    _mix_sample(y, samples["foley_steel_clang"], 0.90, 0.04, rate=0.75)
    _mix_sample(y, samples["foley_fire_whoosh"], 1.15, 0.08, rate=0.85)
    _mix_sample(y, samples["foley_fire_whoosh"], 0.80, 0.35, rate=0.68)
    y += _sub_impact(dur, 160.0, 32.0, decay=2.8) * 1.25
    # Forged ember horn swell (D2 + A2 + D3)
    t = np.arange(len(y), dtype=np.float64) / SR
    env = (1.0 - np.exp(-t * 12.0)) * np.exp(-t * 1.9)
    horn = (np.tanh(2.4 * np.sin(2 * math.pi * 73.42 * t)) + 0.65 * np.sin(2 * math.pi * 110.0 * t) + 0.45 * np.sin(2 * math.pi * 146.83 * t))
    y += _lowpass(horn, 1150.0) * env * 0.42
    y = _convolve_reverb(y, wet=0.36, ir_sec=1.1, seed=seed + 31)
    return _soft_clip_fade(y)


def _render_awaken_mage(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.85
    y = np.zeros(int(dur * SR), dtype=np.float64)
    _mix_sample(y, samples["foley_ice_shatter"], 0.70, 0.02, rate=1.15)
    y += _sub_impact(dur, 210.0, 46.0, decay=3.2) * 0.90
    # Astral Archon harmonic shimmer chord (D3, A3, F4, A4, C5, E5)
    t = np.arange(len(y), dtype=np.float64) / SR
    env = (1.0 - np.exp(-t * 16.0)) * np.exp(-t * 1.75)
    freqs = (146.83, 220.0, 349.23, 440.0, 523.25, 659.25, 880.0)
    chord = sum((0.65 / (i + 1) ** 0.45) * np.sin(2 * math.pi * f * (1.0 + 0.005 * np.sin(2 * math.pi * 5.2 * t)) * t)
                for i, f in enumerate(freqs))
    y += chord * env * 0.48
    y = _convolve_reverb(y, wet=0.42, ir_sec=1.2, seed=seed + 37)
    return _soft_clip_fade(y)


def _render_awaken_rogue(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.60
    y = np.zeros(int(dur * SR), dtype=np.float64)
    _mix_sample(y, samples["foley_steel_clang"], 0.85, 0.0, rate=1.42)
    _mix_sample(y, samples["foley_bow_snap"], 0.90, 0.06, rate=1.18)
    _mix_sample(y, samples["foley_steel_clang"], 0.65, 0.16, rate=1.68)
    y += _sub_impact(dur, 185.0, 36.0, decay=4.5) * 1.05
    # Spectral shadow whoosh sweep
    t = np.arange(len(y), dtype=np.float64) / SR
    r = _rng(seed)
    whoosh = _bandpass(r.standard_normal(len(y)), 320.0, 3600.0) * np.sin(math.pi * np.clip(t / 0.55, 0, 1)) ** 1.4 * np.exp(-t * 2.4)
    y += whoosh * 0.72
    y = _convolve_reverb(y, wet=0.34, ir_sec=0.95, seed=seed + 41)
    return _soft_clip_fade(y)


def _render_reaction_shatter(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.10
    y = np.zeros(int(dur * SR), dtype=np.float64)
    _mix_sample(y, samples["foley_ice_shatter"], 1.15, 0.0, rate=1.0)
    _mix_sample(y, samples["foley_ice_shatter"], 0.75, 0.05, rate=1.28)
    y += _sub_impact(dur, 220.0, 52.0, decay=11.0) * 0.75
    y = _convolve_reverb(y, wet=0.32, ir_sec=0.75, seed=seed + 43)
    return _soft_clip_fade(y)


def _render_reaction_detonate(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.35
    y = np.zeros(int(dur * SR), dtype=np.float64)
    _mix_sample(y, samples["foley_fire_whoosh"], 1.25, 0.0, rate=0.82)
    _mix_sample(y, samples["foley_wood_splinter"], 0.65, 0.02, rate=0.75)
    y += _sub_impact(dur, 165.0, 28.0, decay=3.8) * 1.40
    t = np.arange(len(y), dtype=np.float64) / SR
    blast = _lowpass(_rng(seed).standard_normal(len(y)), 520.0) * np.exp(-t * 4.2) * 1.1
    y += blast
    y = _convolve_reverb(y, wet=0.36, ir_sec=0.95, seed=seed + 47)
    return _soft_clip_fade(y)


def _render_reaction_overload(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.05
    y = np.zeros(int(dur * SR), dtype=np.float64)
    _mix_sample(y, samples["foley_bow_snap"], 0.85, 0.0, rate=1.45)
    y += _sub_impact(dur, 240.0, 42.0, decay=8.5) * 0.95
    # Electric arc crackle + FM plasma buzz
    t = np.arange(len(y), dtype=np.float64) / SR
    r = _rng(seed)
    mod = np.sin(2 * math.pi * 640.0 * t) * 8.0 * np.exp(-t * 5.0)
    arc = np.tanh(np.sin(2 * math.pi * 190.0 * t + mod) * 2.2) * np.exp(-t * 5.2)
    zaps = _bandpass(r.standard_normal(len(y)), 2400.0, 12000.0) * (r.uniform(0.0, 1.0, len(y)) > 0.97) * np.exp(-t * 4.5) * 2.4
    y += arc * 0.55 + zaps * 0.70
    y = _convolve_reverb(y, wet=0.30, ir_sec=0.70, seed=seed + 53)
    return _soft_clip_fade(y)


def _render_weapon_swap(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 0.42
    y = np.zeros(int(dur * SR), dtype=np.float64)
    _mix_sample(y, samples["foley_steel_clang"], 0.55, 0.04, rate=1.55)
    _mix_sample(y, samples["foley_armor_step"], 0.50, 0.0, rate=1.35)
    t = np.arange(len(y), dtype=np.float64) / SR
    # Scabbard leather/steel slide shimmer
    slide = _bandpass(_rng(seed).standard_normal(len(y)), 2400.0, 7800.0) * np.sin(math.pi * np.clip(t / 0.16, 0, 1)) * 0.55
    y += slide
    y = _convolve_reverb(y, wet=0.14, ir_sec=0.35, seed=seed + 59)
    return _soft_clip_fade(y)


def _render_prop_smash(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 0.85
    y = np.zeros(int(dur * SR), dtype=np.float64)
    rate = (1.0, 0.88, 1.14)[v % 3]
    _mix_sample(y, samples["foley_wood_splinter"], 1.10, 0.0, rate=rate)
    _mix_sample(y, samples["foley_armor_step"], 0.65, 0.04, rate=rate * 0.85)
    _mix_sample(y, samples["foley_wood_splinter"], 0.45, 0.16, rate=rate * 1.25)
    y += _sub_impact(dur, 155.0 * rate, 42.0, decay=12.0) * 0.90
    y = _convolve_reverb(y, wet=0.26, ir_sec=0.60, seed=seed + 61)
    return _soft_clip_fade(y)


# ---------------------------------------------------------------------------------------------------------------------
# Wave 2 — 8 Hybrid-Foley 3A Labyrinth, Ember Tower & Boss Unique SFX Cues
# ---------------------------------------------------------------------------------------------------------------------
def _render_labyrinth_rift_enter(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.75
    y = np.zeros(int(dur * SR), dtype=np.float64)
    t = np.arange(len(y), dtype=np.float64) / SR
    r = _rng(seed)
    # Dimensional air tear + breach-violet FM harmonic portal swell + obsidian sub-boom
    _mix_sample(y, samples["foley_fire_whoosh"], 0.72, 0.05, rate=0.62)
    _mix_sample(y, samples["foley_ice_shatter"], 0.48, 0.18, rate=0.74)
    y += _sub_impact(dur, 142.0, 28.0, decay=2.4) * 1.28
    # Breach-violet Phrygian shimmer (C#2, G#2, D3, G#3, E4)
    env = (1.0 - np.exp(-t * 8.5)) * np.exp(-t * 1.65)
    mod = np.sin(2 * math.pi * 6.5 * t) * 1.4
    chord = sum(
        (0.50 / (i + 1) ** 0.5) * np.sin(2 * math.pi * f * t + mod * (0.2 + 0.12 * i))
        for i, f in enumerate((69.30, 103.83, 146.83, 207.65, 329.63, 415.30))
    )
    whoosh = _bandpass(r.standard_normal(len(y)), 180.0, 2600.0) * (np.sin(math.pi * np.clip(t / 0.75, 0, 1)) ** 1.3) * np.exp(-t * 1.8)
    y += chord * env * 0.52 + whoosh * 0.60
    y = _convolve_reverb(y, wet=0.40, ir_sec=1.15, seed=seed + 71)
    return _soft_clip_fade(y)


def _render_boon_pick(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.40
    y = np.zeros(int(dur * SR), dtype=np.float64)
    t = np.arange(len(y), dtype=np.float64) / SR
    # Rune seal transient + crystalline celestial dark-gold chord arpeggio
    _mix_sample(y, samples["foley_steel_clang"], 0.52, 0.0, rate=1.68)
    _mix_sample(y, samples["foley_ice_shatter"], 0.45, 0.05, rate=1.35)
    y += _sub_impact(dur, 210.0, 58.0, decay=6.2) * 0.72
    notes = ((0.0, 277.18), (0.04, 415.30), (0.08, 554.37), (0.12, 659.25), (0.16, 830.61), (0.20, 1108.73))
    for off, f in notes:
        s0 = int(off * SR)
        seg = len(y) - s0
        if seg <= 16:
            continue
        tn = np.arange(seg, dtype=np.float64) / SR
        env = (1.0 - np.exp(-tn * 140.0)) * np.exp(-tn * 2.8)
        tone = (np.sin(2 * math.pi * f * tn) + 0.35 * np.sin(4 * math.pi * f * tn) + 0.14 * np.sin(6 * math.pi * f * tn))
        y[s0:] += tone * env * 0.34
    y = _convolve_reverb(y, wet=0.38, ir_sec=0.95, seed=seed + 73)
    return _soft_clip_fade(y)


def _render_cursed_floor_gong(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 2.60
    y = np.zeros(int(dur * SR), dtype=np.float64)
    # Massive cracked obsidian-bronze cathedral gong + dread sub-bass drop
    _mix_sample(y, samples["foley_steel_clang"], 0.85, 0.0, rate=0.46)
    y += _sub_impact(dur, 108.0, 28.0, decay=1.45) * 1.30
    y += _modal_bank(
        dur, 98.0,
        [1.0, 1.414, 1.762, 2.238, 2.891, 3.620, 4.710, 6.18],
        [0.95, 0.80, 0.72, 0.65, 0.52, 0.42, 0.30, 0.20],
        [1.15, 1.35, 1.65, 1.95, 2.40, 3.10, 4.20, 5.80],
        seed=seed, strike_noise=0.48,
    ) * 0.78
    # Slow metallic shimmer bloom on gong body
    t = np.arange(len(y), dtype=np.float64) / SR
    bloom = _bandpass(_rng(seed + 5).standard_normal(len(y)), 280.0, 1800.0) * (1.0 - np.exp(-t * 3.2)) * np.exp(-t * 1.45)
    y += bloom * 0.35
    y = _convolve_reverb(y, wet=0.44, ir_sec=1.35, seed=seed + 79)
    return _soft_clip_fade(y, tail_fade_sec=0.10)


def _render_tower_upgrade(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.55
    y = np.zeros(int(dur * SR), dtype=np.float64)
    # Double anvil forge strike + heavy stone masonry settle + warm heroic fifth chime
    _mix_sample(y, samples["foley_steel_clang"], 0.92, 0.0, rate=1.08)
    _mix_sample(y, samples["foley_wood_splinter"], 0.55, 0.04, rate=0.76)
    _mix_sample(y, samples["foley_steel_clang"], 0.80, 0.14, rate=1.24)
    _mix_sample(y, samples["foley_armor_step"], 0.65, 0.09, rate=0.82)
    y += _sub_impact(dur, 175.0, 44.0, decay=5.5) * 1.05
    for off, f in ((0.14, 146.83), (0.20, 220.0), (0.26, 293.66), (0.32, 440.0), (0.38, 587.33)):
        s0 = int(off * SR)
        tn = np.arange(len(y) - s0, dtype=np.float64) / SR
        env = (1.0 - np.exp(-tn * 45.0)) * np.exp(-tn * 2.3)
        brass = np.tanh(1.8 * (np.sin(2 * math.pi * f * tn) + 0.45 * np.sin(4 * math.pi * f * tn)))
        y[s0:] += _lowpass(brass, 2200.0) * env * 0.28
    y = _convolve_reverb(y, wet=0.34, ir_sec=0.90, seed=seed + 83)
    return _soft_clip_fade(y)


def _render_tower_blessing(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.65
    y = np.zeros(int(dur * SR), dtype=np.float64)
    t = np.arange(len(y), dtype=np.float64) / SR
    # Warm hearth fire swell + golden sanctuary bell & harmonic pad
    _mix_sample(y, samples["foley_fire_whoosh"], 0.88, 0.0, rate=0.92)
    _mix_sample(y, samples["foley_ice_shatter"], 0.36, 0.08, rate=1.42)
    y += _sub_impact(dur, 165.0, 52.0, decay=4.2) * 0.72
    env = (1.0 - np.exp(-t * 10.0)) * np.exp(-t * 1.95)
    freqs = (146.83, 220.0, 293.66, 369.99, 440.0, 587.33, 880.0)
    pad = sum((0.55 / (i + 1) ** 0.5) * np.sin(2 * math.pi * f * (1.0 + 0.004 * np.sin(2 * math.pi * 4.2 * t)) * t)
              for i, f in enumerate(freqs))
    y += pad * env * 0.44
    y = _convolve_reverb(y, wet=0.40, ir_sec=1.05, seed=seed + 89)
    return _soft_clip_fade(y)


def _render_unique_emberbrand(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.30
    y = np.zeros(int(dur * SR), dtype=np.float64)
    # Greatsword molten slash + roaring thermobaric fire wave
    _mix_sample(y, samples["foley_steel_clang"], 0.92, 0.0, rate=0.94)
    _mix_sample(y, samples["foley_fire_whoosh"], 1.30, 0.02, rate=0.86)
    _mix_sample(y, samples["foley_fire_whoosh"], 0.95, 0.16, rate=0.70)
    y += _sub_impact(dur, 188.0, 32.0, decay=4.0) * 1.32
    t = np.arange(len(y), dtype=np.float64) / SR
    roar = _bandpass(_rng(seed).standard_normal(len(y)), 120.0, 1200.0) * (1.0 - np.exp(-t * 42.0)) * np.exp(-t * 3.6)
    y += roar * 0.75
    y = _convolve_reverb(y, wet=0.34, ir_sec=0.85, seed=seed + 97)
    return _soft_clip_fade(y)


def _render_unique_bell_toll(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.95
    y = np.zeros(int(dur * SR), dtype=np.float64)
    # Corpseherd funerary iron bell strike + breach-violet harmonic shockwave ring
    _mix_sample(y, samples["foley_steel_clang"], 0.85, 0.0, rate=0.78)
    y += _sub_impact(dur, 158.0, 36.0, decay=3.2) * 1.10
    y += _modal_bank(
        dur, 233.08,
        [0.5, 1.0, 1.189, 1.50, 2.0, 2.51, 3.01, 4.12],
        [0.65, 0.95, 0.78, 0.62, 0.55, 0.42, 0.32, 0.22],
        [1.6, 1.9, 2.3, 2.8, 3.4, 4.2, 5.4, 7.2],
        seed=seed, strike_noise=0.45,
    ) * 0.82
    t = np.arange(len(y), dtype=np.float64) / SR
    ring_pulse = np.sin(2 * math.pi * 466.16 * t) * (0.5 + 0.5 * np.sin(2 * math.pi * 7.5 * t)) * np.exp(-t * 2.4)
    y += ring_pulse * 0.28
    y = _convolve_reverb(y, wet=0.40, ir_sec=1.15, seed=seed + 101)
    return _soft_clip_fade(y)


def _render_unique_grave_cleave(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.25
    y = np.zeros(int(dur * SR), dtype=np.float64)
    # Trench-spade battleaxe cleave + splintering bone & fractured stone eruption
    _mix_sample(y, samples["foley_steel_clang"], 0.88, 0.0, rate=0.72)
    _mix_sample(y, samples["foley_wood_splinter"], 1.15, 0.02, rate=0.80)
    _mix_sample(y, samples["foley_armor_step"], 0.85, 0.05, rate=0.68)
    _mix_sample(y, samples["foley_wood_splinter"], 0.75, 0.14, rate=1.18)
    y += _sub_impact(dur, 172.0, 29.0, decay=4.4) * 1.38
    t = np.arange(len(y), dtype=np.float64) / SR
    gravel = _bandpass(_rng(seed).standard_normal(len(y)), 320.0, 3400.0) * np.exp(-t * 4.8) * 0.65
    y += gravel
    y = _convolve_reverb(y, wet=0.34, ir_sec=0.85, seed=seed + 103)
    return _soft_clip_fade(y)


# ---------------------------------------------------------------------------------------------------------------------
# Wave 3 — 5 Hybrid-Foley 3A Dynamic Breach Fissure & Hero Armor Tier Progression SFX Cues
# ---------------------------------------------------------------------------------------------------------------------
def _render_breach_open(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.60
    y = np.zeros(int(dur * SR), dtype=np.float64)
    t = np.arange(len(y), dtype=np.float64) / SR
    r = _rng(seed)
    # Dimensional obsidian crack + crimson-violet vacuum rip + tectonic bass bloom
    _mix_sample(y, samples["foley_ice_shatter"], 0.78, 0.0, rate=0.64)
    _mix_sample(y, samples["foley_fire_whoosh"], 0.95, 0.06, rate=0.58)
    _mix_sample(y, samples["foley_wood_splinter"], 0.55, 0.03, rate=0.70)
    y += _sub_impact(dur, 154.0, 27.0, decay=2.6) * 1.35
    # Dissonant crimson-violet breach harmonic shear (C#2, G2 tritone, C#3, D3, G#3)
    env = (1.0 - np.exp(-t * 9.0)) * np.exp(-t * 1.75)
    fm = np.sin(2.0 * math.pi * 8.5 * t) * 1.8 * np.exp(-t * 1.2)
    tear = sum(
        (0.48 / (i + 1) ** 0.45) * np.sin(2.0 * math.pi * f * t + fm * (0.25 + 0.14 * i))
        for i, f in enumerate((69.30, 98.00, 138.59, 146.83, 207.65, 311.13))
    )
    suction = _bandpass(r.standard_normal(len(y)), 240.0, 4200.0) * (np.sin(math.pi * np.clip(t / 0.78, 0.0, 1.0)) ** 1.25) * np.exp(-t * 1.9)
    y += tear * env * 0.56 + suction * 0.68
    y = _convolve_reverb(y, wet=0.38, ir_sec=1.05, seed=seed + 107)
    return _soft_clip_fade(y)


def _render_breach_wave(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.25
    y = np.zeros(int(dur * SR), dtype=np.float64)
    t = np.arange(len(y), dtype=np.float64) / SR
    r = _rng(seed)
    # Escalating breach-pulse war horn + electric rift shockwave ring + heavy metallic shudder
    _mix_sample(y, samples["foley_steel_clang"], 0.72, 0.0, rate=0.66)
    _mix_sample(y, samples["foley_bow_snap"], 0.82, 0.04, rate=1.22)
    y += _sub_impact(dur, 178.0, 34.0, decay=3.6) * 1.24
    # Rising pulse sweep 95 -> 240 Hz + harmonic warning horn
    sweep_f = 95.0 + 145.0 * (1.0 - np.exp(-t * 5.2)) * np.exp(-t * 1.5)
    sweep = np.tanh(1.9 * np.sin(2.0 * math.pi * np.cumsum(sweep_f) / SR)) * (1.0 - np.exp(-t * 28.0)) * np.exp(-t * 2.9)
    crack = _bandpass(r.standard_normal(len(y)), 1400.0, 8800.0) * (r.uniform(0.0, 1.0, len(y)) > 0.978) * np.exp(-t * 4.0) * 1.8
    y += sweep * 0.58 + crack * 0.52
    y = _convolve_reverb(y, wet=0.34, ir_sec=0.88, seed=seed + 109)
    return _soft_clip_fade(y)


def _render_breach_seal(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.65
    y = np.zeros(int(dur * SR), dtype=np.float64)
    t = np.arange(len(y), dtype=np.float64) / SR
    # Vacuum implosion snap followed by triumphant golden-violet cathedral reward burst
    _mix_sample(y, samples["foley_ice_shatter"], 0.82, 0.04, rate=1.18)
    _mix_sample(y, samples["foley_steel_clang"], 0.76, 0.02, rate=1.26)
    _mix_sample(y, samples["foley_fire_whoosh"], 0.70, 0.10, rate=1.08)
    y += _sub_impact(dur, 192.0, 42.0, decay=3.8) * 1.12
    # Golden heroic major-9th resolve arpeggio + shimmering choir bell (D3, A3, D4, F#4, A4, E5)
    for off, freq in ((0.06, 146.83), (0.11, 220.0), (0.16, 293.66), (0.22, 369.99), (0.28, 440.0), (0.34, 659.25)):
        s0 = int(off * SR)
        tn = np.arange(len(y) - s0, dtype=np.float64) / SR
        env = (1.0 - np.exp(-tn * 55.0)) * np.exp(-tn * 2.4)
        bell = np.sin(2.0 * math.pi * freq * tn) + 0.42 * np.sin(4.0 * math.pi * freq * tn) + 0.18 * np.sin(6.0 * math.pi * freq * tn)
        y[s0:] += bell * env * 0.30
    y = _convolve_reverb(y, wet=0.40, ir_sec=1.08, seed=seed + 113)
    return _soft_clip_fade(y)


def _render_breach_collapse(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.40
    y = np.zeros(int(dur * SR), dtype=np.float64)
    t = np.arange(len(y), dtype=np.float64) / SR
    r = _rng(seed)
    # Failing rift implosion: descending obsidian rumble, brittle crystal collapse & extinguished ash hush
    _mix_sample(y, samples["foley_wood_splinter"], 0.90, 0.0, rate=0.68)
    _mix_sample(y, samples["foley_ice_shatter"], 0.65, 0.08, rate=0.58)
    _mix_sample(y, samples["foley_armor_step"], 0.72, 0.14, rate=0.62)
    y += _sub_impact(dur, 132.0, 26.0, decay=2.9) * 1.30
    # Pitch-diving dying resonance (260 Hz -> 42 Hz)
    dive_f = 42.0 + 218.0 * np.exp(-t * 3.6)
    dive = np.tanh(1.8 * np.sin(2.0 * math.pi * np.cumsum(dive_f) / SR)) * (1.0 - np.exp(-t * 30.0)) * np.exp(-t * 2.4)
    ash = _bandpass(r.standard_normal(len(y)), 180.0, 2200.0) * np.exp(-t * 2.8) * 0.62
    y += dive * 0.56 + ash
    y = _convolve_reverb(y, wet=0.36, ir_sec=0.95, seed=seed + 127)
    return _soft_clip_fade(y)


def _render_armor_tier_equip(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.15
    y = np.zeros(int(dur * SR), dtype=np.float64)
    t = np.arange(len(y), dtype=np.float64) / SR
    # Forged plate clasp lock + molten anvil ring + ascending sovereign gold shimmer
    _mix_sample(y, samples["foley_armor_step"], 0.88, 0.0, rate=1.18)
    _mix_sample(y, samples["foley_steel_clang"], 0.96, 0.05, rate=1.12)
    _mix_sample(y, samples["foley_fire_whoosh"], 0.62, 0.10, rate=1.24)
    y += _sub_impact(dur, 184.0, 48.0, decay=6.2) * 0.88
    # Forged golden steel harmonic clasp chime (A3, E4, A4, C#5, E5)
    y += _modal_bank(
        dur, 440.0,
        [1.0, 1.50, 2.0, 2.52, 3.0, 4.02],
        [0.65, 0.58, 0.72, 0.44, 0.36, 0.24],
        [3.1, 3.8, 3.4, 4.9, 5.6, 7.2],
        seed=seed, strike_noise=0.28,
    ) * 0.58
    shimmer = sum(
        (0.26 / (i + 1) ** 0.5) * np.sin(2.0 * math.pi * f * t)
        for i, f in enumerate((220.0, 329.63, 440.0, 554.37, 659.25))
    ) * (1.0 - np.exp(-t * 18.0)) * np.exp(-t * 3.1)
    y += shimmer * 0.45
    y = _convolve_reverb(y, wet=0.28, ir_sec=0.72, seed=seed + 131)
    return _soft_clip_fade(y)


# ---------------------------------------------------------------------------------------------------------------------
# Wave 4 — 6 Hybrid-Foley 3A Chapter 2 Hanging Wood, Volgan Eclipse Boss & Boss Unique SFX Cues
# ---------------------------------------------------------------------------------------------------------------------
def _render_volgan_chain_snap(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.45
    y = np.zeros(int(dur * SR), dtype=np.float64)
    t = np.arange(len(y), dtype=np.float64) / SR
    # Straining iron tension rattle -> massive snapped chain crack -> heavy shackle cascade & sub release
    _mix_sample(y, samples["foley_steel_clang"], 0.95, 0.0, rate=0.92)
    _mix_sample(y, samples["foley_bow_snap"], 0.90, 0.02, rate=0.78)
    _mix_sample(y, samples["foley_steel_clang"], 0.78, 0.09, rate=1.28)
    _mix_sample(y, samples["foley_steel_clang"], 0.65, 0.21, rate=1.46)
    _mix_sample(y, samples["foley_armor_step"], 0.75, 0.16, rate=0.74)
    y += _sub_impact(dur, 185.0, 32.0, decay=4.2) * 1.25
    y += _modal_bank(
        dur, 620.0,
        [1.0, 1.62, 2.48, 3.85, 5.42, 7.10],
        [0.80, 0.62, 0.85, 0.52, 0.40, 0.28],
        [3.6, 4.4, 3.9, 6.2, 7.8, 10.5],
        seed=seed, strike_noise=0.52,
    ) * 0.68
    whip = _bandpass(_rng(seed + 7).standard_normal(len(y)), 1600.0, 9200.0) * np.exp(-t * 14.0) * 0.62
    y += whip
    y = _convolve_reverb(y, wet=0.34, ir_sec=0.92, seed=seed + 137)
    return _soft_clip_fade(y)


def _render_volgan_howl(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 2.05
    y = np.zeros(int(dur * SR), dtype=np.float64)
    t = np.arange(len(y), dtype=np.float64) / SR
    r = _rng(seed)
    # Feral spectral dire-wolf howl: pitched rising-then-falling formant vocal sweep + chest snarl + eclipse shimmer
    _mix_sample(y, samples["foley_fire_whoosh"], 0.55, 0.0, rate=0.56)
    y += _sub_impact(dur, 128.0, 34.0, decay=2.1) * 0.82
    # Pitch contour: 155 Hz -> peaks 355 Hz around 0.65s -> mournful descent to 195 Hz
    f_contour = 155.0 + 205.0 * np.sin(math.pi * np.clip(t / 1.55, 0.0, 1.0)) ** 1.15 - 35.0 * np.clip((t - 1.2) / 0.85, 0.0, 1.0)
    vib = 1.0 + 0.012 * np.sin(2.0 * math.pi * 5.8 * t) * np.clip(t / 0.4, 0.0, 1.0)
    ph = 2.0 * math.pi * np.cumsum(f_contour * vib) / SR
    glottal = np.tanh(2.1 * (np.sin(ph) + 0.62 * np.sin(2.0 * ph) + 0.38 * np.sin(3.0 * ph) + 0.22 * np.sin(4.0 * ph)))
    env = (1.0 - np.exp(-t * 7.5)) * np.exp(-np.maximum(0.0, t - 0.95) * 2.4)
    # Wolf "oo -> aw -> oo" vocal tract formants
    howl = (_bandpass(glottal, 360.0, 680.0) * 0.95
            + _bandpass(glottal, 820.0, 1450.0) * 0.62
            + _bandpass(glottal, 2100.0, 3200.0) * 0.26) * env
    # Sub-octave feral growl & cold night breath
    growl_ph = 2.0 * math.pi * np.cumsum(f_contour * 0.5) / SR
    growl = np.tanh(2.6 * np.sin(growl_ph)) * (0.65 + 0.35 * np.sin(2.0 * math.pi * 24.0 * t)) * env * 0.34
    breath = _bandpass(r.standard_normal(len(y)), 520.0, 3400.0) * env * 0.28
    y += howl * 0.88 + growl + breath
    y = _convolve_reverb(y, wet=0.44, ir_sec=1.35, seed=seed + 139)
    return _soft_clip_fade(y, tail_fade_sec=0.08)


def _render_volgan_eclipse(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 2.20
    y = np.zeros(int(dur * SR), dtype=np.float64)
    t = np.arange(len(y), dtype=np.float64) / SR
    r = _rng(seed)
    # Apocalyptic Act-3 Eclipse darkening: vacuum suck-in -> deep seismic sub-drop -> silver glass shatter & dark B-Phrygian chord
    _mix_sample(y, samples["foley_ice_shatter"], 0.78, 0.16, rate=0.68)
    _mix_sample(y, samples["foley_fire_whoosh"], 0.85, 0.0, rate=0.52)
    y += _sub_impact(dur, 138.0, 26.0, decay=1.85) * 1.40
    # Dark B-Phrygian eclipse brass/choir chord (B1, F#2, C3 b2 tension, B2, D3, F#3)
    env = (1.0 - np.exp(-t * 5.2)) * np.exp(-t * 1.25)
    fm = np.sin(2.0 * math.pi * 4.5 * t) * 1.1
    chord = sum(
        (0.50 / (i + 1) ** 0.45) * np.sin(2.0 * math.pi * f * t + fm * (0.15 + 0.10 * i))
        for i, f in enumerate((61.74, 92.50, 123.47, 130.81, 146.83, 185.00, 246.94))
    )
    vacuum = _bandpass(r.standard_normal(len(y)), 140.0, 2400.0) * (np.sin(math.pi * np.clip(t / 0.85, 0.0, 1.0)) ** 1.4) * np.exp(-t * 1.4)
    y += chord * env * 0.56 + vacuum * 0.58
    y = _convolve_reverb(y, wet=0.46, ir_sec=1.40, seed=seed + 149)
    return _soft_clip_fade(y, tail_fade_sec=0.09)


def _render_hanged_drop(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.05
    y = np.zeros(int(dur * SR), dtype=np.float64)
    t = np.arange(len(y), dtype=np.float64) / SR
    r = _rng(seed)
    # Taut hemp rope creak & snap (0..0.14s) -> falling canopy whoosh (0.08..0.34s) -> heavy wet root-earth ambush slam (0.30s)
    _mix_sample(y, samples["foley_bow_snap"], 0.88, 0.0, rate=0.72)
    _mix_sample(y, samples["foley_wood_splinter"], 0.82, 0.28, rate=0.84)
    _mix_sample(y, samples["foley_armor_step"], 1.15, 0.30, rate=0.66)
    # Canopy whoosh downward pitch sweep
    whoosh_env = np.exp(-((t - 0.19) / 0.09) ** 2)
    whoosh = _bandpass(r.standard_normal(len(y)), 320.0, 3200.0) * whoosh_env * 0.78
    # Landing sub-thud at t=0.30s
    thud = _sub_impact(dur - 0.29, 162.0, 34.0, decay=8.5) * 1.32
    s0 = int(0.29 * SR)
    y[s0 : s0 + len(thud)] += thud
    y += whoosh
    y = _convolve_reverb(y, wet=0.28, ir_sec=0.65, seed=seed + 151)
    return _soft_clip_fade(y)


def _render_unique_eclipse_howl(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.50
    y = np.zeros(int(dur * SR), dtype=np.float64)
    t = np.arange(len(y), dtype=np.float64) / SR
    # Volgan's Moonfang proc: razor silver-blade cleave + condensed spectral eclipse wolf-howl shockwave
    _mix_sample(y, samples["foley_steel_clang"], 0.90, 0.0, rate=1.18)
    _mix_sample(y, samples["foley_ice_shatter"], 0.62, 0.03, rate=1.12)
    y += _sub_impact(dur, 182.0, 33.0, decay=3.6) * 1.25
    # Condensed high-impact arcane howl overtone sweep
    f_sw = 220.0 + 210.0 * np.sin(math.pi * np.clip(t / 0.95, 0.0, 1.0)) ** 1.1
    ph = 2.0 * math.pi * np.cumsum(f_sw) / SR
    howl = _bandpass(np.tanh(2.0 * (np.sin(ph) + 0.5 * np.sin(2.0 * ph) + 0.3 * np.sin(3.0 * ph))), 420.0, 2600.0)
    env = (1.0 - np.exp(-t * 22.0)) * np.exp(-t * 2.5)
    ring = sum(
        (0.32 / (i + 1) ** 0.45) * np.sin(2.0 * math.pi * f * t)
        for i, f in enumerate((246.94, 369.99, 493.88, 587.33, 739.99))
    ) * env
    y += howl * env * 0.68 + ring * 0.48
    y = _convolve_reverb(y, wet=0.38, ir_sec=1.05, seed=seed + 157)
    return _soft_clip_fade(y)


def _render_unique_cantor_choir(v: int, samples: dict[str, np.ndarray], seed: int) -> np.ndarray:
    dur = 1.75
    y = np.zeros(int(dur * SR), dtype=np.float64)
    t = np.arange(len(y), dtype=np.float64) / SR
    # Cantor's Lantern proc: pierced brass censer chime + luminous moonlight-violet gothic choir ring
    _mix_sample(y, samples["foley_steel_clang"], 0.68, 0.0, rate=1.42)
    y += _sub_impact(dur, 148.0, 42.0, decay=3.8) * 0.85
    # Brass censer modal bell harmonics (B3=246.94)
    y += _modal_bank(
        dur, 246.94,
        [1.0, 1.498, 2.0, 2.996, 3.82, 5.12],
        [0.85, 0.62, 0.72, 0.48, 0.32, 0.22],
        [1.9, 2.4, 2.8, 3.8, 4.9, 6.5],
        seed=seed, strike_noise=0.32,
    ) * 0.66
    # Luminous formant choir swell (Bm9: B3, D4, F#4, A4, C#5)
    env = (1.0 - np.exp(-t * 9.0)) * np.exp(-t * 1.75)
    choir_sig = np.zeros(len(y), dtype=np.float64)
    for i, hz in enumerate((246.94, 293.66, 369.99, 440.0, 554.37)):
        vib = 1.0 + 0.006 * np.sin(2.0 * math.pi * (4.8 + i * 0.3) * t)
        ph = 2.0 * math.pi * hz * np.cumsum(vib) / SR
        choir_sig += (0.55 / (i + 1) ** 0.35) * (np.sin(ph) + 0.55 * np.sin(2.0 * ph) + 0.3 * np.sin(3.0 * ph))
    choir_v = _bandpass(choir_sig, 420.0, 1100.0) * 0.75 + _bandpass(choir_sig, 1400.0, 2600.0) * 0.35
    y += choir_v * env * 0.62
    y = _convolve_reverb(y, wet=0.42, ir_sec=1.20, seed=seed + 163)
    return _soft_clip_fade(y)


# cue_id -> (asset_prefix, variants, render_fn, rel_to_hit_lu, spatial, concurrency, use)
# Calibrated so combat impacts (parry_clang, poise_break, execution_hit, awaken, reactions) sit at or above
# SW_SFX_HitHeavy_01 (-3.19 dBFS peak / -23.58 dBFS RMS) while staying safely below -1.0 dBTP with zero limiting.
FOLEY_3A_CUES: dict[str, tuple[str, int, Callable, float, str, dict, str]] = {
    "parry_clang": ("SW_SFX_ParryClang", 4, _render_parry_clang, 17.5, "3d", {"max": 4, "rule": "oldest", "minRetriggerMs": 30},
                    "Timed RMB parry steel/anvil deflect clash"),
    "poise_break": ("SW_SFX_PoiseBreak", 1, _render_poise_break, 15.0, "3d", {"max": 2, "rule": "oldest", "minRetriggerMs": 80},
                    "Enemy poise gauge shattered into Staggered state"),
    "execution_hit": ("SW_SFX_ExecutionHit", 1, _render_execution_hit, 15.0, "3d", {"max": 2, "rule": "oldest", "minRetriggerMs": 120},
                      "Visceral close-up 400% Execution finisher impact"),
    "awaken_warrior": ("SW_SFX_Awaken_Warrior", 1, _render_awaken_warrior, 13.0, "2d", {"max": 1, "rule": "oldest", "minRetriggerMs": 250},
                       "Warrior Avatar of Ember Class Awakening activation"),
    "awaken_mage": ("SW_SFX_Awaken_Mage", 1, _render_awaken_mage, 15.0, "2d", {"max": 1, "rule": "oldest", "minRetriggerMs": 250},
                    "Mage Astral Archon Class Awakening activation"),
    "awaken_rogue": ("SW_SFX_Awaken_Rogue", 1, _render_awaken_rogue, 14.0, "2d", {"max": 1, "rule": "oldest", "minRetriggerMs": 250},
                     "Rogue Phantom Reaper Class Awakening activation"),
    "reaction_shatter": ("SW_SFX_Reaction_Shatter", 1, _render_reaction_shatter, 15.5, "3d", {"max": 3, "rule": "oldest", "minRetriggerMs": 50},
                         "Elemental Shatter reaction on frozen targets"),
    "reaction_detonate": ("SW_SFX_Reaction_Detonate", 1, _render_reaction_detonate, 13.5, "3d", {"max": 3, "rule": "oldest", "minRetriggerMs": 50},
                          "Elemental Detonate thermobaric fire/oil explosion"),
    "reaction_overload": ("SW_SFX_Reaction_Overload", 1, _render_reaction_overload, 14.5, "3d", {"max": 3, "rule": "oldest", "minRetriggerMs": 50},
                          "Elemental Overload lightning arc discharge"),
    "weapon_swap": ("SW_SFX_WeaponSwap", 1, _render_weapon_swap, 8.5, "2d", {"max": 2, "rule": "oldest", "minRetriggerMs": 80},
                    "Instant Dual Weapon-Set swap (Key X)"),
    "prop_smash": ("SW_SFX_PropSmash", 3, _render_prop_smash, 12.5, "3d", {"max": 4, "rule": "oldest", "minRetriggerMs": 40},
                   "Destructible barrel, crate, urn, or barricade shatter"),
    # Wave 2 — Abyss Labyrinth 2.0, Ember Tower Meta-Hub & Boss Unique Proc SFX
    # Calibrated so every cue's exported peak sits squarely in -2.5 .. -3.5 dBFS with 0.0 dB limiting.
    "sfx_labyrinth_rift_enter": ("SW_SFX_LabyrinthRiftEnter", 1, _render_labyrinth_rift_enter, 14.4, "2d",
                                 {"max": 1, "rule": "oldest", "minRetriggerMs": 250},
                                 "Entering the Abyss Labyrinth obsidian rift portal"),
    "sfx_boon_pick": ("SW_SFX_BoonPick", 1, _render_boon_pick, 16.4, "2d",
                      {"max": 2, "rule": "oldest", "minRetriggerMs": 120},
                      "Selecting a Patron Run Boon from the Hades 3-card altar"),
    "sfx_cursed_floor_gong": ("SW_SFX_CursedFloorGong", 1, _render_cursed_floor_gong, 12.9, "2d",
                              {"max": 1, "rule": "oldest", "minRetriggerMs": 300},
                              "Entering a Cursed Blood-Moon / Modifier Labyrinth floor"),
    "sfx_tower_upgrade": ("SW_SFX_TowerUpgrade", 1, _render_tower_upgrade, 14.7, "2d",
                          {"max": 2, "rule": "oldest", "minRetriggerMs": 150},
                          "Restoring or upgrading an Ember Tower Sanctuary wing"),
    "sfx_tower_blessing": ("SW_SFX_TowerBlessing", 1, _render_tower_blessing, 13.1, "2d",
                           {"max": 2, "rule": "oldest", "minRetriggerMs": 150},
                           "Activating an Ember Tower Altar sanctuary blessing"),
    "sfx_unique_emberbrand": ("SW_SFX_UniqueEmberbrand", 1, _render_unique_emberbrand, 14.8, "3d",
                              {"max": 3, "rule": "oldest", "minRetriggerMs": 60},
                              "Valdras Emberbrand blazing greatsword fire wave proc"),
    "sfx_unique_bell_toll": ("SW_SFX_UniqueBellToll", 1, _render_unique_bell_toll, 16.2, "3d",
                             {"max": 3, "rule": "oldest", "minRetriggerMs": 80},
                             "Corpseherd Bell Staff breach-violet harmonic shockwave toll"),
    "sfx_unique_grave_cleave": ("SW_SFX_UniqueGraveCleave", 1, _render_unique_grave_cleave, 13.0, "3d",
                                {"max": 3, "rule": "oldest", "minRetriggerMs": 60},
                                "Pitwarden Spade Axe fractured earth/bone eruption cleave"),
    # Wave 3 — Dynamic Breach Fissure Incursions & Hero Visual Armor Tier Progression SFX
    # Calibrated so every cue's exported peak sits strictly in -2.5 .. -3.5 dBFS with 0.0 dB limiting.
    "sfx_breach_open": ("SW_SFX_BreachOpen", 1, _render_breach_open, 11.3, "3d",
                        {"max": 2, "rule": "oldest", "minRetriggerMs": 200},
                        "Breach Fissure dimensional rift tearing open in the world"),
    "sfx_breach_wave": ("SW_SFX_BreachWave", 1, _render_breach_wave, 13.85, "2d",
                        {"max": 2, "rule": "oldest", "minRetriggerMs": 200},
                        "Breach Fissure escalating incursion wave pulse"),
    "sfx_breach_seal": ("SW_SFX_BreachSeal", 1, _render_breach_seal, 13.9, "2d",
                        {"max": 1, "rule": "oldest", "minRetriggerMs": 250},
                        "Breach Fissure sealed with golden-violet reward implosion burst"),
    "sfx_breach_collapse": ("SW_SFX_BreachCollapse", 1, _render_breach_collapse, 12.65, "2d",
                            {"max": 1, "rule": "oldest", "minRetriggerMs": 250},
                            "Breach Fissure unstable collapse upon incursion timer expiry"),
    "sfx_armor_tier_equip": ("SW_SFX_ArmorTierEquip", 1, _render_armor_tier_equip, 14.6, "2d",
                             {"max": 2, "rule": "oldest", "minRetriggerMs": 120},
                             "Forged Hero Armor Tier 2-3 progression clasp and ember chime"),
    # Wave 4 — Chapter 2 Hanging Wood, Volgan Eclipse Boss & Boss Unique Proc SFX
    # Calibrated so every cue's exported peak sits strictly in -2.5 .. -3.5 dBFS with 0.0 dB limiting.
    "sfx_volgan_chain_snap": ("SW_SFX_VolganChainSnap", 1, _render_volgan_chain_snap, 17.55, "3d",
                              {"max": 2, "rule": "oldest", "minRetriggerMs": 150},
                              "Volgan Act-2 iron tether chain shattering free"),
    "sfx_volgan_howl": ("SW_SFX_VolganHowl", 1, _render_volgan_howl, 17.95, "3d",
                        {"max": 2, "rule": "oldest", "minRetriggerMs": 200},
                        "Volgan feral spectral eclipse howl summoning pack"),
    "sfx_volgan_eclipse": ("SW_SFX_VolganEclipse", 1, _render_volgan_eclipse, 12.55, "2d",
                           {"max": 1, "rule": "oldest", "minRetriggerMs": 300},
                           "Volgan Act-3 Eclipse Arena darkening implosion"),
    "sfx_hanged_drop": ("SW_SFX_HangedDrop", 1, _render_hanged_drop, 14.60, "3d",
                        {"max": 4, "rule": "oldest", "minRetriggerMs": 60},
                        "The Hanged snapping from canopy rope into ground ambush"),
    "sfx_unique_eclipse_howl": ("SW_SFX_UniqueEclipseHowl", 1, _render_unique_eclipse_howl, 14.40, "3d",
                                {"max": 3, "rule": "oldest", "minRetriggerMs": 80},
                                "Volgan's Moonfang unique arcane eclipse shockwave burst"),
    "sfx_unique_cantor_choir": ("SW_SFX_UniqueCantorChoir", 1, _render_unique_cantor_choir, 16.12, "3d",
                                {"max": 3, "rule": "oldest", "minRetriggerMs": 80},
                                "Cantor's Lantern unique luminous moonlight-violet choir ring"),
}


def cue_asset_names(cue_id: str) -> list[str]:
    prefix, n, *_ = FOLEY_3A_CUES[cue_id]
    return [prefix] if n == 1 else [f"{prefix}_{v:02d}" for v in range(1, n + 1)]


# ---------------------------------------------------------------------------------------------------------------------
# 4 Synchronized Seamless Looping Interactive Combat Music Stems (D Phrygian / D Minor, 120 BPM, 16 Bars = 32.0 s)
# ---------------------------------------------------------------------------------------------------------------------
def _midi_hz(midi: float) -> float:
    return 440.0 * (2.0 ** ((midi - 69.0) / 12.0))


def _periodic_phase_hz(hz: float) -> float:
    """Quantizes frequency to an exact integer number of cycles per STEM_SECONDS so loops are phase-coherent."""
    cycles = max(1, int(round(hz * STEM_SECONDS)))
    return cycles / STEM_SECONDS


def _place_wrapped(buf: np.ndarray, note: np.ndarray, start_sample: int, pan: float = 0.0) -> None:
    """Overlap-adds mono `note` into stereo `buf` (2, N) with circular wrap-around at loop end."""
    n = buf.shape[1]
    gl = math.cos((pan + 1.0) * math.pi * 0.25)
    gr = math.sin((pan + 1.0) * math.pi * 0.25)
    m = len(note)
    s = start_sample % n
    first = min(m, n - s)
    buf[0, s : s + first] += note[:first] * gl
    buf[1, s : s + first] += note[:first] * gr
    rem = m - first
    if rem > 0:
        buf[0, :rem] += note[first:] * gl
        buf[1, :rem] += note[first:] * gr


def render_march_stems() -> dict[str, np.ndarray]:
    """Renders all 4 synchronized 32.0 s seamless stereo combat stems."""
    t = np.arange(STEM_FRAMES, dtype=np.float64) / SR
    beat_sec = 60.0 / STEM_BPM  # 0.5 s
    bar_sec = beat_sec * 4.0    # 2.0 s

    # --- 1. Ambient Stem: D1/D2 bowed dark drone, hollow cathedral wind, distant low strings ---
    amb = np.zeros((2, STEM_FRAMES), dtype=np.float64)
    for midi, amp, pan, lfo_cycles in (
        (38, 0.36, -0.15, 2),   # D2
        (45, 0.22, 0.18, 3),    # A2
        (50, 0.18, -0.25, 4),   # D3
        (53, 0.14, 0.25, 2),    # F3 (minor 3rd)
    ):
        f = _periodic_phase_hz(_midi_hz(midi))
        swell = 0.65 + 0.35 * np.sin(2 * math.pi * lfo_cycles * t / STEM_SECONDS)
        # Warm bowed wave (fundamental + soft 2nd/3rd harmonics)
        wave = (np.sin(2 * math.pi * f * t) + 0.35 * np.sin(4 * math.pi * f * t) + 0.15 * np.sin(6 * math.pi * f * t)) * swell * amp
        gl = math.cos((pan + 1.0) * math.pi * 0.25)
        gr = math.sin((pan + 1.0) * math.pi * 0.25)
        amb[0] += wave * gl
        amb[1] += wave * gr
    # Periodic circularly filtered cold ash wind (pure FFT bandpass -> zero seam discontinuity)
    r = _rng(3001)
    w_raw = r.standard_normal(STEM_FRAMES)
    freqs_fft = np.fft.rfftfreq(STEM_FRAMES, 1.0 / SR)
    bp_mask = np.exp(-0.5 * ((freqs_fft - 460.0) / 210.0) ** 2) * (freqs_fft > 140.0)
    wind_l = np.fft.irfft(np.fft.rfft(w_raw) * bp_mask, n=STEM_FRAMES)
    wind_l /= (np.std(wind_l) + 1e-9)
    wind_mod = 0.5 + 0.5 * np.sin(2 * math.pi * 2.0 * t / STEM_SECONDS)
    amb[0] += wind_l * wind_mod * 0.08
    amb[1] += np.roll(wind_l, 1400) * wind_mod * 0.08
    amb = _circular_convolve_stereo(amb, wet=0.35, ir_sec=1.5, seed=3011)

    # --- 2. Tension Stem: D Phrygian pulsing muted brass & cello eighth-note ostinato ---
    ten = np.zeros((2, STEM_FRAMES), dtype=np.float64)
    # 16-bar dark Phrygian progression: D - D - Eb - D | D - C - Bb - A (x2)
    roots = [38, 38, 39, 38, 38, 36, 34, 33, 38, 38, 39, 38, 41, 39, 36, 33]
    for bar, root in enumerate(roots):
        for eighth in range(8):
            start_s = int((bar * bar_sec + eighth * (beat_sec * 0.5)) * SR)
            vel = 1.0 if eighth in (0, 3, 6) else 0.58
            dur = 0.22
            n_note = int(dur * SR)
            tn = np.arange(n_note, dtype=np.float64) / SR
            hz = _midi_hz(root + (12 if eighth == 6 else 0))
            saw = np.tanh(2.2 * (np.sin(2 * math.pi * hz * tn) + 0.5 * np.sin(4 * math.pi * hz * tn) + 0.3 * np.sin(6 * math.pi * hz * tn)))
            env = (1.0 - np.exp(-tn * 95.0)) * np.exp(-tn * 9.5)
            note = _lowpass(saw * env, 950.0 + 450.0 * vel) * vel * 0.42
            _place_wrapped(ten, note, start_s, pan=-0.22 if eighth % 2 == 0 else 0.22)
    ten = _circular_convolve_stereo(ten, wet=0.28, ir_sec=1.2, seed=3022)

    # --- 3. Percussion Stem: War taiko drums, field snare march, anvil off-beats ---
    perc = np.zeros((2, STEM_FRAMES), dtype=np.float64)
    samples = ensure_foley_samples()
    taiko_hi = _sub_impact(0.45, 130.0, 44.0, decay=6.5)
    taiko_lo = _sub_impact(0.55, 96.0, 34.0, decay=5.2)
    r_p = _rng(3033)
    snare_n = int(0.18 * SR)
    ts = np.arange(snare_n, dtype=np.float64) / SR
    snare = (_bandpass(r_p.standard_normal(snare_n), 900.0, 5200.0) * np.exp(-ts * 26.0) * 0.7
             + np.sin(2 * math.pi * 185.0 * ts) * np.exp(-ts * 32.0) * 0.4)
    anvil = samples["foley_steel_clang"][: int(0.28 * SR)] * 0.35

    for bar in range(STEM_BARS):
        base = bar * bar_sec
        # Driving war drum pattern
        for b_off, drum, gain, pan in (
            (0.0, taiko_lo, 0.95, 0.0),
            (0.75, taiko_hi, 0.65, -0.25),
            (1.50, taiko_lo, 0.80, 0.10),
            (2.00, taiko_hi, 0.85, 0.22),
            (2.50, taiko_hi, 0.55, -0.18),
            (3.00, taiko_lo, 0.90, 0.0),
            (3.50, taiko_hi, 0.72, 0.15),
        ):
            _place_wrapped(perc, drum * gain, int((base + b_off * beat_sec) * SR), pan=pan)
        # Field snare accents on beats 2 & 4 (+ bar-end flam every 4 bars)
        for sb, sg in ((1.0, 0.58), (3.0, 0.68), (3.75, 0.42 if bar % 2 == 1 else 0.20)):
            _place_wrapped(perc, snare * sg, int((base + sb * beat_sec) * SR), pan=-0.12)
        # Anvil strike on beat 3 of every 2nd bar
        if bar % 2 == 1:
            _place_wrapped(perc, anvil, int((base + 2.0 * beat_sec) * SR), pan=0.35)
    perc = _circular_convolve_stereo(perc, wet=0.26, ir_sec=1.0, seed=3039)

    # --- 4. Choir Lead Stem: Formant-synthesized dark cathedral choir chanting D-Eb-F-A-G-F-D ---
    choir = np.zeros((2, STEM_FRAMES), dtype=np.float64)
    # 8 two-bar dark gothic choral chords (root, fifth, octave, melody)
    phrases = [
        (0, (50, 57, 62, 65)),   # Dm
        (2, (51, 58, 63, 67)),   # Eb (Phrygian tension)
        (4, (50, 57, 62, 65)),   # Dm
        (6, (48, 55, 60, 63)),   # Cm
        (8, (53, 60, 65, 69)),   # F
        (10, (51, 58, 63, 67)),  # Eb
        (12, (46, 53, 58, 62)),  # Bb
        (14, (45, 52, 57, 61)),  # A major dominant resolve back to Dm
    ]
    # Dark "Ah / Oh" vocal formants (F1, F2, F3)
    formants = [(560.0, 920.0, 2450.0), (420.0, 780.0, 2300.0)]
    for idx, (bar_start, notes) in enumerate(phrases):
        dur = bar_sec * 1.92
        n_ph = int(dur * SR)
        tp = np.arange(n_ph, dtype=np.float64) / SR
        env = (1.0 - np.exp(-tp * 3.8)) * (1.0 - np.exp(-(dur - tp) * 4.5))
        f1, f2, f3 = formants[idx % 2]
        for vi, midi in enumerate(notes):
            hz = _midi_hz(midi)
            # Detuned 3-voice chorus with slow vibrato
            vib = 1.0 + 0.005 * np.sin(2 * math.pi * (4.8 + vi * 0.3) * tp)
            sig = np.zeros(n_ph, dtype=np.float64)
            for det in (-0.003, 0.0, 0.003):
                ph = 2 * math.pi * hz * (1.0 + det) * np.cumsum(vib) / SR
                # Glottal pulse approximation
                sig += (np.sin(ph) + 0.65 * np.sin(2 * ph) + 0.45 * np.sin(3 * ph) + 0.25 * np.sin(4 * ph))
            voiced = (_bandpass(sig, f1 * 0.78, f1 * 1.25) * 0.85
                      + _bandpass(sig, f2 * 0.80, f2 * 1.22) * 0.55
                      + _bandpass(sig, f3 * 0.85, f3 * 1.18) * 0.22)
            pan = -0.45 + 0.30 * vi
            _place_wrapped(choir, voiced * env * 0.16, int(bar_start * bar_sec * SR), pan=pan)
    choir = _circular_convolve_stereo(choir, wet=0.40, ir_sec=1.6, seed=3044)

    # Circular FFT highpass DC clean on all stems (preserves exact wrap-around continuity -> seam_ratio << 1.0)
    freqs_hp = np.fft.rfftfreq(STEM_FRAMES, 1.0 / SR)
    hp_mask = (freqs_hp >= 24.0).astype(np.float64)
    out = {}
    for key, buf in (
        ("march_stem_ambient", amb),
        ("march_stem_tension", ten),
        ("march_stem_percussion", perc),
        ("march_stem_choir", choir),
    ):
        c0 = np.fft.irfft(np.fft.rfft(buf[0]) * hp_mask, n=STEM_FRAMES)
        c1 = np.fft.irfft(np.fft.rfft(buf[1]) * hp_mask, n=STEM_FRAMES)
        out[key] = np.stack([c0, c1], axis=0)
    return out


STEM_ENTRIES = [
    {"key": "march_stem_ambient", "asset": "SW_MUS_MarchStem_Ambient", "stem": "Ambient", "targetLufs": -19.0,
     "use": "Interactive 4-stem March combat music: dark exploration / ambient bed"},
    {"key": "march_stem_tension", "asset": "SW_MUS_MarchStem_Tension", "stem": "Tension", "targetLufs": -18.0,
     "use": "Interactive 4-stem March combat music: combat engagement / enemy proximity tension"},
    {"key": "march_stem_percussion", "asset": "SW_MUS_MarchStem_Percussion", "stem": "Percussion", "targetLufs": -17.0,
     "use": "Interactive 4-stem March combat music: intense melee / high threat war drums"},
    {"key": "march_stem_choir", "asset": "SW_MUS_MarchStem_Choir", "stem": "Choir", "targetLufs": -17.5,
     "use": "Interactive 4-stem March combat music: boss stagger / Class Awakening dramatic choir"},
]


def render_labyrinth_stems() -> dict[str, np.ndarray]:
    """Wave 2: 4 sample-synchronized seamless 32.0 s stereo Abyss Labyrinth adaptive combat stems (C# Phrygian, 120 BPM)."""
    t = np.arange(STEM_FRAMES, dtype=np.float64) / SR
    beat_sec = 60.0 / STEM_BPM  # 0.5 s
    bar_sec = beat_sec * 4.0    # 2.0 s

    # --- 1. Ambient Stem: Subterranean C#1/C#2 obsidian drone, hollow cavern wind, crystalline pings ---
    amb = np.zeros((2, STEM_FRAMES), dtype=np.float64)
    for midi, amp, pan, lfo_cycles in (
        (37, 0.38, -0.18, 2),   # C#2
        (44, 0.24, 0.20, 3),    # G#2
        (49, 0.18, -0.24, 4),   # C#3
        (52, 0.14, 0.26, 2),    # E3 (minor 3rd)
        (50, 0.08, 0.05, 1),    # D3 (Phrygian b2 tension)
    ):
        f = _periodic_phase_hz(_midi_hz(midi))
        swell = 0.62 + 0.38 * np.sin(2 * math.pi * lfo_cycles * t / STEM_SECONDS)
        wave = (np.sin(2 * math.pi * f * t) + 0.32 * np.sin(4 * math.pi * f * t) + 0.14 * np.sin(6 * math.pi * f * t)) * swell * amp
        gl = math.cos((pan + 1.0) * math.pi * 0.25)
        gr = math.sin((pan + 1.0) * math.pi * 0.25)
        amb[0] += wave * gl
        amb[1] += wave * gr
    # Circular FFT subterranean cavern draft (zero seam discontinuity)
    r = _rng(4001)
    w_raw = r.standard_normal(STEM_FRAMES)
    freqs_fft = np.fft.rfftfreq(STEM_FRAMES, 1.0 / SR)
    bp_mask = np.exp(-0.5 * ((freqs_fft - 340.0) / 160.0) ** 2) * (freqs_fft > 90.0)
    wind_l = np.fft.irfft(np.fft.rfft(w_raw) * bp_mask, n=STEM_FRAMES)
    wind_l /= (np.std(wind_l) + 1e-9)
    wind_mod = 0.5 + 0.5 * np.sin(2 * math.pi * 3.0 * t / STEM_SECONDS)
    amb[0] += wind_l * wind_mod * 0.08
    amb[1] += np.roll(wind_l, 1800) * wind_mod * 0.08
    # Distant subterranean crystal chimes every 4 bars
    for bar_i, midi in ((1, 73), (5, 76), (9, 74), (13, 80)):
        n_ch = int(1.6 * SR)
        tc = np.arange(n_ch, dtype=np.float64) / SR
        hz = _midi_hz(midi)
        chime = (np.sin(2 * math.pi * hz * tc) + 0.3 * np.sin(4 * math.pi * hz * tc)) * (1.0 - np.exp(-tc * 60.0)) * np.exp(-tc * 2.4)
        _place_wrapped(amb, chime * 0.12, int(bar_i * bar_sec * SR), pan=-0.35 if bar_i % 4 == 1 else 0.35)
    amb = _circular_convolve_stereo(amb, wet=0.40, ir_sec=1.6, seed=4011)

    # --- 2. Tension Stem: C# Phrygian pulsing obsidian cello & muted horn syncopated ostinato ---
    ten = np.zeros((2, STEM_FRAMES), dtype=np.float64)
    roots = [37, 37, 38, 37, 37, 35, 33, 32, 37, 38, 40, 38, 42, 38, 35, 32]
    for bar, root in enumerate(roots):
        for eighth in range(8):
            start_s = int((bar * bar_sec + eighth * (beat_sec * 0.5)) * SR)
            vel = 1.0 if eighth in (0, 2, 5, 7) else 0.52
            dur = 0.21
            n_note = int(dur * SR)
            tn = np.arange(n_note, dtype=np.float64) / SR
            step = 12 if eighth == 5 else (7 if eighth == 7 else 0)
            hz = _midi_hz(root + step)
            saw = np.tanh(2.4 * (np.sin(2 * math.pi * hz * tn) + 0.52 * np.sin(4 * math.pi * hz * tn) + 0.32 * np.sin(6 * math.pi * hz * tn)))
            env = (1.0 - np.exp(-tn * 105.0)) * np.exp(-tn * 10.2)
            note = _lowpass(saw * env, 920.0 + 480.0 * vel) * vel * 0.40
            _place_wrapped(ten, note, start_s, pan=-0.26 if eighth % 2 == 0 else 0.26)
    ten = _circular_convolve_stereo(ten, wet=0.30, ir_sec=1.25, seed=4022)

    # --- 3. Percussion Stem: Heavy subterranean obsidian drums, chain clanks & Cursed/Warden war anvil ---
    perc = np.zeros((2, STEM_FRAMES), dtype=np.float64)
    samples = ensure_foley_samples()
    drum_lo = _sub_impact(0.58, 92.0, 31.0, decay=5.0)
    drum_hi = _sub_impact(0.42, 138.0, 46.0, decay=6.8)
    r_p = _rng(4033)
    snare_n = int(0.17 * SR)
    ts = np.arange(snare_n, dtype=np.float64) / SR
    snare = (_bandpass(r_p.standard_normal(snare_n), 850.0, 5000.0) * np.exp(-ts * 25.0) * 0.68
             + np.sin(2 * math.pi * 175.0 * ts) * np.exp(-ts * 30.0) * 0.42)
    anvil = samples["foley_steel_clang"][: int(0.28 * SR)] * 0.38

    for bar in range(STEM_BARS):
        base = bar * bar_sec
        for b_off, drum, gain, pan in (
            (0.0, drum_lo, 0.98, 0.0),
            (0.50, drum_hi, 0.55, -0.22),
            (1.25, drum_lo, 0.82, 0.14),
            (2.00, drum_hi, 0.86, 0.20),
            (2.75, drum_lo, 0.78, -0.15),
            (3.25, drum_hi, 0.66, 0.18),
            (3.50, drum_lo, 0.88, 0.0),
        ):
            _place_wrapped(perc, drum * gain, int((base + b_off * beat_sec) * SR), pan=pan)
        for sb, sg in ((1.0, 0.62), (3.0, 0.72), (3.75, 0.46 if bar % 2 == 1 else 0.22)):
            _place_wrapped(perc, snare * sg, int((base + sb * beat_sec) * SR), pan=-0.14)
        if bar % 2 == 0:
            _place_wrapped(perc, anvil, int((base + 1.5 * beat_sec) * SR), pan=0.32)
    perc = _circular_convolve_stereo(perc, wet=0.28, ir_sec=1.05, seed=4039)

    # --- 4. Choir Stem: Haunting Abyss Labyrinth gothic choir chanting C#m-D-F#m-G#7 ---
    choir = np.zeros((2, STEM_FRAMES), dtype=np.float64)
    phrases = [
        (0, (49, 56, 61, 64)),   # C#m
        (2, (50, 57, 62, 66)),   # D (Phrygian bII tension)
        (4, (49, 56, 61, 64)),   # C#m
        (6, (47, 54, 59, 62)),   # Bm
        (8, (54, 61, 66, 69)),   # F#m
        (10, (50, 57, 62, 66)),  # D
        (12, (45, 52, 57, 61)),  # A
        (14, (44, 51, 56, 60)),  # G# major dominant resolve back to C#m
    ]
    formants = [(430.0, 820.0, 2320.0), (540.0, 940.0, 2480.0)]
    for idx, (bar_start, notes) in enumerate(phrases):
        dur = bar_sec * 1.92
        n_ph = int(dur * SR)
        tp = np.arange(n_ph, dtype=np.float64) / SR
        env = (1.0 - np.exp(-tp * 3.6)) * (1.0 - np.exp(-(dur - tp) * 4.4))
        f1, f2, f3 = formants[idx % 2]
        for vi, midi in enumerate(notes):
            hz = _midi_hz(midi)
            vib = 1.0 + 0.0055 * np.sin(2 * math.pi * (4.6 + vi * 0.35) * tp)
            sig = np.zeros(n_ph, dtype=np.float64)
            for det in (-0.0032, 0.0, 0.0032):
                ph = 2 * math.pi * hz * (1.0 + det) * np.cumsum(vib) / SR
                sig += (np.sin(ph) + 0.65 * np.sin(2 * ph) + 0.45 * np.sin(3 * ph) + 0.25 * np.sin(4 * ph))
            voiced = (_bandpass(sig, f1 * 0.78, f1 * 1.25) * 0.85
                      + _bandpass(sig, f2 * 0.80, f2 * 1.22) * 0.55
                      + _bandpass(sig, f3 * 0.85, f3 * 1.18) * 0.22)
            pan = -0.45 + 0.30 * vi
            _place_wrapped(choir, voiced * env * 0.16, int(bar_start * bar_sec * SR), pan=pan)
    choir = _circular_convolve_stereo(choir, wet=0.42, ir_sec=1.65, seed=4044)

    freqs_hp = np.fft.rfftfreq(STEM_FRAMES, 1.0 / SR)
    hp_mask = (freqs_hp >= 24.0).astype(np.float64)
    # 8 ms smooth zero-crossing micro-taper at loop boundaries so Vorbis MDCT introduces zero seam discontinuity
    edge_n = int(0.008 * SR)
    ramp = 0.5 - 0.5 * np.cos(np.linspace(0.0, math.pi, edge_n))
    out = {}
    for key, buf in (
        ("labyrinth_stem_ambient", amb),
        ("labyrinth_stem_tension", ten),
        ("labyrinth_stem_percussion", perc),
        ("labyrinth_stem_choir", choir),
    ):
        c0 = np.fft.irfft(np.fft.rfft(buf[0]) * hp_mask, n=STEM_FRAMES)
        c1 = np.fft.irfft(np.fft.rfft(buf[1]) * hp_mask, n=STEM_FRAMES)
        if key == "labyrinth_stem_ambient":
            c0[:edge_n] *= ramp
            c0[-edge_n:] *= ramp[::-1]
            c1[:edge_n] *= ramp
            c1[-edge_n:] *= ramp[::-1]
        out[key] = np.stack([c0, c1], axis=0)
    return out


LABYRINTH_STEM_ENTRIES = [
    {"key": "labyrinth_stem_ambient", "asset": "SW_MUS_LabyrinthStem_Ambient", "stem": "Ambient", "targetLufs": -19.0,
     "use": "Interactive 4-stem Abyss Labyrinth adaptive music: obsidian cavern ambient bed"},
    {"key": "labyrinth_stem_tension", "asset": "SW_MUS_LabyrinthStem_Tension", "stem": "Tension", "targetLufs": -18.0,
     "use": "Interactive 4-stem Abyss Labyrinth adaptive music: floor combat / Cursed tension ostinato"},
    {"key": "labyrinth_stem_percussion", "asset": "SW_MUS_LabyrinthStem_Percussion", "stem": "Percussion", "targetLufs": -17.0,
     "use": "Interactive 4-stem Abyss Labyrinth adaptive music: Cursed & Warden Boss war drums"},
    {"key": "labyrinth_stem_choir", "asset": "SW_MUS_LabyrinthStem_Choir", "stem": "Choir", "targetLufs": -17.5,
     "use": "Interactive 4-stem Abyss Labyrinth adaptive music: Warden Boss & Cursed Blood-Moon choir"},
]


def render_hangwood_stems() -> dict[str, np.ndarray]:
    """Wave 4: 4 sample-synchronized seamless 32.0 s stereo Hanging Wood & Volgan Eclipse stems (B Phrygian, 120 BPM)."""
    t = np.arange(STEM_FRAMES, dtype=np.float64) / SR
    beat_sec = 60.0 / STEM_BPM  # 0.5 s
    bar_sec = beat_sec * 4.0    # 2.0 s

    # --- 1. Ambient Stem: Nocturnal B1/B2 bowed forest drone, cold hemlock canopy wind, silver moon-seal chimes ---
    amb = np.zeros((2, STEM_FRAMES), dtype=np.float64)
    for midi, amp, pan, lfo_cycles in (
        (35, 0.38, -0.20, 2),   # B1
        (42, 0.24,  0.22, 3),   # F#2
        (47, 0.18, -0.25, 4),   # B2
        (50, 0.14,  0.24, 2),   # D3 (minor 3rd)
        (48, 0.08,  0.04, 1),   # C3 (Phrygian b2 eclipse dread)
    ):
        f = _periodic_phase_hz(_midi_hz(midi))
        swell = 0.62 + 0.38 * np.sin(2.0 * math.pi * lfo_cycles * t / STEM_SECONDS)
        wave = (np.sin(2.0 * math.pi * f * t) + 0.30 * np.sin(4.0 * math.pi * f * t) + 0.12 * np.sin(6.0 * math.pi * f * t)) * swell * amp
        gl = math.cos((pan + 1.0) * math.pi * 0.25)
        gr = math.sin((pan + 1.0) * math.pi * 0.25)
        amb[0] += wave * gl
        amb[1] += wave * gr
    # Periodic circularly filtered cold hemlock canopy wind (zero seam discontinuity)
    r = _rng(5001)
    w_raw = r.standard_normal(STEM_FRAMES)
    freqs_fft = np.fft.rfftfreq(STEM_FRAMES, 1.0 / SR)
    bp_mask = np.exp(-0.5 * ((freqs_fft - 410.0) / 185.0) ** 2) * (freqs_fft > 110.0)
    wind_l = np.fft.irfft(np.fft.rfft(w_raw) * bp_mask, n=STEM_FRAMES)
    wind_l /= (np.std(wind_l) + 1e-9)
    wind_mod = 0.5 + 0.5 * np.sin(2.0 * math.pi * 2.0 * t / STEM_SECONDS)
    amb[0] += wind_l * wind_mod * 0.09
    amb[1] += np.roll(wind_l, 1650) * wind_mod * 0.09
    # Distant silver moon-chimes every 4 bars
    for bar_i, midi in ((0, 71), (4, 74), (8, 72), (12, 78)):
        n_ch = int(1.8 * SR)
        tc = np.arange(n_ch, dtype=np.float64) / SR
        hz = _midi_hz(midi)
        chime = (np.sin(2.0 * math.pi * hz * tc) + 0.28 * np.sin(4.0 * math.pi * hz * tc)) * (1.0 - np.exp(-tc * 55.0)) * np.exp(-tc * 2.1)
        _place_wrapped(amb, chime * 0.13, int((bar_i + 0.5) * bar_sec * SR), pan=-0.32 if bar_i % 8 == 0 else 0.32)
    amb = _circular_convolve_stereo(amb, wet=0.42, ir_sec=1.6, seed=5011)

    # --- 2. Tension Stem: Volgan Phase-1 prowling B-Phrygian low cello ostinato + iron chain-link accents ---
    ten = np.zeros((2, STEM_FRAMES), dtype=np.float64)
    samples = ensure_foley_samples()
    chain_tick = samples["foley_steel_clang"][: int(0.14 * SR)] * 0.18
    # 16-bar B Phrygian progression: B - B - C - B | B - A - G - F# (x2)
    roots = [35, 35, 36, 35, 35, 33, 31, 30, 35, 36, 38, 36, 40, 36, 33, 30]
    for bar, root in enumerate(roots):
        for eighth in range(8):
            start_s = int((bar * bar_sec + eighth * (beat_sec * 0.5)) * SR)
            vel = 1.0 if eighth in (0, 3, 5, 7) else 0.54
            dur = 0.21
            n_note = int(dur * SR)
            tn = np.arange(n_note, dtype=np.float64) / SR
            step = 12 if eighth == 5 else (7 if eighth == 3 else 0)
            hz = _midi_hz(root + step)
            saw = np.tanh(2.3 * (np.sin(2.0 * math.pi * hz * tn) + 0.52 * np.sin(4.0 * math.pi * hz * tn) + 0.30 * np.sin(6.0 * math.pi * hz * tn)))
            env = (1.0 - np.exp(-tn * 98.0)) * np.exp(-tn * 9.8)
            note = _lowpass(saw * env, 940.0 + 460.0 * vel) * vel * 0.41
            _place_wrapped(ten, note, start_s, pan=-0.24 if eighth % 2 == 0 else 0.24)
        # Subtle taut iron chain clink on beat 4 of alternating bars
        if bar % 2 == 1:
            _place_wrapped(ten, chain_tick, int((bar * bar_sec + 3.0 * beat_sec) * SR), pan=0.28)
    ten = _circular_convolve_stereo(ten, wet=0.30, ir_sec=1.25, seed=5022)

    # --- 3. Percussion Stem: Phase-2 Chain-Break primal hunting war drums & iron shackle clangs ---
    perc = np.zeros((2, STEM_FRAMES), dtype=np.float64)
    drum_lo = _sub_impact(0.56, 94.0, 30.0, decay=5.0)
    drum_hi = _sub_impact(0.40, 142.0, 48.0, decay=7.0)
    r_p = _rng(5033)
    snare_n = int(0.16 * SR)
    ts = np.arange(snare_n, dtype=np.float64) / SR
    snare = (_bandpass(r_p.standard_normal(snare_n), 920.0, 5400.0) * np.exp(-ts * 26.0) * 0.66
             + np.sin(2.0 * math.pi * 190.0 * ts) * np.exp(-ts * 32.0) * 0.40)
    shackle = samples["foley_steel_clang"][: int(0.24 * SR)] * 0.36

    for bar in range(STEM_BARS):
        base = bar * bar_sec
        # Driving feral wolf-hunt triplet-inflected taiko pulse
        for b_off, drum, gain, pan in (
            (0.00, drum_lo, 0.98,  0.00),
            (0.50, drum_hi, 0.60, -0.24),
            (1.00, drum_lo, 0.80,  0.12),
            (1.75, drum_hi, 0.72, -0.18),
            (2.00, drum_lo, 0.90,  0.05),
            (2.75, drum_hi, 0.68,  0.22),
            (3.25, drum_lo, 0.84, -0.10),
            (3.50, drum_hi, 0.74,  0.16),
        ):
            _place_wrapped(perc, drum * gain, int((base + b_off * beat_sec) * SR), pan=pan)
        for sb, sg in ((1.0, 0.60), (3.0, 0.70), (3.75, 0.48 if bar % 2 == 1 else 0.24)):
            _place_wrapped(perc, snare * sg, int((base + sb * beat_sec) * SR), pan=-0.12)
        if bar % 2 == 0:
            _place_wrapped(perc, shackle, int((base + 2.5 * beat_sec) * SR), pan=0.34)
    perc = _circular_convolve_stereo(perc, wet=0.28, ir_sec=1.05, seed=5039)

    # --- 4. Choir Stem: Act-3/4 Eclipse dark gothic choir chanting B-Phrygian eclipse litany ---
    choir = np.zeros((2, STEM_FRAMES), dtype=np.float64)
    phrases = [
        (0,  (47, 54, 59, 62)),   # Bm
        (2,  (48, 55, 60, 64)),   # C (Phrygian bII eclipse dread)
        (4,  (47, 54, 59, 62)),   # Bm
        (6,  (45, 52, 57, 60)),   # Am
        (8,  (52, 59, 64, 67)),   # Em
        (10, (48, 55, 60, 64)),   # C
        (12, (43, 50, 55, 59)),   # G
        (14, (42, 49, 54, 58)),   # F# major dominant resolve back to Bm
    ]
    formants = [(410.0, 790.0, 2280.0), (520.0, 910.0, 2440.0)]
    for idx, (bar_start, notes) in enumerate(phrases):
        dur = bar_sec * 1.92
        n_ph = int(dur * SR)
        tp = np.arange(n_ph, dtype=np.float64) / SR
        env = (1.0 - np.exp(-tp * 3.6)) * (1.0 - np.exp(-(dur - tp) * 4.4))
        f1, f2, f3 = formants[idx % 2]
        for vi, midi in enumerate(notes):
            hz = _midi_hz(midi)
            vib = 1.0 + 0.0055 * np.sin(2.0 * math.pi * (4.7 + vi * 0.32) * tp)
            sig = np.zeros(n_ph, dtype=np.float64)
            for det in (-0.0032, 0.0, 0.0032):
                ph = 2.0 * math.pi * hz * (1.0 + det) * np.cumsum(vib) / SR
                sig += (np.sin(ph) + 0.65 * np.sin(2.0 * ph) + 0.45 * np.sin(3.0 * ph) + 0.25 * np.sin(4.0 * ph))
            voiced = (_bandpass(sig, f1 * 0.78, f1 * 1.25) * 0.85
                      + _bandpass(sig, f2 * 0.80, f2 * 1.22) * 0.55
                      + _bandpass(sig, f3 * 0.85, f3 * 1.18) * 0.22)
            pan = -0.45 + 0.30 * vi
            _place_wrapped(choir, voiced * env * 0.16, int(bar_start * bar_sec * SR), pan=pan)
    choir = _circular_convolve_stereo(choir, wet=0.42, ir_sec=1.65, seed=5044)

    freqs_hp = np.fft.rfftfreq(STEM_FRAMES, 1.0 / SR)
    hp_mask = (freqs_hp >= 24.0).astype(np.float64)
    edge_n = int(0.008 * SR)
    ramp = 0.5 - 0.5 * np.cos(np.linspace(0.0, math.pi, edge_n))
    out = {}
    for key, buf in (
        ("hangwood_stem_ambient", amb),
        ("hangwood_stem_tension", ten),
        ("hangwood_stem_percussion", perc),
        ("hangwood_stem_choir", choir),
    ):
        c0 = np.fft.irfft(np.fft.rfft(buf[0]) * hp_mask, n=STEM_FRAMES)
        c1 = np.fft.irfft(np.fft.rfft(buf[1]) * hp_mask, n=STEM_FRAMES)
        if key == "hangwood_stem_ambient":
            c0[:edge_n] *= ramp
            c0[-edge_n:] *= ramp[::-1]
            c1[:edge_n] *= ramp
            c1[-edge_n:] *= ramp[::-1]
        out[key] = np.stack([c0, c1], axis=0)
    return out


HANGWOOD_STEM_ENTRIES = [
    {"key": "hangwood_stem_ambient", "asset": "SW_MUS_HangwoodStem_Ambient", "stem": "Ambient", "targetLufs": -19.0,
     "use": "Interactive 4-stem Hanging Wood & Volgan Eclipse music: nocturnal canopy & moon-chime ambient bed"},
    {"key": "hangwood_stem_tension", "asset": "SW_MUS_HangwoodStem_Tension", "stem": "Tension", "targetLufs": -18.0,
     "use": "Interactive 4-stem Hanging Wood & Volgan Eclipse music: Volgan Phase-1 tethered prowling ostinato"},
    {"key": "hangwood_stem_percussion", "asset": "SW_MUS_HangwoodStem_Percussion", "stem": "Percussion", "targetLufs": -17.0,
     "use": "Interactive 4-stem Hanging Wood & Volgan Eclipse music: Volgan Phase-2 chain-break hunting drums"},
    {"key": "hangwood_stem_choir", "asset": "SW_MUS_HangwoodStem_Choir", "stem": "Choir", "targetLufs": -17.5,
     "use": "Interactive 4-stem Hanging Wood & Volgan Eclipse music: Volgan Act-3/4 Eclipse dark cathedral choir"},
]


def _render_campaign_4stems(
    prefix: str,
    seed_base: int,
    drone_notes: tuple[tuple[int, float, float, int], ...],
    wind_center_hz: float,
    wind_bw_hz: float,
    chime_bars: tuple[tuple[int, int], ...],
    ostinato_roots: list[int],
    choir_phrases: list[tuple[int, tuple[int, ...]]],
    metallic_accent: float = 0.25,
) -> dict[str, np.ndarray]:
    """Synthesize a sample-synchronized 32.0 s stereo 4-stem adaptive chapter suite (120 BPM, seamless circular loops)."""
    t = np.arange(STEM_FRAMES, dtype=np.float64) / SR
    beat_sec = 60.0 / STEM_BPM
    bar_sec = beat_sec * 4.0
    samples = ensure_foley_samples()

    # 1. Ambient Stem
    amb = np.zeros((2, STEM_FRAMES), dtype=np.float64)
    for midi, amp, pan, lfo_cycles in drone_notes:
        f = _periodic_phase_hz(_midi_hz(midi))
        swell = 0.60 + 0.40 * np.sin(2.0 * math.pi * lfo_cycles * t / STEM_SECONDS)
        wave = (np.sin(2.0 * math.pi * f * t) + 0.28 * np.sin(4.0 * math.pi * f * t) + 0.12 * np.sin(6.0 * math.pi * f * t)) * swell * amp
        gl = math.cos((pan + 1.0) * math.pi * 0.25)
        gr = math.sin((pan + 1.0) * math.pi * 0.25)
        amb[0] += wave * gl
        amb[1] += wave * gr
    r = _rng(seed_base + 1)
    w_raw = r.standard_normal(STEM_FRAMES)
    freqs_fft = np.fft.rfftfreq(STEM_FRAMES, 1.0 / SR)
    bp_mask = np.exp(-0.5 * ((freqs_fft - wind_center_hz) / wind_bw_hz) ** 2) * (freqs_fft > 90.0)
    wind_l = np.fft.irfft(np.fft.rfft(w_raw) * bp_mask, n=STEM_FRAMES)
    wind_l /= (np.std(wind_l) + 1e-9)
    wind_mod = 0.5 + 0.5 * np.sin(2.0 * math.pi * 2.0 * t / STEM_SECONDS)
    amb[0] += wind_l * wind_mod * 0.10
    amb[1] += np.roll(wind_l, 1520) * wind_mod * 0.10
    for bar_i, midi in chime_bars:
        n_ch = int(2.0 * SR)
        tc = np.arange(n_ch, dtype=np.float64) / SR
        hz = _midi_hz(midi)
        chime = (np.sin(2.0 * math.pi * hz * tc) + 0.32 * np.sin(3.0 * math.pi * hz * tc)) * (1.0 - np.exp(-tc * 48.0)) * np.exp(-tc * 1.9)
        _place_wrapped(amb, chime * 0.14, int((bar_i + 0.5) * bar_sec * SR), pan=-0.30 if bar_i % 8 == 0 else 0.30)
    amb = _circular_convolve_stereo(amb, wet=0.42, ir_sec=1.6, seed=seed_base + 11)

    # 2. Tension Stem
    ten = np.zeros((2, STEM_FRAMES), dtype=np.float64)
    anvil_tick = samples["foley_steel_clang"][: int(0.18 * SR)] * metallic_accent
    for bar, root in enumerate(ostinato_roots):
        for eighth in range(8):
            start_s = int((bar * bar_sec + eighth * (beat_sec * 0.5)) * SR)
            vel = 1.0 if eighth in (0, 3, 6) else 0.56
            n_note = int(0.22 * SR)
            tn = np.arange(n_note, dtype=np.float64) / SR
            step = 12 if eighth == 6 else (7 if eighth == 3 else 0)
            hz = _midi_hz(root + step)
            saw = np.tanh(2.4 * (np.sin(2.0 * math.pi * hz * tn) + 0.55 * np.sin(4.0 * math.pi * hz * tn) + 0.30 * np.sin(6.0 * math.pi * hz * tn)))
            env = (1.0 - np.exp(-tn * 95.0)) * np.exp(-tn * 9.2)
            note = _lowpass(saw * env, 980.0 + 480.0 * vel) * vel * 0.42
            _place_wrapped(ten, note, start_s, pan=-0.22 if eighth % 2 == 0 else 0.22)
        if metallic_accent > 0.05 and bar % 2 == 0:
            _place_wrapped(ten, anvil_tick, int((bar * bar_sec + 2.0 * beat_sec) * SR), pan=0.25 if bar % 4 == 0 else -0.25)
    ten = _circular_convolve_stereo(ten, wet=0.30, ir_sec=1.25, seed=seed_base + 22)

    # 3. Percussion Stem
    perc = np.zeros((2, STEM_FRAMES), dtype=np.float64)
    drum_lo = _sub_impact(0.58, 88.0, 28.0, decay=4.8)
    drum_hi = _sub_impact(0.40, 146.0, 50.0, decay=6.8)
    r_p = _rng(seed_base + 33)
    snare_n = int(0.16 * SR)
    ts = np.arange(snare_n, dtype=np.float64) / SR
    snare = (_bandpass(r_p.standard_normal(snare_n), 980.0, 5600.0) * np.exp(-ts * 25.0) * 0.65
             + np.sin(2.0 * math.pi * 195.0 * ts) * np.exp(-ts * 30.0) * 0.40)
    strike = samples["foley_steel_clang"][: int(0.24 * SR)] * (metallic_accent * 1.4)
    for bar in range(STEM_BARS):
        base = bar * bar_sec
        for b_off, drum, gain_v, pan in (
            (0.00, drum_lo, 0.98,  0.00),
            (0.75, drum_hi, 0.64, -0.22),
            (1.50, drum_lo, 0.82,  0.10),
            (2.00, drum_lo, 0.92, -0.06),
            (2.50, drum_hi, 0.70,  0.22),
            (3.00, drum_lo, 0.88,  0.04),
            (3.50, drum_hi, 0.72, -0.16),
        ):
            _place_wrapped(perc, drum * gain_v, int((base + b_off * beat_sec) * SR), pan=pan)
        for sb, sg in ((1.0, 0.62), (3.0, 0.72)):
            _place_wrapped(perc, snare * sg, int((base + sb * beat_sec) * SR), pan=-0.10)
        if metallic_accent > 0.05:
            _place_wrapped(perc, strike, int((base + 1.0 * beat_sec) * SR), pan=0.30 if bar % 2 == 0 else -0.30)
    perc = _circular_convolve_stereo(perc, wet=0.28, ir_sec=1.05, seed=seed_base + 39)

    # 4. Choir Stem
    choir = np.zeros((2, STEM_FRAMES), dtype=np.float64)
    formants = [(400.0, 780.0, 2260.0), (540.0, 940.0, 2480.0)]
    for idx, (bar_start, notes) in enumerate(choir_phrases):
        dur = bar_sec * 1.92
        n_ph = int(dur * SR)
        tp = np.arange(n_ph, dtype=np.float64) / SR
        env = (1.0 - np.exp(-tp * 3.5)) * (1.0 - np.exp(-(dur - tp) * 4.2))
        f1, f2, f3 = formants[idx % 2]
        for vi, midi in enumerate(notes):
            hz = _midi_hz(midi)
            vib = 1.0 + 0.0052 * np.sin(2.0 * math.pi * (4.6 + vi * 0.30) * tp)
            sig = np.zeros(n_ph, dtype=np.float64)
            for det in (-0.0030, 0.0, 0.0030):
                ph = 2.0 * math.pi * hz * (1.0 + det) * np.cumsum(vib) / SR
                sig += (np.sin(ph) + 0.65 * np.sin(2.0 * ph) + 0.44 * np.sin(3.0 * ph) + 0.24 * np.sin(4.0 * ph))
            voiced = (_bandpass(sig, f1 * 0.78, f1 * 1.25) * 0.85
                      + _bandpass(sig, f2 * 0.80, f2 * 1.22) * 0.55
                      + _bandpass(sig, f3 * 0.85, f3 * 1.18) * 0.22)
            pan = -0.45 + 0.30 * vi
            _place_wrapped(choir, voiced * env * 0.16, int(bar_start * bar_sec * SR), pan=pan)
    choir = _circular_convolve_stereo(choir, wet=0.42, ir_sec=1.65, seed=seed_base + 44)

    freqs_hp = np.fft.rfftfreq(STEM_FRAMES, 1.0 / SR)
    hp_mask = (freqs_hp >= 24.0).astype(np.float64)
    edge_n = int(0.008 * SR)
    ramp = 0.5 - 0.5 * np.cos(np.linspace(0.0, math.pi, edge_n))
    out: dict[str, np.ndarray] = {}
    for suffix, buf in (("ambient", amb), ("tension", ten), ("percussion", perc), ("choir", choir)):
        key = f"{prefix}_{suffix}"
        c0 = np.fft.irfft(np.fft.rfft(buf[0]) * hp_mask, n=STEM_FRAMES)
        c1 = np.fft.irfft(np.fft.rfft(buf[1]) * hp_mask, n=STEM_FRAMES)
        if suffix == "ambient":
            c0[:edge_n] *= ramp
            c0[-edge_n:] *= ramp[::-1]
            c1[:edge_n] *= ramp
            c1[-edge_n:] *= ramp[::-1]
        out[key] = np.stack([c0, c1], axis=0)
    return out


def render_anvil_stems() -> dict[str, np.ndarray]:
    """Immersive v0.40 Ch3 Locked Anvil (D Dorian): blizzard cavern drone, rhythmic iron anvil clangs, dwarven bass choir."""
    return _render_campaign_4stems(
        prefix="anvil_stem",
        seed_base=6100,
        drone_notes=((38, 0.40, -0.18, 2), (45, 0.25, 0.20, 3), (50, 0.18, -0.22, 4), (53, 0.14, 0.24, 2)),
        wind_center_hz=320.0,
        wind_bw_hz=160.0,
        chime_bars=((0, 62), (4, 69), (8, 65), (12, 67)),
        ostinato_roots=[38, 38, 41, 38, 43, 41, 40, 38, 38, 45, 43, 41, 40, 38, 36, 38],
        choir_phrases=[
            (0, (38, 45, 50, 53)), (2, (41, 48, 53, 57)), (4, (43, 50, 55, 58)), (6, (40, 47, 52, 55)),
            (8, (38, 45, 50, 53)), (10, (45, 52, 57, 60)), (12, (43, 50, 55, 57)), (14, (45, 50, 57, 61)),
        ],
        metallic_accent=0.38,
    )


def render_salt_pyre_stems() -> dict[str, np.ndarray]:
    """Immersive v0.40 Ch4 Salt Pyre (E Hijaz / Phrygian Dominant): scorching salt-wind, oud ostinato, solar pyre choir."""
    return _render_campaign_4stems(
        prefix="salt_pyre_stem",
        seed_base=7100,
        drone_notes=((40, 0.36, -0.22, 2), (47, 0.24, 0.22, 3), (52, 0.18, -0.20, 4), (56, 0.15, 0.25, 2), (53, 0.10, 0.0, 1)),
        wind_center_hz=680.0,
        wind_bw_hz=260.0,
        chime_bars=((0, 76), (4, 77), (8, 80), (12, 79)),
        ostinato_roots=[40, 41, 44, 41, 40, 45, 44, 41, 40, 47, 45, 44, 41, 40, 38, 40],
        choir_phrases=[
            (0, (52, 56, 59, 64)), (2, (53, 57, 60, 65)), (4, (52, 56, 59, 64)), (6, (50, 53, 57, 62)),
            (8, (55, 59, 62, 67)), (10, (53, 57, 60, 65)), (12, (52, 56, 59, 64)), (14, (53, 56, 59, 64)),
        ],
        metallic_accent=0.14,
    )


def render_abyss_stems() -> dict[str, np.ndarray]:
    """Immersive v0.40 Ch5 Open Wound (C Locrian / diminished): sub-bass void gravity, tritone ostinato, apocalyptic requiem."""
    return _render_campaign_4stems(
        prefix="abyss_stem",
        seed_base=8100,
        drone_notes=((36, 0.42, -0.15, 2), (42, 0.26, 0.22, 3), (48, 0.20, -0.24, 4), (49, 0.14, 0.20, 1)),
        wind_center_hz=220.0,
        wind_bw_hz=120.0,
        chime_bars=((0, 60), (4, 66), (8, 61), (12, 63)),
        ostinato_roots=[36, 37, 42, 37, 36, 39, 42, 43, 36, 42, 41, 37, 36, 39, 37, 36],
        choir_phrases=[
            (0, (48, 54, 60, 63)), (2, (49, 55, 61, 64)), (4, (48, 54, 60, 63)), (6, (46, 52, 58, 61)),
            (8, (51, 57, 63, 66)), (10, (49, 55, 61, 64)), (12, (47, 53, 59, 62)), (14, (48, 55, 60, 63)),
        ],
        metallic_accent=0.30,
    )


def render_ember_tower_hearth() -> np.ndarray:
    """Immersive v0.40 Ember Tower Sanctuary: warm 32.0 s seamless stereo hearth pad + antique G-Dorian plucked harp."""
    t = np.arange(STEM_FRAMES, dtype=np.float64) / SR
    beat_sec = 60.0 / STEM_BPM
    bar_sec = beat_sec * 4.0
    buf = np.zeros((2, STEM_FRAMES), dtype=np.float64)
    # Warm sanctuary fifths pad (G2, D3, A3, B3/Bb3)
    for midi, amp, pan, cyc in ((43, 0.30, -0.18, 2), (50, 0.22, 0.18, 3), (57, 0.14, -0.22, 4), (58, 0.10, 0.22, 2)):
        f = _periodic_phase_hz(_midi_hz(midi))
        swell = 0.65 + 0.35 * np.sin(2.0 * math.pi * cyc * t / STEM_SECONDS)
        w = (np.sin(2.0 * math.pi * f * t) + 0.22 * np.sin(4.0 * math.pi * f * t)) * swell * amp
        gl = math.cos((pan + 1.0) * math.pi * 0.25)
        gr = math.sin((pan + 1.0) * math.pi * 0.25)
        buf[0] += w * gl
        buf[1] += w * gr
    # Gentle antique harp arpeggio in G Dorian across 16 bars
    arp = [55, 62, 65, 69, 67, 62, 58, 62, 57, 64, 67, 70, 69, 65, 62, 58]
    for bar in range(STEM_BARS):
        root = arp[bar % len(arp)]
        for step, offset in ((0.0, 0), (1.0, 7), (2.0, 12), (3.0, 7)):
            n_plk = int(1.6 * SR)
            tp = np.arange(n_plk, dtype=np.float64) / SR
            hz = _midi_hz(root + offset)
            plk = (np.sin(2.0 * math.pi * hz * tp) + 0.35 * np.sin(4.0 * math.pi * hz * tp)
                   + 0.14 * np.sin(6.0 * math.pi * hz * tp)) * (1.0 - np.exp(-tp * 140.0)) * np.exp(-tp * 2.8)
            _place_wrapped(buf, plk * 0.15, int((bar * bar_sec + step * beat_sec) * SR),
                           pan=-0.26 if int(step) % 2 == 0 else 0.26)
    buf = _circular_convolve_stereo(buf, wet=0.38, ir_sec=1.4, seed=9011)
    freqs_hp = np.fft.rfftfreq(STEM_FRAMES, 1.0 / SR)
    hp = (freqs_hp >= 24.0).astype(np.float64)
    c0 = np.fft.irfft(np.fft.rfft(buf[0]) * hp, n=STEM_FRAMES)
    c1 = np.fft.irfft(np.fft.rfft(buf[1]) * hp, n=STEM_FRAMES)
    edge_n = int(0.008 * SR)
    ramp = 0.5 - 0.5 * np.cos(np.linspace(0.0, math.pi, edge_n))
    c0[:edge_n] *= ramp
    c0[-edge_n:] *= ramp[::-1]
    c1[:edge_n] *= ramp
    c1[-edge_n:] *= ramp[::-1]
    return np.stack([c0, c1], axis=0)


def render_immersion_ambiences() -> dict[str, np.ndarray]:
    """Immersive v0.40: 5 seamless 16.0 s stereo biome ambience beds + 2.0 s physiological low-HP heartbeat loop."""
    amb_sec = 16.0
    n_amb = int(amb_sec * SR)
    t = np.arange(n_amb, dtype=np.float64) / SR
    freqs = np.fft.rfftfreq(n_amb, 1.0 / SR)
    edge_n = int(0.012 * SR)
    ramp = 0.5 - 0.5 * np.cos(np.linspace(0.0, math.pi, edge_n))

    def _band_noise(seed: int, center_hz: float, bw_hz: float, mod_cycles: float, pan_shift: int) -> np.ndarray:
        r = _rng(seed)
        raw = r.standard_normal(n_amb)
        mask = np.exp(-0.5 * ((freqs - center_hz) / bw_hz) ** 2) * (freqs > 40.0)
        sig = np.fft.irfft(np.fft.rfft(raw) * mask, n=n_amb)
        sig /= (np.std(sig) + 1e-9)
        mod = 0.65 + 0.35 * np.sin(2.0 * math.pi * mod_cycles * t / amb_sec)
        return np.stack([sig * mod, np.roll(sig, pan_shift) * mod], axis=0)

    def _finish_loop(buf: np.ndarray) -> np.ndarray:
        hp = (freqs >= 24.0).astype(np.float64)
        c0 = np.fft.irfft(np.fft.rfft(buf[0]) * hp, n=n_amb)
        c1 = np.fft.irfft(np.fft.rfft(buf[1]) * hp, n=n_amb)
        c0[:edge_n] *= ramp
        c0[-edge_n:] *= ramp[::-1]
        c1[:edge_n] *= ramp
        c1[-edge_n:] *= ramp[::-1]
        return np.stack([c0, c1], axis=0)

    out: dict[str, np.ndarray] = {}

    # 1. Hanging Wood: damp hemlock canopy breeze + subtle creaking timber/hemp rope groans
    hw = _band_noise(9101, 420.0, 210.0, 2.0, 1800) * 0.32 + _band_noise(9102, 1600.0, 650.0, 3.0, 950) * 0.14
    for pos_sec, f0 in ((2.5, 190.0), (7.8, 165.0), (12.4, 210.0)):
        nc = int(0.65 * SR)
        tc = np.arange(nc, dtype=np.float64) / SR
        creak = np.sin(2.0 * math.pi * (f0 + 28.0 * np.sin(2.0 * math.pi * 6.0 * tc)) * tc) * np.sin(math.pi * tc / 0.65)
        _place_wrapped(hw, _bandpass(creak, 140.0, 650.0) * 0.16, int(pos_sec * SR), pan=-0.35 if pos_sec < 8.0 else 0.35)
    out["SW_AMB_HangwoodRopes"] = _finish_loop(hw)

    # 2. Anvil Mountains: howling alpine blizzard + low volcanic forge rumble + distant rhythmic anvil tap
    anv = _band_noise(9201, 560.0, 320.0, 3.0, 2100) * 0.34 + _band_noise(9202, 120.0, 65.0, 1.0, 1300) * 0.28
    samples = ensure_foley_samples()
    clang = _lowpass(samples["foley_steel_clang"][: int(0.30 * SR)], 1400.0) * 0.16
    for pos_sec in (1.5, 5.5, 9.5, 13.5):
        _place_wrapped(anv, clang, int(pos_sec * SR), pan=0.28)
    out["SW_AMB_AnvilBlizzardForge"] = _finish_loop(anv)

    # 3. Salt Pyre Desert: dry whistling salt wind + fine high sand hiss + sun-haze sub-hum
    sp = _band_noise(9301, 920.0, 420.0, 2.0, 1600) * 0.30 + _band_noise(9302, 3400.0, 1200.0, 4.0, 700) * 0.16
    hum_hz = max(1, int(round(73.42 * amb_sec))) / amb_sec
    sp[0] += np.sin(2.0 * math.pi * hum_hz * t) * 0.08
    sp[1] += np.sin(2.0 * math.pi * hum_hz * t + 0.4) * 0.08
    out["SW_AMB_SaltPyreWind"] = _finish_loop(sp)

    # 4. Abyss Rift: deep subterranean gravity rumble + crackling volcanic embers
    ab = _band_noise(9401, 95.0, 52.0, 1.0, 2400) * 0.42 + _band_noise(9402, 260.0, 110.0, 2.0, 1500) * 0.22
    r_cr = _rng(9409)
    for idx in range(22):
        nc = int(0.03 * SR)
        tc = np.arange(nc, dtype=np.float64) / SR
        pop = _bandpass(r_cr.standard_normal(nc), 1800.0, 6200.0) * np.exp(-tc * 110.0) * 0.22
        _place_wrapped(ab, pop, int((idx * 0.71 % amb_sec) * SR), pan=float(r_cr.uniform(-0.6, 0.6)))
    out["SW_AMB_AbyssWound"] = _finish_loop(ab)

    # 5. Ember Tower Hearth: cozy warm fire crackle + soft distant castle wind outside the walls
    et = _band_noise(9501, 240.0, 120.0, 2.0, 1900) * 0.24 + _band_noise(9502, 1150.0, 550.0, 3.0, 1100) * 0.14
    r_et = _rng(9509)
    for idx in range(44):
        nc = int(0.025 * SR)
        tc = np.arange(nc, dtype=np.float64) / SR
        crackle = _bandpass(r_et.standard_normal(nc), 2400.0, 7800.0) * np.exp(-tc * 140.0) * 0.28
        _place_wrapped(et, crackle, int((idx * 0.357 % amb_sec) * SR), pan=float(r_et.uniform(-0.45, 0.45)))
    out["SW_AMB_EmberTowerHearth"] = _finish_loop(et)

    # 6. Physiological Low-HP Heartbeat Loop: 2.0 s seamless stereo anatomical lub-dub (60 BPM base; pitch scales up to 1.42x)
    hb_sec = 2.0
    n_hb = int(hb_sec * SR)
    hb = np.zeros((2, n_hb), dtype=np.float64)
    for beat_base in (0.0, 1.0):
        # Lub (S1) + Dub (S2, +0.26 s)
        for offset, f_hi, f_lo, amp in ((0.08, 68.0, 38.0, 0.85), (0.34, 82.0, 46.0, 0.62)):
            nb = int(0.24 * SR)
            tb = np.arange(nb, dtype=np.float64) / SR
            f_inst = f_lo + (f_hi - f_lo) * np.exp(-tb * 18.0)
            ph = 2.0 * math.pi * np.cumsum(f_inst) / SR
            thump = np.sin(ph) * (1.0 - np.exp(-tb * 90.0)) * np.exp(-tb * 14.0) * amp
            start_s = int((beat_base + offset) * SR)
            hb[0, start_s:start_s + nb] += thump
            hb[1, start_s:start_s + nb] += thump
    out["SW_AMB_HeartbeatLoop"] = hb
    return out


ANVIL_STEM_ENTRIES = [
    {"key": "anvil_stem_ambient", "asset": "SW_MUS_AnvilStem_Ambient", "stem": "Ambient", "targetLufs": -19.0,
     "use": "Ch3 Locked Anvil 4-stem adaptive music: D-Dorian mountain cavern drone & alpine wind"},
    {"key": "anvil_stem_tension", "asset": "SW_MUS_AnvilStem_Tension", "stem": "Tension", "targetLufs": -18.0,
     "use": "Ch3 Locked Anvil 4-stem adaptive music: forged iron ostinato & anvil clanks"},
    {"key": "anvil_stem_percussion", "asset": "SW_MUS_AnvilStem_Percussion", "stem": "Percussion", "targetLufs": -17.0,
     "use": "Ch3 Locked Anvil 4-stem adaptive music: colossal forge war drums & hammer strikes"},
    {"key": "anvil_stem_choir", "asset": "SW_MUS_AnvilStem_Choir", "stem": "Choir", "targetLufs": -17.5,
     "use": "Ch3 Locked Anvil 4-stem adaptive music: deep dwarven bass forge litany for Gorm"},
]

SALT_PYRE_STEM_ENTRIES = [
    {"key": "salt_pyre_stem_ambient", "asset": "SW_MUS_SaltPyreStem_Ambient", "stem": "Ambient", "targetLufs": -19.0,
     "use": "Ch4 Salt Pyre 4-stem adaptive music: E-Hijaz salt-wind & sun-haze drone"},
    {"key": "salt_pyre_stem_tension", "asset": "SW_MUS_SaltPyreStem_Tension", "stem": "Tension", "targetLufs": -18.0,
     "use": "Ch4 Salt Pyre 4-stem adaptive music: desert Hijaz ostinato"},
    {"key": "salt_pyre_stem_percussion", "asset": "SW_MUS_SaltPyreStem_Percussion", "stem": "Percussion", "targetLufs": -17.0,
     "use": "Ch4 Salt Pyre 4-stem adaptive music: frame-drum ritual percussion"},
    {"key": "salt_pyre_stem_choir", "asset": "SW_MUS_SaltPyreStem_Choir", "stem": "Choir", "targetLufs": -17.5,
     "use": "Ch4 Salt Pyre 4-stem adaptive music: solar-pyre choir chant for Helia"},
]

ABYSS_STEM_ENTRIES = [
    {"key": "abyss_stem_ambient", "asset": "SW_MUS_AbyssStem_Ambient", "stem": "Ambient", "targetLufs": -19.0,
     "use": "Ch5 Open Wound 4-stem adaptive music: C-Locrian abyssal sub-bass gravity drone"},
    {"key": "abyss_stem_tension", "asset": "SW_MUS_AbyssStem_Tension", "stem": "Tension", "targetLufs": -18.0,
     "use": "Ch5 Open Wound 4-stem adaptive music: tritone dark cello/brass ostinato"},
    {"key": "abyss_stem_percussion", "asset": "SW_MUS_AbyssStem_Percussion", "stem": "Percussion", "targetLufs": -17.0,
     "use": "Ch5 Open Wound 4-stem adaptive music: apocalyptic abyssal war drums"},
    {"key": "abyss_stem_choir", "asset": "SW_MUS_AbyssStem_Choir", "stem": "Choir", "targetLufs": -17.5,
     "use": "Ch5 Open Wound 4-stem adaptive music: cathedral requiem choir for Ignaroth"},
]

EMBER_TOWER_TRACK_ENTRY = {
    "key": "ember_tower_hearth",
    "asset": "SW_MUS_EmberTowerHearth",
    "stem": "Sanctuary",
    "targetLufs": -18.5,
    "use": "Ember Tower Sanctuary warm hearth & G-Dorian antique harp theme",
}

IMMERSION_AMBIENCE_SPECS = (
    ("SW_AMB_HangwoodRopes", -28.0, "bed", {"theme": "forest", "zones": ["twilight_forest", "sub_hw_barrow"]}),
    ("SW_AMB_AnvilBlizzardForge", -28.0, "bed", {"theme": "mountain", "zones": ["anvil_mountains", "sub_dwarf_mine"]}),
    ("SW_AMB_SaltPyreWind", -28.0, "bed", {"theme": "desert", "zones": ["scorching_desert", "sub_demon_altar"]}),
    ("SW_AMB_AbyssWound", -28.0, "bed", {"theme": "abyss", "zones": ["abyss_rift"]}),
    ("SW_AMB_EmberTowerHearth", -27.0, "bed", {"theme": "sanctuary", "zones": ["ember_tower"]}),
    ("SW_AMB_HeartbeatLoop", -20.0, "physiological", {"theme": "heartbeat", "zones": []}),
)

ALL_STEM_ENTRIES = (
    STEM_ENTRIES + LABYRINTH_STEM_ENTRIES + HANGWOOD_STEM_ENTRIES
    + ANVIL_STEM_ENTRIES + SALT_PYRE_STEM_ENTRIES + ABYSS_STEM_ENTRIES
    + [EMBER_TOWER_TRACK_ENTRY]
)
