"""Physically-modeled 44.1 kHz 16-bit PCM foley synthesis (pure Python stdlib).
Zero AI speech and zero 8-bit square buzzers: combines asymmetric damped pressure-flutter
pulse trains (chaotic pitch-drop & soft-tissue cavity formants), viscous wet squelch sweeps,
Minnaert water-droplet splashes, toilet bowl acoustics, flushing vortex suction, and fabric
stretch/crinkle transients — mastered to clear in-game loudness (0.82..0.92 peak).
Users may also drop any custom WAV clips into mods/BathroomNeeds/voices/ with matching filenames.
"""
from pathlib import Path
import array
import math
import random
import wave

RATE = 44100
OUT = Path(__file__).resolve().parent.parent / "mods" / "BathroomNeeds" / "voices"
OUT.mkdir(parents=True, exist_ok=True)


def biquad_lp(samples, cutoff_hz, q=0.7071):
    w0 = 2.0 * math.pi * max(20.0, min(cutoff_hz, RATE * 0.45)) / RATE
    cw, sw = math.cos(w0), math.sin(w0)
    alpha = sw / (2.0 * max(0.2, q))
    b0 = (1.0 - cw) * 0.5
    b1 = 1.0 - cw
    b2 = b0
    a0 = 1.0 + alpha
    a1 = -2.0 * cw
    a2 = 1.0 - alpha
    b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0
    out = [0.0] * len(samples)
    x1 = x2 = y1 = y2 = 0.0
    for i, x0 in enumerate(samples):
        y0 = b0 * x0 + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
        out[i] = y0
        x2, x1 = x1, x0
        y2, y1 = y1, y0
    return out


def biquad_hp(samples, cutoff_hz, q=0.7071):
    w0 = 2.0 * math.pi * max(20.0, min(cutoff_hz, RATE * 0.45)) / RATE
    cw, sw = math.cos(w0), math.sin(w0)
    alpha = sw / (2.0 * max(0.2, q))
    b0 = (1.0 + cw) * 0.5
    b1 = -(1.0 + cw)
    b2 = b0
    a0 = 1.0 + alpha
    a1 = -2.0 * cw
    a2 = 1.0 - alpha
    b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0
    out = [0.0] * len(samples)
    x1 = x2 = y1 = y2 = 0.0
    for i, x0 in enumerate(samples):
        y0 = b0 * x0 + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
        out[i] = y0
        x2, x1 = x1, x0
        y2, y1 = y1, y0
    return out


def biquad_bp(samples, center_hz, q=2.2):
    w0 = 2.0 * math.pi * max(30.0, min(center_hz, RATE * 0.45)) / RATE
    cw, sw = math.cos(w0), math.sin(w0)
    alpha = sw / (2.0 * max(0.3, q))
    b0 = alpha
    b1 = 0.0
    b2 = -alpha
    a0 = 1.0 + alpha
    a1 = -2.0 * cw
    a2 = 1.0 - alpha
    b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0
    out = [0.0] * len(samples)
    x1 = x2 = y1 = y2 = 0.0
    for i, x0 in enumerate(samples):
        y0 = b0 * x0 + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
        out[i] = y0
        x2, x1 = x1, x0
        y2, y1 = y1, y0
    return out


def normalize_rms(samples):
    rms = math.sqrt(sum(v * v for v in samples) / max(1, len(samples)))
    if rms > 1e-9:
        inv = 1.0 / rms
        return [v * inv for v in samples]
    return samples


def pink_noise(rng, n):
    out = [0.0] * n
    b0 = b1 = b2 = b3 = b4 = b5 = b6 = 0.0
    for i in range(n):
        w = rng.gauss(0.0, 1.0)
        b0 = 0.99886 * b0 + w * 0.0555179
        b1 = 0.99332 * b1 + w * 0.0750759
        b2 = 0.96900 * b2 + w * 0.1538520
        b3 = 0.86650 * b3 + w * 0.3104856
        b4 = 0.55000 * b4 + w * 0.5329522
        b5 = -0.7616 * b5 - w * 0.0168980
        out[i] = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362
        b6 = w * 0.115926
    return normalize_rms(out)


def smooth_contour(rng, n, hz):
    raw = [rng.gauss(0.0, 1.0) for _ in range(n)]
    return normalize_rms(biquad_lp(biquad_lp(raw, hz), hz))


def soft_env(i, start_s, dur_s, atk=0.12, rel=0.32):
    u = (i / RATE - start_s) / dur_s
    if u <= 0.0 or u >= 1.0:
        return 0.0
    a = min(1.0, u / max(0.02, atk))
    r = min(1.0, (1.0 - u) / max(0.04, rel))
    a = a * a * (3.0 - 2.0 * a)
    r = 0.5 - 0.5 * math.cos(math.pi * r)
    return a * r


