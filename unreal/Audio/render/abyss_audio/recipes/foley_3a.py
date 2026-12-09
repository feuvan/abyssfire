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
