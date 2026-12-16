"""Generate high-resolution (1024x576) smooth organic metaball RGBA PNG overlays for
Bathroom Needs 0.6.0:
  - mods/BathroomNeeds/fx/splat_yellow.png  (one big glossy yellow liquid splat + drunk/high golden haze)
  - mods/BathroomNeeds/fx/splat_brown.png   (one big thick brown splat + drunk/high earthy haze)
Uses smooth liquid metaball fields so every lobe, arm, and connected gravity drip is round & natural.
"""
from pathlib import Path
import struct
import zlib
import numpy as np


def write_png_rgba(path: Path, rgba: np.ndarray) -> None:
    h, w, c = rgba.shape
    assert c == 4 and rgba.dtype == np.uint8
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        raw.extend(rgba[y].tobytes())
    compressed = zlib.compress(bytes(raw), level=9)

    def chunk(tag: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", compressed) + chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)


def smoothstep(e0: float, e1: float, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def make_splat_png(path: Path, is_brown: bool) -> None:
    W, H = 1024, 576
    xs = np.linspace(-1.0, 1.0, W, dtype=np.float32)
    ys = np.linspace(-1.0, 1.0, H, dtype=np.float32)
    X, Y = np.meshgrid(xs, ys)
    aspect = W / float(H)

    # Slightly off-center organic splash center
    cx, cy = (-0.04, 0.03) if is_brown else (0.04, 0.02)
    dx = (X - cx) * aspect
    dy = Y - cy
    r_center = np.sqrt(dx * dx + dy * dy)

    # ---- 1. Soft full-screen "drunk / high" hazy lens vignette ----
    vr = np.sqrt((X * 0.90) ** 2 + (Y * 1.02) ** 2)
    vignette = smoothstep(0.24, 1.18, vr) * (0.56 if is_brown else 0.50)
    haze = (0.11 if is_brown else 0.13) * (0.76 + 0.24 * np.sin(X * 2.8 + Y * 2.1) * np.cos(X * 1.7 - Y * 2.5))

    # ---- 2. Smooth organic liquid METABALL splash (zero pointy spikes!) ----
    field = np.zeros((H, W), dtype=np.float32)
    rng = np.random.default_rng(9123 if is_brown else 3841)

    def add_blob(bx: float, by: float, rad: float, w: float = 1.0) -> None:
        nonlocal field
        d2 = ((X - bx) * aspect) ** 2 + (Y - by) ** 2 + 1e-4
        field += (w * rad * rad) / d2

    def add_capsule(x0: float, y0: float, x1: float, y1: float, r0: float, r1: float, w: float = 1.0) -> None:
        nonlocal field
        ax, ay = x0 * aspect, y0
        bx, by = x1 * aspect, y1
        px, py = X * aspect, Y
        abx, aby = bx - ax, by - ay
        ab2 = abx * abx + aby * aby + 1e-6
        t = np.clip(((px - ax) * abx + (py - ay) * aby) / ab2, 0.0, 1.0)
        qx, qy = ax + t * abx, ay + t * aby
        rad = r0 + (r1 - r0) * t
        d2 = (px - qx) ** 2 + (py - qy) ** 2 + 1e-4
        field += (w * rad * rad) / d2

    # Big core liquid puddle (cluster of overlapping organic blobs)
    add_blob(cx, cy, 0.26, 1.25)
    add_blob(cx - 0.12, cy - 0.07, 0.17, 1.0)
    add_blob(cx + 0.13, cy + 0.08, 0.19, 1.0)
    add_blob(cx + 0.08, cy - 0.12, 0.15, 0.95)
    add_blob(cx - 0.11, cy + 0.12, 0.16, 0.95)

    # 8 rounded organic splash arms with bulbous liquid tips (metaball-fused into core!)
    arm_angles = np.linspace(0.0, 2.0 * np.pi, 9, endpoint=False) + rng.uniform(-0.18, 0.18, 9)
    for idx, ang in enumerate(arm_angles):
        length = rng.uniform(0.34, 0.66) * (1.06 if not is_brown else 0.98)
        ex = cx + np.cos(ang) * length / aspect
        ey = cy + np.sin(ang) * length
        # Tapered arm neck + rounded bulbous bead at the tip
        add_capsule(cx, cy, ex, ey, 0.10, 0.048 if not is_brown else 0.056, 0.58)
        add_blob(ex, ey, rng.uniform(0.068, 0.105), 0.95)
        # Flung satellite droplet further along the splash trajectory
        if idx % 2 == 0 or rng.random() > 0.35:
            dist2 = length + rng.uniform(0.14, 0.34)
            sx = cx + np.cos(ang + rng.uniform(-0.08, 0.08)) * dist2 / aspect
            sy = cy + np.sin(ang + rng.uniform(-0.08, 0.08)) * dist2
            add_blob(sx, sy, rng.uniform(0.032, 0.062), 0.95)

    # 5 thick connected gravity drips flowing smoothly DOWN from the main splash body!
    drip_xs = [-0.24, -0.09, 0.03, 0.16, 0.28] if not is_brown else [-0.21, -0.06, 0.08, 0.22]
    for dx0 in drip_xs:
        bx0 = cx + dx0
        y_start = cy + 0.12
        y_end = y_start + rng.uniform(0.42, 0.72)
        stem_r = 0.022 if not is_brown else 0.030
        add_capsule(bx0, y_start, bx0 + rng.uniform(-0.015, 0.015), y_end, stem_r * 1.15, stem_r * 0.72, 0.85)
        # Heavy rounded teardrop bead hanging at the bottom of the drip!
        add_blob(bx0, y_end, stem_r * 1.85, 1.05)

    # Convert metaball potential field into a silky smooth liquid mask (threshold = 1.0)
    body = smoothstep(0.84, 1.16, field)
    inner = smoothstep(1.18, 2.25, field)
    rim = smoothstep(0.86, 1.18, field) * (1.0 - smoothstep(1.20, 1.75, field))

    # Translucent peek-through in the dead center so you can still drive & aim like GTA drunk/high!
    center_peek = 0.52 + 0.48 * smoothstep(0.08, 0.46, r_center)
    splat_alpha = body * center_peek * (0.76 if is_brown else 0.66)

    alpha = np.clip(np.maximum(splat_alpha, vignette * 0.82) + haze, 0.0, 0.90)

    # Soft liquid normal shading (top-left glossy highlight + subtle bottom rim depth)
    gy, gx = np.gradient(np.clip(field, 0.0, 3.0))
    nlen = np.sqrt(gx * gx + gy * gy + 0.04)
    nx, ny = gx / nlen, gy / nlen
    spec = np.clip((-nx * 0.65 - ny * 0.75), 0.0, 1.0) ** 3 * body
    shade = np.clip((nx * 0.5 + ny * 0.8), 0.0, 1.0) * body

    if is_brown:
        R = 88.0  + 26.0 * rim + 52.0 * spec - 22.0 * shade - 14.0 * inner * 0.35
        G = 48.0  + 16.0 * rim + 36.0 * spec - 14.0 * shade - 10.0 * inner * 0.35
        B = 18.0  + 8.0  * rim + 20.0 * spec - 8.0  * shade - 5.0  * inner * 0.35
    else:
        R = 236.0 + 18.0 * spec - 14.0 * shade - 10.0 * vignette * 0.35
        G = 196.0 + 42.0 * spec - 22.0 * shade - 20.0 * vignette * 0.40
        B = 26.0  + 120.0 * spec - 10.0 * shade - 8.0 * vignette * 0.30

    rgba = np.zeros((H, W, 4), dtype=np.uint8)
    rgba[..., 0] = np.clip(R, 0, 255).astype(np.uint8)
    rgba[..., 1] = np.clip(G, 0, 255).astype(np.uint8)
    rgba[..., 2] = np.clip(B, 0, 255).astype(np.uint8)
    rgba[..., 3] = np.clip(alpha * 255.0, 0, 255).astype(np.uint8)
    write_png_rgba(path, rgba)
    print(f"Wrote {path} ({path.stat().st_size // 1024} KB, {W}x{H} RGBA)")


def main() -> None:
    root = Path(__file__).resolve().parent.parent
    fx_dir = root / "mods" / "BathroomNeeds" / "fx"
    make_splat_png(fx_dir / "splat_yellow.png", is_brown=False)
    make_splat_png(fx_dir / "splat_brown.png", is_brown=True)


if __name__ == "__main__":
    main()
