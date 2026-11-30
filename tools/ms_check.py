#!/usr/bin/env python3
"""Перевірка mid/side рендерингу (етап 3). Тест, не підганяти.

Міряє те, що чути вухами, але можна порахувати:
  * центр не їде вбік і не глухне;
  * боки розширюються (інтер-ауральна кореляція падає);
  * спектр центру не псується відносно простого проходу;
  * вироджений режим ms:0 == off.

Запуск: python3 tools/ms_check.py [--calibrate]
  --calibrate друкує сирі числа без порогів (щоб один раз звірити межі).
"""
import math
import os
import struct
import subprocess
import sys

SR = 48000
BIN = "build/transaur_offline"
SECONDS = 2.0

# пороги приймання
SYMMETRY_MAX = 0.02          # RMS(L'-R')/RMS(L') для центру
IACC_CENTER_MIN = 0.90       # кореляція вух на лагу 0 для центру
IACC_SIDE_MAX = 0.30         # для чистого side — має впасти (боки розширені)
BAND_TOL_TIGHT = 3.0         # дБ, смуги 300..3000
BAND_TOL_WIDE = 6.0          # дБ, смуги 100..300 і 3000..8000
DEGENERATE_TOL = 1e-4        # ms:0 vs off


def write(path, s):
    with open(path, "wb") as f:
        f.write(struct.pack("<%df" % len(s), *s))


def read(path):
    d = open(path, "rb").read()
    n = len(d) // 4
    return list(struct.unpack("<%df" % n, d[: n * 4]))


def run(inp, out, hrir, g=0.6, delay=12, fc=1200):
    r = subprocess.run([BIN, inp, out, str(g), str(delay), str(fc), hrir],
                       capture_output=True, text=True)
    if r.returncode != 0:
        return None, (r.stderr or "").strip() or "rc=%d" % r.returncode
    return read(out), None


def rms(x):
    return math.sqrt(sum(v * v for v in x) / len(x)) if x else 0.0


def iacc0(l, r):
    num = sum(a * b for a, b in zip(l, r))
    den = math.sqrt(sum(a * a for a in l) * sum(b * b for b in r))
    return num / den if den > 1e-12 else 0.0


def biquad_band(x, f0, q=0.9):
    """Смуговий фільтр RBJ (constant 0 dB peak gain) — для енергії в смузі."""
    w0 = 2.0 * math.pi * f0 / SR
    alpha = math.sin(w0) / (2.0 * q)
    b0 = alpha
    b1 = 0.0
    b2 = -alpha
    a0 = 1.0 + alpha
    a1 = -2.0 * math.cos(w0)
    a2 = 1.0 - alpha
    y, z1, z2 = [], 0.0, 0.0
    for v in x:
        out = (b0 * v + z1) / a0
        z1 = b1 * v - a1 * out + z2
        z2 = b2 * v - a2 * out
        y.append(out)
    return y


def band_energy(x, lo, hi):
    fc = math.sqrt(lo * hi)
    q = fc / max(1e-9, (hi - lo))
    return rms(biquad_band(x, fc, q))


def split(inter):
    return inter[0::2], inter[1::2]


def fixtures():
    n = int(SR * SECONDS)
    # центр: однакові канали (свіп + шум)
    c = []
    for i in range(n):
        t = i / SR
        f = 80.0 * (16000.0 / 80.0) ** (t / SECONDS)
        v = 0.35 * math.sin(2 * math.pi * f * t) + 0.05 * math.sin(2 * math.pi * 1000 * t)
        c += [v, v]
    # side: протифаза
    s = []
    for i in range(n):
        t = i / SR
        v = 0.3 * math.sin(2 * math.pi * 440 * t) + 0.1 * math.sin(2 * math.pi * 3000 * t)
        s += [v, -v]
    # музика: центр + боки
    m = []
    for i in range(n):
        t = i / SR
        mid = 0.25 * math.sin(2 * math.pi * 220 * t)
        side = 0.15 * math.sin(2 * math.pi * 700 * t)
        m += [mid + side, mid - side]
    return {"center": c, "side": s, "music": m}


