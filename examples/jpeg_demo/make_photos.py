#!/usr/bin/env python3
"""
The two pictures of the demo, a landscape drawn by numbers, so that the demo carries no photo of anyone: a sky, a sun,
clouds, three ridges of mountains, a lake that mirrors them and grass in front. The same scene at two sizes:

- main/landscape.jpg, 320x240, quality 85, as a camera of a board gives a frame;
- main/large.jpg, 1280x960, quality 80, larger than the screen four times each way, as a photo on a card.

Both 4:2:0. Needs Pillow and numpy; run it after changing the scene.
"""
import os

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))


def noise(w, h, scale, octaves, seed):
    """Smooth noise of a few octaves, 0 to 1, the same picture at any size: scale is in parts of the width."""
    rng = np.random.default_rng(seed)
    out = np.zeros((h, w))
    amp, total = 1.0, 0.0
    for o in range(octaves):
        cells = max(2, int(round(scale * (2**o)))) + 1
        grid = rng.random((cells, cells))
        ys = np.linspace(0, cells - 1.001, h)
        xs = np.linspace(0, (cells - 1.001), w)
        y0, x0 = ys.astype(int), xs.astype(int)
        fy, fx = ys - y0, xs - x0
        fy, fx = fy * fy * (3 - 2 * fy), fx * fx * (3 - 2 * fx)
        a = grid[y0][:, x0]
        b = grid[y0][:, x0 + 1]
        c = grid[y0 + 1][:, x0]
        d = grid[y0 + 1][:, x0 + 1]
        top = a + (b - a) * fx[None, :]
        bottom = c + (d - c) * fx[None, :]
        out += amp * (top + (bottom - top) * fy[:, None])
        total += amp
        amp *= 0.5
    return out / total


def ridge(w, scale, octaves, seed):
    """The height of a ridge along the width, 0 to 1."""
    return noise(w, 2, scale, octaves, seed)[0]


def landscape(w, h):
    y = np.linspace(0, 1, h)[:, None] * np.ones((1, w))
    x = np.ones((h, 1)) * np.linspace(0, 1, w)[None, :]
    aspect = w / h
    horizon = 0.62
    img = np.zeros((h, w, 3))

    # the sky: deep blue above, warm near the horizon
    t = np.clip(y / horizon, 0, 1)[..., None] ** 1.4
    img[:] = (1 - t) * np.array([0.10, 0.24, 0.55]) + t * np.array([0.98, 0.70, 0.45])
    # the sun and its glow
    sx, sy = 0.70, 0.30
    d = np.sqrt(((x - sx) * aspect) ** 2 + (y - sy) ** 2)
    img += (np.exp(-(d / 0.16) ** 2) * 0.5)[..., None] * np.array([1.0, 0.75, 0.4])
    img = np.where((d < 0.04)[..., None], np.array([1.0, 0.97, 0.85]), img)
    # clouds, thin and torn, lit from below
    c = noise(w, h, 4, 7, 11)
    c = np.clip((c - 0.5) * 4, 0, 1) * np.clip(1 - y / 0.5, 0, 1)
    img = img * (1 - c[..., None] * 0.85) + c[..., None] * 0.85 * np.array([1.0, 0.88, 0.80])

    # three ridges, sharp peaks; the far one pale with snow, the near one dark with forest
    layers = [
        (0.44, 0.20, 3, np.array([0.55, 0.58, 0.72]), 21, True),
        (0.52, 0.14, 5, np.array([0.33, 0.38, 0.50]), 22, False),
        (0.60, 0.10, 8, np.array([0.13, 0.22, 0.17]), 23, False),
    ]
    for base, height, scale, color, seed, snow in layers:
        r = ridge(w, scale, 7, seed)
        r = 1 - np.abs(2 * r - 1)  # peaks, not hills
        top = base - height * r
        mask = (y >= top[None, :]) & (y < horizon)
        rock = noise(w, h, scale * 8, 6, seed + 100)
        light = 0.75 + 0.55 * (rock - 0.5) + 0.25 * np.clip(1 - np.abs(x - sx) * 1.5, 0, 1)
        col = color * light[..., None]
        if snow:
            s_ = (y < (top + 0.035)[None, :]) & (rock > 0.45)
            col = np.where(s_[..., None], np.array([0.92, 0.92, 0.97]) * light[..., None], col)
        img = np.where(mask[..., None], col, img)

    # pines on the left shore
    rng = np.random.default_rng(5)
    for _ in range(26):
        px = rng.uniform(0.0, 0.32)
        ph = rng.uniform(0.06, 0.14)
        foot = horizon + rng.uniform(-0.004, 0.004)
        half = ph * 0.22 / aspect
        inside = (y <= foot) & (y >= foot - ph) & (np.abs(x - px) <= half * (y - (foot - ph)) / ph)
        shade = 0.07 + 0.05 * rng.random()
        img = np.where(inside[..., None], np.array([shade, shade * 1.8, shade * 1.2]), img)

    # the lake: the picture above mirrored, darker, broken by ripples, with the road of the sun on it
    rows = np.arange(h)
    above = np.clip((2 * horizon * h - rows - 1).astype(int), 0, h - 1)
    ripple = noise(w, h, 60, 3, 31) - 0.5
    shift = (ripple * 0.02 * w).astype(int)
    cols = np.clip(np.arange(w)[None, :] + shift, 0, w - 1)
    mirrored = img[above[:, None] * np.ones((1, w), dtype=int), cols]
    water = mirrored * 0.60 + np.array([0.02, 0.05, 0.09])
    road = np.exp(-((x - sx) * aspect / (0.03 + 0.12 * (y - horizon))) ** 2) * np.clip(ripple * 4 + 0.3, 0, 1)
    water += road[..., None] * np.array([0.9, 0.7, 0.4]) * 0.8
    img = np.where((y >= horizon)[..., None], water, img)

    # grass in front, on a slope, and a few flowers
    edge = 0.88 - 0.07 * x[0] + 0.04 * (ridge(w, 8, 4, 41) - 0.5)
    grass = noise(w, h, 90, 3, 42)
    g = np.array([0.20, 0.36, 0.10]) * (0.55 + 0.9 * grass[..., None])
    flowers = (rng.random((h, w)) > 0.996)
    g = np.where(flowers[..., None], np.array([0.95, 0.85, 0.25]), g)
    img = np.where((y >= edge[None, :])[..., None], g, img)

    return Image.fromarray((np.clip(img, 0, 1) * 255).astype(np.uint8))


def main():
    big = landscape(1280, 960)
    big.save(os.path.join(HERE, "main", "large.jpg"), quality=80, subsampling=2, optimize=True)
    big.resize((320, 240), Image.LANCZOS).save(os.path.join(HERE, "main", "landscape.jpg"), quality=85, subsampling=2, optimize=True)


if __name__ == "__main__":
    main()
