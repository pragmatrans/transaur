#!/usr/bin/env python3
"""Тест безпеки: ефект не має права розганяти сигнал або видавати NaN.

Це окремий тест від measure.py (той міряє якість гасіння). Тут — фізична безпека:
рекурсивна мережа з короткою затримкою і великим g має резонанс із підсиленням
до 1/(1-g), тобто при g=0.9 — до 10 разів. Такий ефект у навушниках/динаміках
неприпустимий: це різкий струм у вуха.

Правила:
  * будь-який вхід у [-1, 1] -> |вихід| <= 1.0 (жорсткий лімітер у ядрі);
  * жодних NaN/Inf;
  * при g == 0 вихід байт-у-байт дорівнює входу.
"""
import itertools
import math
import os
import struct
import subprocess
import sys

BIN = "build/transaur_offline"
G_VALUES = [0.4, 0.6, 0.9]
DELAYS = [4, 12, 32]
FCS = [300.0, 1200.0, 3000.0]
HRIR_SPECS = ["0:0", "90:0", "180:0", "270:30", "auto", "ms", "ms:180"]


def write(path, s):
    with open(path, "wb") as f:
        f.write(struct.pack("<%df" % len(s), *s))


def read(path):
    data = open(path, "rb").read()
    n = len(data) // 4
    return list(struct.unpack("<%df" % n, data[: n * 4]))


def run(inp, out, g, d, fc, hrir=None):
    args = [BIN, inp, out, str(g), str(d), str(fc)]
    if hrir is not None:
        args.append(hrir)
    r = subprocess.run(args, capture_output=True, text=True)
    if r.returncode != 0:
        print("offline failed:", r.stderr)
        sys.exit(1)
    return read(out)


def signals(n=9600):
    yield "silence", [0.0] * (n * 2)
    yield "alternating", [0.95 if i % 2 else -0.95 for i in range(n * 2)]
    yield "square1k", [0.9 * (1.0 if math.sin(2 * math.pi * 1000 * (i // 2) / 48000) > 0 else -1.0)
                       for i in range(n * 2)]
    yield "impulse", [1.0 if i % 480 == 0 else 0.0 for i in range(n * 2)]
    import random
    rnd = random.Random(3)
    yield "noise", [rnd.uniform(-1.0, 1.0) for _ in range(n * 2)]


def main():
    if not os.path.exists(BIN):
        print("нема %s — спершу `make`" % BIN)
        return 2

    fails = []

    # 1) g == 0 мусить бути тотожним (hrir=off явно: дефолт тепер ms:spreadr,
    #    а тотожність перевіряємо для самого ядра мережі)
    x = [0.5, -0.5, 0.25, -0.25] * 500
    write("build/_id_in.f32", x)
    y = run("build/_id_in.f32", "build/_id_out.f32", 0.0, 12, 1200.0, "off")
    if y != x:
        fails.append("g=0 не є тотожним перетворенням")

    # 2) жодного підсилення понад 1.0 і жодних NaN
    worst = (0.0, "")
    for name, sig in signals():
        write("build/_st_in.f32", sig)
        for g, d, fc in itertools.product(G_VALUES, DELAYS, FCS):
            out = run("build/_st_in.f32", "build/_st_out.f32", g, d, fc, "off")
            if any(v != v or v in (float("inf"), float("-inf")) for v in out):
                fails.append("NaN/Inf: %s g=%.1f d=%d fc=%.0f" % (name, g, d, fc))
                continue
            m = max(abs(v) for v in out) if out else 0.0
            if m > worst[0]:
                worst = (m, "%s g=%.1f d=%d fc=%.0f" % (name, g, d, fc))
            if m > 1.0:
                fails.append("підсилення %.2f > 1.0: %s g=%.1f d=%d fc=%.0f" % (m, name, g, d, fc))

    # 3) те саме з увімкненим HRIR-шаром: згортка додає ще один шлях до розгону,
    #    а лімітер стоїть ПІСЛЯ неї, тому перевіряємо всі напрямки й auto.
    for name, sig in signals():
        write("build/_st_in.f32", sig)
        for spec, g, d, fc in itertools.product(HRIR_SPECS, [0.6, 0.9], [4, 12], [300.0, 3000.0]):
            out = run("build/_st_in.f32", "build/_st_out.f32", g, d, fc, spec)
            if any(v != v or v in (float("inf"), float("-inf")) for v in out):
                fails.append("NaN/Inf: %s hrir=%s g=%.1f d=%d fc=%.0f" % (name, spec, g, d, fc))
                continue
            m = max(abs(v) for v in out) if out else 0.0
            if m > worst[0]:
                worst = (m, "%s hrir=%s g=%.1f d=%d fc=%.0f" % (name, spec, g, d, fc))
            if m > 1.0:
                fails.append("підсилення %.2f > 1.0: %s hrir=%s g=%.1f d=%d fc=%.0f" % (
                    m, name, spec, g, d, fc))
    print("найгучніший вихід: %.3f (%s)" % (worst[0], worst[1]))
    if fails:
        print("\nFAIL (%d):" % len(fails))
        for f in fails[:10]:
            print("  -", f)
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