def add_droplet(buf, start_idx, f0, f1, dur_s, amp):
    n = len(buf)
    ln = int(dur_s * RATE)
    phase = 0.0
    for k in range(ln):
        idx = start_idx + k
        if idx >= n:
            break
        u = k / max(1.0, float(ln))
        f = f0 + (f1 - f0) * (u * u)
        phase += 2.0 * math.pi * f / RATE
        e = math.sin(math.pi * min(1.0, u * 5.0)) * math.exp(-5.0 * u)
        buf[idx] += amp * e * math.sin(phase)


def add_squelch_sweep(buf, start_idx, f_start, f_end, dur_s, amp, rng):
    """Viscous wet squelch / gut bubble: noise-excited resonant sweep."""
    n = len(buf)
    ln = int(dur_s * RATE)
    y1 = y2 = 0.0
    for k in range(ln):
        idx = start_idx + k
        if idx >= n:
            break
        u = k / max(1.0, float(ln))
        env = math.sin(math.pi * u) ** 1.4
        fc = f_start + (f_end - f_start) * (u * u * (3.0 - 2.0 * u))
        r = 0.965
        w0 = 2.0 * math.pi * fc / RATE
        x = rng.gauss(0.0, 1.0) * 0.25 + math.sin(w0 * k * 0.5) * 0.15
        y0 = x + 2.0 * r * math.cos(w0) * y1 - (r * r) * y2
        y2, y1 = y1, y0
        buf[idx] += amp * env * math.tanh(y0 * 0.35)


def add_pressure_burst(buf, start_s, dur_s, f_start, f_end, amp, wetness, rng):
    """Physically-modeled soft-tissue reed pressure flutter (asymmetric pulse train
    with chaotic jitter & downward pitch sag, shaped through intestinal formants)."""
    n = len(buf)
    s0 = int(start_s * RATE)
    ln = min(n - s0, int(dur_s * RATE))
    if ln <= 16:
        return
    jitter = smooth_contour(rng, ln, 14.0)
    grit = pink_noise(rng, ln)
    raw = [0.0] * ln
    phase = rng.uniform(0.0, 1.0)
    for k in range(ln):
        u = k / float(ln)
        env = math.sin(math.pi * min(1.0, u / 0.12) * 0.5) * (0.5 - 0.5 * math.cos(math.pi * min(1.0, (1.0 - u) / 0.28)))
        freq = (f_start + (f_end - f_start) * (u ** 0.78)) * max(0.55, min(1.45, 1.0 + 0.18 * jitter[k]))
        phase += freq / RATE
        if phase >= 1.0:
            phase -= 1.0
        # Asymmetric smooth glottal-style pressure pulse (sharp push, soft relaxation)
        if phase < 0.28:
            p = math.sin(math.pi * phase / 0.28)
        else:
            p = -0.32 * math.sin(math.pi * (phase - 0.28) / 0.72) * math.exp(-2.2 * (phase - 0.28))
        # Modulate with turbulent air/wetness grit so it sounds 100% organic, never tonal
        raw[k] = env * (p * (0.85 + 0.35 * grit[k]) + wetness * 0.48 * grit[k] * abs(p))

    # Shape through two warm soft-tissue / fabric cavity formants + deep sub pressure
    f1 = biquad_bp(raw, 138.0 if wetness < 0.5 else 175.0, q=1.7)
    f2 = biquad_bp(raw, 360.0 if wetness < 0.5 else 490.0, q=2.1)
    f3 = biquad_bp(raw, 820.0, q=1.8)
    sub = biquad_lp(raw, 120.0, q=0.9)
    for k in range(ln):
        sig = 0.75 * sub[k] + 0.95 * f1[k] + (0.62 + 0.30 * wetness) * f2[k] + (0.22 + 0.38 * wetness) * f3[k]
        buf[s0 + k] += amp * sig


def write_wav(path, samples, gain=0.90):
    n = len(samples)
    samples = biquad_hp(samples, 34.0)
    fade = int(RATE * 0.035)
    for k in range(min(fade, n)):
        w = 0.5 - 0.5 * math.cos(math.pi * k / float(fade))
        samples[k] *= w
        samples[n - 1 - k] *= w
    peak = max((abs(v) for v in samples), default=1.0)
    if peak < 1e-6:
        peak = 1.0
    pcm = array.array("h")
    for v in samples:
        # Warm soft-clipping saturator for clear perceived loudness without harsh clipping
        s = gain * math.tanh(1.55 * v / peak)
        pcm.append(max(-32767, min(32767, int(round(s * 32767.0)))))
    with wave.open(str(path), "wb") as w:
        w.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        w.writeframes(pcm.tobytes())