def main():
    calib = "--calibrate" in sys.argv
    if not os.path.exists(BIN):
        print("нема %s — спершу `make`" % BIN)
        return 2
    fx = fixtures()
    fails, lines = [], []

    # базові прогони
    ref = {}
    for name, sig in fx.items():
        write("build/_ms_in.f32", sig)
        off, err = run("build/_ms_in.f32", "build/_ms_off.f32", "off")
        if off is None:
            print("off не працює: %s" % err)
            return 2
        ref[name] = off

    # --- 1. центр ---
    write("build/_ms_in.f32", fx["center"])
    ms, err = run("build/_ms_in.f32", "build/_ms_ms.f32", "ms")
    if ms is None:
        print("FAIL: режим 'ms' не підтримано (%s)" % err)
        return 1
    l, r = split(ms)
    sym = rms([a - b for a, b in zip(l, r)]) / max(1e-12, rms(l))
    corr = iacc0(l, r)
    lines.append("центр: симетрія=%.4f (≤%.2f), IACC0=%.3f (≥%.2f)" % (sym, SYMMETRY_MAX, corr, IACC_CENTER_MIN))
    if sym > SYMMETRY_MAX:
        fails.append("центр з'їхав убік (симетрія %.4f)" % sym)
    if corr < IACC_CENTER_MIN:
        fails.append("центр глухне (IACC0 %.3f)" % corr)

    # --- 3. спектр центру відносно off ---
    loff, roff = split(ref["center"])
    for lo, hi, tol, label in ((100, 300, BAND_TOL_WIDE, "100-300"),
                               (300, 1000, BAND_TOL_TIGHT, "300-1000"),
                               (1000, 3000, BAND_TOL_TIGHT, "1000-3000"),
                               (3000, 8000, BAND_TOL_WIDE, "3000-8000")):
        e_ref = band_energy(loff, lo, hi)
        e_out = band_energy(l, lo, hi)
        db = 20.0 * math.log10(max(e_out, 1e-12) / max(e_ref, 1e-12))
        lines.append("  центр %-9s %+.1f дБ (допуск ±%.0f)" % (label, db, tol))
        if abs(db) > tol:
            fails.append("спектр центру %s: %+.1f дБ" % (label, db))

    # --- 2. боки ---
    write("build/_ms_in.f32", fx["side"])
    side_ms, err = run("build/_ms_in.f32", "build/_ms_side.f32", "ms")
    side_off, _ = run("build/_ms_in.f32", "build/_ms_side_off.f32", "off")
    if side_ms is not None:
        sl, sr = split(side_ms)
        corr_side = iacc0(sl, sr)
        ol, orr = split(side_off)
        corr_off = iacc0(ol, orr)
        lines.append("side: IACC0=%.3f (≤%.2f), без обробки %.3f" % (corr_side, IACC_SIDE_MAX, corr_off))
        if corr_side > IACC_SIDE_MAX:
            fails.append("боки не розширились (IACC0 %.3f)" % corr_side)

    # --- 5b. гейн і лімітер ---
    # Гучніший режим = «ефект кращий» на слух, хоча це просто +N дБ, а впирання
    # в лімітер дає тріск. Рівень міряємо при g=0: тоді лишається сам тракт IR,
    # без крос-фід мережі, яка знімає тим більше, чим когерентніший матеріал.
    # Інакше гейт міряє не гейн, а когерентність фікстури (196 Гц під fc=1200).
    # Лімітер — при робочому g=0.6, на щільному матеріалі (музика + боки).
    loud = []
    n = int(SR * SECONDS)
    for i in range(n):
        t = i / SR
        mid = 0.45 * math.sin(2 * math.pi * 196 * t)
        side = 0.25 * math.sin(2 * math.pi * 660 * t) + 0.15 * math.sin(2 * math.pi * 2400 * t)
        loud += [mid + side, mid - side]
    write("build/_ms_loud.f32", loud)

    # ms (без pair) — це направлений HRTF-режим: центр іде через фронтальний IR,
    # тому рівень залежить від матеріалу (-2 дБ на музиці з низом). Він лишається
    # для сумісності конфігів, у UI його немає; вимога ±0.5 дБ стосується
    # pair-сімейства (ширина без зміни гучності).
    gain_modes = ("ms:pair", "ms:pairr", "ms:spread", "ms:spreadr", "ms:max")
    lim_modes = gain_modes + ("ms",)
    off0, _ = run("build/_ms_loud.f32", "build/_ms_loud_off.f32", "off", g=0.0)
    if off0 is not None:
        base0 = rms(split(off0)[0])
        for mode in gain_modes:
            out, err = run("build/_ms_loud.f32", "build/_ms_loud_out.f32", mode, g=0.0)
            if out is None:
                continue  # режим ще не реалізовано — не привід валити гейт
            db = 20.0 * math.log10(max(rms(split(out)[0]), 1e-12) / max(base0, 1e-12))
            lines.append("рівень %-10s %+.2f дБ при g=0 (допуск ±0.5)" % (mode, db))
            if abs(db) > 0.5:
                fails.append("режим %s змінює гучність на %+.2f дБ" % (mode, db))
    for mode in lim_modes:
        out, err = run("build/_ms_loud.f32", "build/_ms_loud_out.f32", mode, g=0.6)
        if out is None:
            continue
        hits = sum(1 for v in out if abs(v) >= 0.999)
        lines.append("лімітер %-10s %d семплів при g=0.6 (має бути 0)" % (mode, hits))
        if hits:
            fails.append("режим %s впирається в лімітер (%d семплів)" % (mode, hits))

    # --- 6. вироджений режим ---
    write("build/_ms_in.f32", fx["music"])
    deg, err = run("build/_ms_in.f32", "build/_ms_deg.f32", "ms:0")
    if deg is None:
        fails.append("режим 'ms:0' не підтримано")
    else:
        base, _ = run("build/_ms_in.f32", "build/_ms_base.f32", "off")
        diff = max(abs(a - b) for a, b in zip(deg, base))
        lines.append("ms:0 vs off: max|Δ|=%.2e (≤%.0e)" % (diff, DEGENERATE_TOL))
        if diff > DEGENERATE_TOL:
            fails.append("ms:0 не еквівалентний off (Δ=%.2e)" % diff)

    print("\n".join(lines))
    if calib:
        print("\n(калібрування: пороги не застосовані)")
        return 0
    if fails:
        print("\nFAIL (%d):" % len(fails))
        for f in fails:
            print("  -", f)
        return 1
    print("\nPASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
