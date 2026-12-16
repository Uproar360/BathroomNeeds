"""Organic, muffled-cloth procedural foley synthesis (44.1 kHz 16-bit PCM, pure Python stdlib).
Zero tonal oscillators / zero 8-bit buzzers: uses cascaded Butterworth-filtered pink/brown noise,
cloth-muffled low-pass cavities, and stochastic Minnaert water-droplet micro-transients.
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
    cw = math.cos(w0)
    sw = math.sin(w0)
    alpha = sw / (2.0 * q)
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
    cw = math.cos(w0)
    sw = math.sin(w0)
    alpha = sw / (2.0 * q)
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


def normalize_rms(samples):
    rms = math.sqrt(sum(v * v for v in samples) / max(1, len(samples)))
    if rms > 1e-9:
        inv = 1.0 / rms
        return [v * inv for v in samples]
    return samples


def pink_noise(rng, n):
    # Paul Kellet 7-pole pink noise filter — warm natural -3 dB/octave spectrum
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
    x = biquad_lp(biquad_lp(raw, hz), hz)
    return normalize_rms(x)


def soft_env(i, start_s, dur_s, atk=0.14, rel=0.35):
    u = (i / RATE - start_s) / dur_s
    if u <= 0.0 or u >= 1.0:
        return 0.0
    a = min(1.0, u / max(0.02, atk))
    r = min(1.0, (1.0 - u) / max(0.05, rel))
    # Smooth cubic fade-in and cosine fade-out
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
        # Natural rising-pitch damped water bubble (Minnaert physics)
        f = f0 + (f1 - f0) * (u * u)
        phase += 2.0 * math.pi * f / RATE
        e = math.sin(math.pi * min(1.0, u * 5.0)) * math.exp(-5.5 * u)
        buf[idx] += amp * e * math.sin(phase)


def write_wav(path, samples, gain=0.52):
    n = len(samples)
    samples = biquad_hp(samples, 38.0)
    fade = int(RATE * 0.06)
    for k in range(min(fade, n)):
        w = 0.5 - 0.5 * math.cos(math.pi * k / float(fade))
        samples[k] *= w
        samples[n - 1 - k] *= w
    peak = max((abs(v) for v in samples), default=1.0)
    if peak < 1e-6:
        peak = 1.0
    pcm = array.array("h")
    for v in samples:
        s = gain * math.tanh(1.18 * v / peak)
        pcm.append(max(-32767, min(32767, int(round(s * 32767.0)))))
    with wave.open(str(path), "wb") as w:
        w.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        w.writeframes(pcm.tobytes())


def render_mess(kind, take):
    dur = 2.65 if kind == "bulky" else 2.40 if kind == "loose" else 2.20
    n = int(RATE * dur)
    rng = random.Random(hash(("organic_mess_v2", kind, take)) & 0x7FFFFFFF)

    # Layer 1: Warm muffled sub-pressure rumble through heavy fabric (40..155 Hz, zero tone buzz)
    rumble = normalize_rms(biquad_lp(biquad_lp(biquad_hp(pink_noise(rng, n), 38.0), 155.0), 140.0))
    # Layer 2: Soft cloth-shift & fabric rustle (240..1350 Hz)
    cloth = normalize_rms(biquad_lp(biquad_hp(pink_noise(rng, n), 240.0), 1350.0))
    # Layer 3: Muffled turbulent pressure puffs (90..340 Hz, stochastic non-periodic flutter)
    turb = normalize_rms(biquad_lp(biquad_lp(biquad_hp(pink_noise(rng, n), 85.0), 340.0), 290.0))
    # Organic slow swell and irregular turbulence gate
    swell = smooth_contour(rng, n, 3.2)
    flutter_gate = smooth_contour(rng, n, 11.0 if kind == "loose" else 7.5)

    out = [0.0] * n
    if kind == "heavy":
        waves = [(0.18, 0.92, 0.90), (1.02, 0.98, 1.05)] if take == 1 else [(0.15, 0.85, 0.85), (0.94, 1.06, 1.08)]
        turb_lvl, cloth_lvl, rumble_lvl = 0.42, 0.24, 0.88
    elif kind == "bulky":
        waves = [(0.14, 0.95, 0.92), (0.92, 0.72, 0.78), (1.42, 1.08, 1.12)] if take == 1 else [(0.16, 0.88, 0.88), (0.86, 0.80, 0.92), (1.46, 1.04, 1.10)]
        turb_lvl, cloth_lvl, rumble_lvl = 0.56, 0.30, 0.92
    else:  # loose
        waves = [(0.14, 1.05, 0.95), (1.04, 1.22, 1.06)] if take == 1 else [(0.12, 0.95, 0.92), (0.92, 1.32, 1.08)]
        turb_lvl, cloth_lvl, rumble_lvl = 0.68, 0.28, 0.76

    for i in range(n):
        e_cloth = soft_env(i, 0.04, 0.70, 0.20, 0.45) + 0.85 * soft_env(i, dur - 0.82, 0.76, 0.20, 0.45)
        out[i] += cloth_lvl * cloth[i] * e_cloth
        w_sum = 0.0
        for st, ln, lv in waves:
            w_sum += lv * soft_env(i, st, ln, 0.16, 0.38)
        if w_sum > 0.0:
            mod = max(0.30, min(1.35, 0.82 + 0.24 * swell[i]))
            puff = max(0.18, min(1.30, 0.68 + 0.36 * flutter_gate[i]))
            out[i] += w_sum * mod * (rumble_lvl * rumble[i] + turb_lvl * puff * turb[i])

    # Soft cloth-muffled wet micro-bubbles specifically for loose mess (low-passed so never beepy)
    if kind == "loose":
        t_s = 0.26
        while t_s < dur - 0.30:
            t_s += rng.uniform(0.045, 0.145)
            f0 = rng.uniform(135.0, 260.0)
            add_droplet(out, int(t_s * RATE), f0, f0 * rng.uniform(1.18, 1.42), rng.uniform(0.016, 0.032), rng.uniform(0.05, 0.11))

    # Final warm cloth low-pass so everything sits naturally muffled inside fabric
    out = biquad_lp(out, 1650.0 if kind != "loose" else 2100.0)
    write_wav(OUT / f"accident_{kind}{take}.wav", out, gain=0.54)
    if kind == "bulky":
        write_wav(OUT / f"accident{take}.wav", out, gain=0.52)


def render_wet(kind, take):
    dur = 1.45 if kind == "leak" else 2.45 if kind == "full" else 3.15
    n = int(RATE * dur)
    rng = random.Random(hash(("organic_wet_v2", kind, take)) & 0x7FFFFFFF)

    # Warm soaking liquid through cloth (layered pink noise — smoothly rolled off, zero harsh Atari hiss)
    warm_flow = normalize_rms(biquad_lp(biquad_hp(pink_noise(rng, n), 280.0), 1150.0))
    cloth_soak = normalize_rms(biquad_lp(biquad_hp(pink_noise(rng, n), 950.0), 2850.0))
    breath = smooth_contour(rng, n, 2.4)
    ripple = smooth_contour(rng, n, 6.5)

    out = [0.0] * n
    if kind == "leak":
        start, length, flow_w, soak_w, drop_rate, gain = 0.10, 1.22, 0.45, 0.36, 0.11, 0.38
    elif kind == "full":
        start, length, flow_w, soak_w, drop_rate, gain = 0.08, 2.22, 0.78, 0.56, 0.055, 0.48
    else:  # drench
        start, length, flow_w, soak_w, drop_rate, gain = 0.06, 2.94, 1.00, 0.72, 0.032, 0.54

    for i in range(n):
        e = soft_env(i, start, length, 0.14, 0.32)
        if e <= 0.0:
            continue
        mod = max(0.35, min(1.30, 0.85 + 0.22 * breath[i] + 0.12 * ripple[i]))
        out[i] = e * mod * (flow_w * warm_flow[i] + soak_w * cloth_soak[i])

    # Gentle organic water-droplet / pattering micro-transients (damped, muffled through fabric)
    t_s = start + 0.12
    while t_s < start + length - 0.18:
        t_s += rng.uniform(drop_rate * 0.5, drop_rate * 1.8)
        f0 = rng.uniform(460.0, 1150.0)
        add_droplet(out, int(t_s * RATE), f0, f0 * rng.uniform(1.15, 1.38), rng.uniform(0.009, 0.019), rng.uniform(0.035, 0.085))

    out = biquad_lp(out, 3200.0)
    write_wav(OUT / f"wet_{kind}{take}.wav", out, gain=gain)


if __name__ == "__main__":
    for kind in ("heavy", "bulky", "loose"):
        for take in (1, 2):
            render_mess(kind, take)
    for kind in ("leak", "full", "drench"):
        for take in (1, 2):
            render_wet(kind, take)
    print("Generated 14 organic 44.1 kHz foley WAV clips in", OUT)