def render_mess(kind, take):
    dur = 3.05 if kind == "bulky" else 2.85 if kind == "loose" else 2.65
    n = int(RATE * dur)
    rng = random.Random(hash(("physical_mess_v3", kind, take)) & 0x7FFFFFFF)
    out = [0.0] * n

    # Cloth/padding stretch & crinkle + deep pressure bed
    crinkle = normalize_rms(biquad_lp(biquad_hp(pink_noise(rng, n), 700.0), 3800.0))
    rumble = normalize_rms(biquad_lp(biquad_hp(pink_noise(rng, n), 36.0), 175.0))
    swell = smooth_contour(rng, n, 3.8)

    if kind == "heavy":
        bursts = [(0.12, 0.88, 56.0, 34.0, 1.05, 0.32), (1.14, 1.12, 48.0, 29.0, 1.18, 0.38)] if take == 1 else \
                 [(0.10, 0.78, 52.0, 32.0, 1.00, 0.30), (0.98, 1.24, 46.0, 27.0, 1.20, 0.40)]
        sq_count = 4
    elif kind == "bulky":
        bursts = [(0.10, 0.78, 66.0, 38.0, 1.05, 0.48), (0.96, 0.70, 58.0, 35.0, 0.96, 0.55), (1.72, 1.06, 54.0, 30.0, 1.22, 0.58)] if take == 1 else \
                 [(0.12, 0.85, 62.0, 36.0, 1.08, 0.50), (1.04, 0.64, 60.0, 38.0, 0.94, 0.52), (1.74, 1.02, 50.0, 28.0, 1.20, 0.60)]
        sq_count = 7
    else:  # loose
        bursts = [(0.08, 1.02, 86.0, 44.0, 1.10, 0.88), (1.18, 1.32, 76.0, 38.0, 1.22, 0.95)] if take == 1 else \
                 [(0.10, 0.92, 82.0, 42.0, 1.08, 0.85), (1.08, 1.40, 74.0, 35.0, 1.24, 0.95)]
        sq_count = 13

    for st, ln, f0, f1, amp, wet in bursts:
        add_pressure_burst(out, st, ln, f0, f1, amp, wet, rng)

    # Layer fabric stretch/crinkle & deep gut rumble under bursts
    for i in range(n):
        ec = 0.22 * soft_env(i, 0.02, 0.55, 0.15, 0.40) + 0.20 * soft_env(i, dur - 0.75, 0.70, 0.18, 0.42)
        eb = sum(soft_env(i, st, ln, 0.15, 0.35) for st, ln, *_ in bursts)
        out[i] += ec * crinkle[i] + 0.24 * eb * max(0.3, 0.8 + 0.25 * swell[i]) * rumble[i]

    # Viscous wet squelch & bubble sweeps
    for _ in range(sq_count):
        t_s = rng.uniform(0.22, dur - 0.38)
        f0 = rng.uniform(190.0, 420.0) if kind != "loose" else rng.uniform(240.0, 620.0)
        f1 = f0 * rng.uniform(1.35, 2.25)
        add_squelch_sweep(out, int(t_s * RATE), f0, f1, rng.uniform(0.08, 0.22),
                          rng.uniform(0.18, 0.34) if kind == "loose" else rng.uniform(0.10, 0.22), rng)

    if kind == "loose":
        t_s = 0.20
        while t_s < dur - 0.25:
            t_s += rng.uniform(0.032, 0.095)
            f0 = rng.uniform(180.0, 460.0)
            add_droplet(out, int(t_s * RATE), f0, f0 * rng.uniform(1.22, 1.55), rng.uniform(0.015, 0.032), rng.uniform(0.12, 0.24))

    out = biquad_lp(out, 2400.0 if kind != "loose" else 3100.0)
    write_wav(OUT / f"accident_{kind}{take}.wav", out, gain=0.92)
    if kind == "bulky":
        write_wav(OUT / f"accident{take}.wav", out, gain=0.90)


