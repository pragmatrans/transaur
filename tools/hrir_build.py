#!/usr/bin/env python3
"""Генерує src/hrir_table.c з публічного HRIR-набору SADIE II (D1, штучна голова).

Джерело: "SADIE II Database" v2.2, The Audio Lab, University of York.
  https://zenodo.org/records/12092466  (файл D1.zip, WAV 48K/24bit)
Ліцензія: Apache License 2.0 (див. LICENSE.txt у записі Zenodo).

Скрипт НЕ входить у `make test` і не потрібен для збірки: таблиця вже закомічена.
Запускати лише для регенерації таблиці (потрібен zip з набором, не в репо):

  python3 tools/hrir_build.py --zip /path/to/D1.zip

Що робить: бере 12 азимутів (0..330 крок 30°) x 2 висоти (0°, 30°), знімає
спільну для пари затримку поширення, обрізає IR до 128 тапів із косинусним
згасанням, нормує пару (L+R) до одиничної енергії, пише static const float
масив у src/hrir_table.c. Тільки stdlib.
"""
import argparse
import math
import os
import struct
import sys
import zipfile

SR = 48000
TAPS = 128
FADE = 16                 # тапів косинусного згасання в кінці
AZIMUTHS = list(range(0, 360, 30))
ELEVATIONS = [0, 30]
ZIP_DIR = "D1/D1_HRIR_WAV/48K_24bit"
OUT = os.path.join("src", "hrir_table.c")


def read_wav24(blob):
    """Мінімальний розбір PCM WAV 24-bit stereo (SADIE II)."""
    if blob[:4] != b"RIFF" or blob[8:12] != b"WAVE":
        raise ValueError("not a WAV")
    pos, fmt, data = 12, None, None
    while pos + 8 <= len(blob):
        cid = blob[pos:pos + 4]
        size = struct.unpack("<I", blob[pos + 4:pos + 8])[0]
        body = blob[pos + 8:pos + 8 + size]
        if cid == b"fmt ":
            fmt = struct.unpack("<HHIIHH", body[:16])
        elif cid == b"data":
            data = body
        pos += 8 + size + (size & 1)
    if fmt is None or data is None:
        raise ValueError("no fmt/data chunk")
    _, channels, rate, _, _, bits = fmt
    if channels != 2 or bits != 24 or rate != SR:
        raise ValueError("unexpected format: %dch %dbit %dHz" % (channels, bits, rate))
    frames = len(data) // 6
    left, right = [], []
    for i in range(frames):
        o = i * 6
        for ch, dst in ((0, left), (1, right)):
            v = data[o + ch * 3] | (data[o + ch * 3 + 1] << 8) | (data[o + ch * 3 + 2] << 16)
            if v & 0x800000:
                v -= 0x1000000
            dst.append(v / 8388608.0)
    return left, right


def name_for(az, el):
    def f(x):
        return ("%d,0" % x) if abs(x - round(x)) < 1e-9 else ("%.1f" % x).replace(".", ",")
    return "%s/azi_%s_ele_%s.wav" % (ZIP_DIR, f(az), f(el))


def cfloat(v):
    s = "%.9g" % v
    if "." not in s and "e" not in s:
        s += ".0"
    return s + "f"


def condense(ir, start):
    """Обрізати до TAPS із косинусним згасанням на останніх FADE тапах."""
    h = (ir[start:] + [0.0] * TAPS)[:TAPS]
    n = TAPS - FADE
    for i in range(FADE):
        h[n + i] *= 0.5 * (1.0 + math.cos(math.pi * (i + 1) / FADE))
    return h


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--zip", required=True, help="D1.zip з Zenodo (SADIE II)")
    args = ap.parse_args()

    rows = []
    with zipfile.ZipFile(args.zip) as z:
        names = set(z.namelist())
        for el in ELEVATIONS:
            for az in AZIMUTHS:
                src_az = (-az) % 360   # SADIE: азимут проти годинникової, 0° спереду
                n = name_for(src_az, el)
                if n not in names:
                    print("нема в наборі:", n, file=sys.stderr)
                    return 1
                hl_raw, hr_raw = read_wav24(z.read(n))
                # Зняти спільну для пари затримку поширення (~2 мс): інакше в
                # перших 128 тапах сама тишина. ITD пари зберігається.
                pk = max(max(abs(v) for v in hl_raw), max(abs(v) for v in hr_raw)) or 1.0
                thr = 0.05 * pk
                onset = min(i for i in range(len(hl_raw))
                            if abs(hl_raw[i]) > thr or abs(hr_raw[i]) > thr)
                start = max(0, onset - 2)
                hl, hr = condense(hl_raw, start), condense(hr_raw, start)
                e = math.sqrt((sum(v * v for v in hl) + sum(v * v for v in hr)) / 2.0) or 1.0
                hl = [v / e for v in hl]
                hr = [v / e for v in hr]
                rows.append((az, el, hl, hr))
                pl = max(range(TAPS), key=lambda i: abs(hl[i]))
                pr = max(range(TAPS), key=lambda i: abs(hr[i]))
                print("az%3d el%3d: start=%3d peakL@%3d peakR@%3d ITD=%+3d" % (
                    az, el, start, pl, pr, pr - pl))

    with open(OUT, "w") as f:
        f.write(HEADER)
        f.write("\nconst float hrir_table[HRIR_NAZ][HRIR_NEL][2][HRIR_TAPS] = {\n")
        table = {(az, el): (hl, hr) for az, el, hl, hr in rows}
        for az in AZIMUTHS:
            f.write("    { /* az %d */\n" % az)
            for el in ELEVATIONS:
                hl, hr = table[(az, el)]
                f.write("      { /* el %d */\n" % el)
                for ear in (hl, hr):
                    f.write("        {\n           ")
                    for i, v in enumerate(ear):
                        if i and i % 6 == 0:
                            f.write("\n           ")
                        f.write("%s, " % cfloat(v))
                    f.write("\n        },\n")
                f.write("      },\n")
            f.write("    },\n")
        f.write("};\n")
    print("written", OUT, "(%d напрямків)" % len(rows))
    return 0


HEADER = """/* Згенеровано tools/hrir_build.py — НЕ редагувати руками.
 *
 * Джерело IR: SADIE II Database v2.2 (The Audio Lab, University of York, UK),
 *   https://zenodo.org/records/12092466 — файл D1.zip, WAV 48 кГц / 24 біт,
 *   суб'єкт D1 (штучна голова, KEMAR-клас).
 * Ліцензія набору: Apache License 2.0 (повний текст — LICENSE.txt у записі Zenodo).
 * Зміни: 12 азимутів (0..330 крок 30°) x 2 висоти (0°, 30°), знято спільну для
 *   пари затримку поширення, обрізано до 128 тапів із косинусним згасанням,
 *   середню енергію двох вух пари нормовано до 1 (ILD збережено). Азимути SADIE (проти годинникової)
 *   перераховано у наші (за годинниковою).
 * Азимут — за годинниковою стрілкою від «спереду»: +90° = праворуч.
 */
#include "hrir_table.h"

"""


if __name__ == "__main__":
    sys.exit(main())
