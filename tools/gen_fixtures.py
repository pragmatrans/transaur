#!/usr/bin/env python3
"""Генерує тестові стерео-сигнали (raw float32, 48 кГц) у build/.

Без зовнішніх залежностей: тільки stdlib.
"""
import math
import os
import random
import struct

SR = 48000
SECONDS = 3.0
OUT = "build"


def write_f32(path, samples):
    with open(path, "wb") as f:
        f.write(struct.pack("<%df" % len(samples), *samples))


def gen_noise(n, seed):
    rnd = random.Random(seed)
    return [rnd.uniform(-1.0, 1.0) for _ in range(n)]


def lowpass_loop(sig, alpha):
    out, y = [], 0.0
    for x in sig:
        y += alpha * (x - y)
        out.append(y)
    return out


def main():
    os.makedirs(OUT, exist_ok=True)
    n = int(SR * SECONDS)

    # 1) рожевий шум (через каскад one-pole), два незалежні канали
    l = lowpass_loop(lowpass_loop(gen_noise(n, 1), 0.12), 0.12)
    r = lowpass_loop(lowpass_loop(gen_noise(n, 2), 0.12), 0.12)
    peak = max(max(abs(v) for v in l), max(abs(v) for v in r)) or 1.0
    s = []
    for a, b in zip(l, r):
        s += [a / peak * 0.5, b / peak * 0.5]
    write_f32(os.path.join(OUT, "fx_noise.f32"), s)

    # 2) логарифмічний свіп 40 Гц → 16 кГц, лівий і правий у протифазі
    s = []
    f0, f1 = 40.0, 16000.0
    k = math.log(f1 / f0)
    for i in range(n):
        t = i / SR
        ph = 2.0 * math.pi * f0 * (math.exp(k * t / SECONDS) - 1.0) / (k / SECONDS)
        v = 0.4 * math.sin(ph)
        s += [v, -v]
    write_f32(os.path.join(OUT, "fx_sweep.f32"), s)

    # 3) «музика»: кілька тонів + шум, канали частково корельовані
    s = []
    tones = [(110.0, 0.25), (220.0, 0.20), (440.0, 0.15), (880.0, 0.10), (1760.0, 0.08)]
    nz = gen_noise(n, 7)
    for i in range(n):
        t = i / SR
        common = sum(a * math.sin(2 * math.pi * f * t) for f, a in tones)
        left = common + 0.08 * nz[i]
        right = common * 0.9 + 0.08 * nz[n - i - 1]
        s += [max(-1.0, min(1.0, left)), max(-1.0, min(1.0, right))]
    write_f32(os.path.join(OUT, "fx_music.f32"), s)

    print("fixtures: fx_noise.f32 fx_sweep.f32 fx_music.f32 (%d кадрів, %.1f с)" % (n, SECONDS))


if __name__ == "__main__":
    main()