def render_wet(kind, take):
    dur = 1.65 if kind == "leak" else 2.65 if kind == "full" else 3.35
    n = int(RATE * dur)
    rng = random.Random(hash(("physical_wet_v3", kind, take)) & 0x7FFFFFFF)

    stream = normalize_rms(biquad_lp(biquad_hp(pink_noise(rng, n), 580.0), 3400.0))
    soak = normalize_rms(biquad_lp(biquad_hp(pink_noise(rng, n), 240.0), 1100.0))
    breath = smooth_contour(rng, n, 2.6)
    ripple = smooth_contour(rng, n, 8.5)

    out = [0.0] * n
    if kind == "leak":
        start, length, st_w, sk_w, drop_rate, gain = 0.06, 1.38, 0.58, 0.42, 0.065, 0.80
    elif kind == "full":
        start, length, st_w, sk_w, drop_rate, gain = 0.05, 2.38, 0.88, 0.58, 0.034, 0.88
    else:  # drench
        start, length, st_w, sk_w, drop_rate, gain = 0.04, 3.08, 1.05, 0.72, 0.020, 0.92

    for i in range(n):
        e = soft_env(i, start, length, 0.10, 0.28)
        if e <= 0.0:
            continue
        mod = max(0.38, min(1.35, 0.86 + 0.22 * breath[i] + 0.14 * ripple[i]))
        out[i] = e * mod * (st_w * stream[i] + sk_w * soak[i])

    # Lively puddle splash / pattering droplets + trickling tail
    t_s = start + 0.10
    while t_s < start + length + 0.15:
        t_s += rng.uniform(drop_rate * 0.45, drop_rate * 1.55)
        f0 = rng.uniform(520.0, 1550.0)
        amp = rng.uniform(0.08, 0.20) * (0.55 if t_s > start + length - 0.35 else 1.0)
        add_droplet(out, int(t_s * RATE), f0, f0 * rng.uniform(1.18, 1.48), rng.uniform(0.009, 0.020), amp)

    out = biquad_lp(out, 4200.0)
    write_wav(OUT / f"wet_{kind}{take}.wav", out, gain=gain)


def render_grumble(take):
    """Deep peristaltic stomach/bowel gurgle & rumble for 50%/80%/100% desperation & Hold-It cramps."""
    dur = 1.85
    n = int(RATE * dur)
    rng = random.Random(hash(("physical_grumble_v3", take)) & 0x7FFFFFFF)
    out = [0.0] * n
    rumble = normalize_rms(biquad_bp(pink_noise(rng, n), 98.0, q=1.8))
    mod = smooth_contour(rng, n, 4.5)
    for i in range(n):
        e = soft_env(i, 0.06, 1.55, 0.18, 0.38)
        out[i] += 0.55 * e * max(0.25, 0.78 + 0.30 * mod[i]) * rumble[i]
    sweeps = [(0.14, 145.0, 285.0, 0.36, 0.52), (0.56, 260.0, 130.0, 0.42, 0.58), (1.06, 165.0, 310.0, 0.34, 0.46)] if take == 1 else \
             [(0.12, 180.0, 115.0, 0.38, 0.50), (0.58, 135.0, 295.0, 0.46, 0.60), (1.12, 240.0, 140.0, 0.32, 0.44)]
    for st, f0, f1, ln, amp in sweeps:
        add_squelch_sweep(out, int(st * RATE), f0, f1, ln, amp, rng)
    for _ in range(7):
        t_s = rng.uniform(0.18, 1.45)
        f0 = rng.uniform(140.0, 320.0)
        add_droplet(out, int(t_s * RATE), f0, f0 * rng.uniform(1.18, 1.45), rng.uniform(0.022, 0.045), rng.uniform(0.14, 0.24))
    out = biquad_lp(out, 1450.0)
    write_wav(OUT / f"grumble{take}.wav", out, gain=0.86)


def render_toilet_pee(take):
    """Pressurized stream hitting resonant porcelain toilet water."""
    dur = 2.55
    n = int(RATE * dur)
    rng = random.Random(hash(("physical_tpee_v3", take)) & 0x7FFFFFFF)
    raw = pink_noise(rng, n)
    bowl1 = normalize_rms(biquad_bp(raw, 760.0, q=2.6))
    bowl2 = normalize_rms(biquad_bp(raw, 1520.0, q=2.4))
    spray = normalize_rms(biquad_lp(biquad_hp(raw, 1800.0), 4800.0))
    sw = smooth_contour(rng, n, 3.0)
    out = [0.0] * n
    for i in range(n):
        e = soft_env(i, 0.06, 2.28, 0.12, 0.30)
        m = max(0.4, 0.88 + 0.18 * sw[i])
        out[i] = e * m * (0.58 * bowl1[i] + 0.52 * bowl2[i] + 0.36 * spray[i])
    t_s = 0.12
    while t_s < 2.25:
        t_s += rng.uniform(0.014, 0.042)
        f0 = rng.uniform(620.0, 1750.0)
        add_droplet(out, int(t_s * RATE), f0, f0 * rng.uniform(1.25, 1.65), rng.uniform(0.008, 0.018), rng.uniform(0.10, 0.22))
    out = biquad_lp(out, 5200.0)
    write_wav(OUT / f"toilet_pee{take}.wav", out, gain=0.86)


