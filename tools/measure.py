#!/usr/bin/env python3
"""Метрика приймання: придушення крос-канального просочування.

Це ТЕСТ. Підганяти його під реалізацію заборонено (див. SPEC.md).

Модель слухача: кожне вухо чує свій канал + протилежний із затримкою D і ослабленням c.
Просочування = те, що у вусі не зі свого каналу. Міряємо RMS цього залишку
у смузі до 1.5 кГц, порівнюємо «без обробки» (g=0) і «з обробкою».
"""
import math
import os
import struct
import subprocess
import sys

SR = 48000
D = 12          # затримка крос-каналу в моделі слухача, семплів
C = 0.6         # ослаблення крос-каналу в моделі слухача
LP_HZ = 1500.0  # смуга, у якій міряємо
BIN = "build/transaur_offline"
G_TEST, DELAY_TEST, FC_TEST = 0.6, 12, 1200.0
MIN_DB = 10.0


def read_f32(path):
    with open(path, "rb") as f:
        data = f.read()
    n = len(data) // 4
    return list(struct.unpack("<%df" % n, data[: n * 4]))


def write_f32(path, s):
    with open(path, "wb") as f:
        f.write(struct.pack("<%df" % len(s), *s))


def run(inp, out, g, delay, fc):
    # hrir=off явно: міряємо саму крос-канальну мережу, а не дефолтний
    # просторовий режим (він тепер ms:spreadr, рішення власника).
    r = subprocess.run([BIN, inp, out, str(g), str(delay), str(fc), "off"],
                       capture_output=True, text=True)
    if r.returncode != 0:
        print("offline failed:", r.returncode, r.stderr)
        sys.exit(1)
    return read_f32(out)


def one_pole(x, fc):
    a = 1.0 - math.exp(-2.0 * math.pi * fc / SR)
    y, out = 0.0, []
    for v in x:
        y += a * (v - y)
        out.append(y)
    return out


def rms(x):
    if not x:
        return 0.0
    return math.sqrt(sum(v * v for v in x) / len(x))


def leakage(y, x):
    """RMS(e_L - x_L) у смузі LP_HZ, де e_L = y_L + C*delay(y_R, D)."""
    n = len(x) // 2
    d = []
    for i in range(D, n):
        yl = y[2 * i]
        yr_d = y[2 * (i - D) + 1]
        xl = x[2 * i]
        d.append(yl + C * yr_d - xl)
    return rms(one_pole(d, LP_HZ))


def main():
    if not os.path.exists(BIN):
        print("нема %s — спершу `make`" % BIN)
        return 2
    subs = ["build/fx_noise.f32", "build/fx_sweep.f32", "build/fx_music.f32"]
    db_sum, rows = 0.0, []
    for f in subs:
        if not os.path.exists(f):
            print("нема тестового сигналу %s — `make fixtures`" % f)
            return 2
        x = read_f32(f)
        base = leakage(run(f, "build/_base.f32", 0.0, DELAY_TEST, FC_TEST), x)
        proc = leakage(run(f, "build/_proc.f32", G_TEST, DELAY_TEST, FC_TEST), x)
        if proc <= 1e-12:
            db = 99.0
        else:
            db = 20.0 * math.log10(max(base, 1e-12) / proc)
        db_sum += db
        rows.append((os.path.basename(f), base, proc, db))

    print("%-16s %12s %12s %8s" % ("сигнал", "leak base", "leak proc", "дБ"))
    for name, b, p, db in rows:
        print("%-16s %12.6f %12.6f %8.2f" % (name, b, p, db))
    avg = db_sum / len(rows)
    print("\nсереднє придушення: %.2f дБ (поріг %.1f дБ)" % (avg, MIN_DB))
    if avg < MIN_DB:
        print("FAIL")
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