def render_flush(take):
    """Two-stage porcelain toilet flush: lever click, swirl rush, deep drain gulp, refill tail."""
    dur = 3.05
    n = int(RATE * dur)
    rng = random.Random(hash(("physical_flush_v3", take)) & 0x7FFFFFFF)
    raw = pink_noise(rng, n)
    swirl = normalize_rms(biquad_lp(biquad_hp(raw, 380.0), 3400.0))
    deep = normalize_rms(biquad_bp(raw, 145.0, q=1.5))
    hiss = normalize_rms(biquad_lp(biquad_hp(raw, 2200.0), 6200.0))
    out = [0.0] * n
    # Lever clack at 0.04s
    for k in range(int(0.035 * RATE)):
        idx = int(0.04 * RATE) + k
        u = k / (0.035 * RATE)
        out[idx] += 0.45 * math.exp(-14.0 * u) * math.sin(2.0 * math.pi * 920.0 * k / RATE)
    for i in range(n):
        e_swirl = soft_env(i, 0.08, 2.05, 0.14, 0.42)
        e_gulp = soft_env(i, 1.15, 0.85, 0.18, 0.40)
        e_refill = soft_env(i, 1.55, 1.42, 0.16, 0.48)
        out[i] += 0.85 * e_swirl * swirl[i] + 0.78 * e_gulp * deep[i] + 0.34 * e_refill * hiss[i]
    add_squelch_sweep(out, int(1.25 * RATE), 280.0, 95.0, 0.48, 0.55, rng)
    add_squelch_sweep(out, int(1.58 * RATE), 210.0, 82.0, 0.35, 0.42, rng)
    out = biquad_lp(out, 5800.0)
    write_wav(OUT / f"flush{take}.wav", out, gain=0.88)


def render_wash(take):
    """Bathroom sink faucet water + gentle rinsing splashes."""
    dur = 2.15
    n = int(RATE * dur)
    rng = random.Random(hash(("physical_wash_v3", take)) & 0x7FFFFFFF)
    raw = pink_noise(rng, n)
    faucet = normalize_rms(biquad_lp(biquad_hp(raw, 850.0), 5200.0))
    basin = normalize_rms(biquad_bp(raw, 520.0, q=1.6))
    sw = smooth_contour(rng, n, 4.0)
    out = [0.0] * n
    for i in range(n):
        e = soft_env(i, 0.05, 1.98, 0.12, 0.30)
        out[i] = e * (0.72 * faucet[i] + 0.38 * max(0.3, 0.8 + 0.25 * sw[i]) * basin[i])
    for _ in range(18):
        t_s = rng.uniform(0.12, 1.85)
        f0 = rng.uniform(750.0, 2100.0)
        add_droplet(out, int(t_s * RATE), f0, f0 * 1.32, rng.uniform(0.008, 0.016), rng.uniform(0.07, 0.14))
    write_wav(OUT / f"wash{take}.wav", out, gain=0.82)


def render_squish(take):
    """Short wet/loaded walking squelch + subtle padding crinkle."""
    dur = 0.52
    n = int(RATE * dur)
    rng = random.Random(hash(("physical_squish_v3", take)) & 0x7FFFFFFF)
    out = [0.0] * n
    crinkle = normalize_rms(biquad_lp(biquad_hp(pink_noise(rng, n), 1100.0), 4600.0))
    for i in range(n):
        out[i] += 0.36 * soft_env(i, 0.02, 0.42, 0.16, 0.45) * crinkle[i]
    add_squelch_sweep(out, int(0.06 * RATE), 260.0 if take == 1 else 310.0, 540.0 if take == 1 else 460.0, 0.24, 0.62, rng)
    add_droplet(out, int(0.18 * RATE), 340.0, 520.0, 0.025, 0.22)
    out = biquad_lp(out, 3600.0)
    write_wav(OUT / f"squish{take}.wav", out, gain=0.72)


if __name__ == "__main__":
    for kind in ("heavy", "bulky", "loose"):
        for take in (1, 2):
            render_mess(kind, take)
    for kind in ("leak", "full", "drench"):
        for take in (1, 2):
            render_wet(kind, take)
    for take in (1, 2):
        render_grumble(take)
        render_toilet_pee(take)
        render_flush(take)
        render_wash(take)
        render_squish(take)
    print("Generated 24 physical 44.1 kHz foley WAV clips in", OUT)
