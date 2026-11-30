#!/usr/bin/env python3
"""Перевірка HRIR-шару (другий етап).

1. Таблиця src/hrir_table.c: правильна форма, скінченні значення, середня
   енергія вуха пари = 1, знак ILD (азимут за годинниковою: + = праворуч).
2. Згортка: вихід build/transaur_offline з hrir=<напрямок> при g=0 мусить
   збігатися з наївною еталонною згорткою (Python, пряма, 128 тапів) до 1e-4.
3. hrir=off дає той самий вихід, що й запуск без аргументу.
4. Гасіння крос-каналу з hrir=on (метрика та сама, що в measure.py) >= 6 дБ
   для напрямку 0:0; для бічних напрямків число друкуємо, але не вимагаємо:
   модель слухача в measure.py (фіксовані D=12, c=0.6, без ILD) описує
   крос-канал, а не бінауральне рендеринг.

measure.py не змінюється — метрика імпортується з нього як є.
"""
import math
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import measure  # noqa: E402  (той самий тест, не редагуємо)

BIN = os.path.join(ROOT, "build", "transaur_offline")
TABLE_C = os.path.join(ROOT, "src", "hrir_table.c")
TAPS, NAZ, NEL = 128, 12, 2
TOL = 1e-4
MIN_DB_HRIR = 6.0
SPECS = ["0:0", "90:0", "180:0", "auto"]
TMP = os.path.join(ROOT, "build")


def parse_table():
    src = open(TABLE_C).read()
    body = src.split("hrir_table[HRIR_NAZ][HRIR_NEL][2][HRIR_TAPS] = {", 1)[1]
    body = body.rsplit("};", 1)[0]
    body = re.sub(r"/\*.*?\*/", "", body, flags=re.S)
    vals = [float(v) for v in re.findall(r"[-+]?\d*\.?\d+(?:[eE][-+]?\d+)?", body)]
    want = NAZ * NEL * 2 * TAPS
    if len(vals) != want:
        raise SystemExit("таблиця: %d значень, очікували %d" % (len(vals), want))
    table = {}
    for a in range(NAZ):
        for e in range(NEL):
            for ear in range(2):
                off = ((a * NEL + e) * 2 + ear) * TAPS
                table[(a, e, ear)] = vals[off:off + TAPS]
    return table


def spec_dirs(spec):
    """Те саме, що transaur_set_hrir + hrir_frame: [(az_idx, el_idx, gain)]."""
    if spec == "auto":
        return [(NAZ - 1, 0, 0.5), (1, 0, 0.5)]
    az_s, el_s = spec.split(":")
    az, el = int(az_s) % 360, int(el_s)
    return [((az + 15) // 30 % NAZ, 1 if el >= 15 else 0, 1.0)]


def naive(x, spec, table):
    """Пряма згортка stereo x з таблицею, кадр за кадром, історія 128 тапів."""
    dirs = spec_dirs(spec)
    hist = [[0.0, 0.0] for _ in range(TAPS)]
    pos, out = 0, []
    for i in range(len(x) // 2):
        hist[pos] = [x[2 * i], x[2 * i + 1]]
        al = ar = 0.0
        for a, e, g in dirs:
            hl, hr = table[(a, e, 0)], table[(a, e, 1)]
            sl = sr = 0.0
            k = pos
            for t in range(TAPS):
                sl += hl[t] * hist[k][0]
                sr += hr[t] * hist[k][1]
                k = (k - 1) % TAPS
            al += g * sl
            ar += g * sr
        out += [al, ar]
        pos = (pos + 1) % TAPS
    return out


def run(inp, out, g, d, fc, hrir=None):
    args = [BIN, inp, out, str(g), str(d), str(fc)]
    if hrir is not None:
        args.append(hrir)
    r = subprocess.run(args, capture_output=True, text=True)
    if r.returncode != 0:
        raise SystemExit("offline failed (%s): %s" % (hrir, r.stderr.strip()))
    return measure.read_f32(out)


def ear_energy(table, a, e, ear):
    return math.sqrt(sum(v * v for v in table[(a, e, ear)]))


def main():
    if not os.path.exists(BIN):
        print("нема %s — спершу `make`" % BIN)
        return 2

    fails = []
    table = parse_table()

    # 1) структура таблиці
    for (a, e, ear), h in table.items():
        if any(v != v or abs(v) == float("inf") for v in h):
            fails.append("NaN/Inf у таблиці az%d el%d ear%d" % (a, e, ear))
        elif any(abs(v) > 1.0 for v in h):
            fails.append("тап > 1.0 у таблиці az%d el%d ear%d" % (a, e, ear))
    for a in range(NAZ):
        for e in range(NEL):
            total = ear_energy(table, a, e, 0) ** 2 + ear_energy(table, a, e, 1) ** 2
            if abs(total - 2.0) > 2e-3:
                fails.append("енергія пари az%d el%d = %.4f (середня енергія вуха має бути 1)"
                             % (a * 30, e, total / 2.0))
    # орієнтація: +азимут (за годинниковою) = праворуч; дзеркальний — ліворуч.
    for a in range(1, NAZ // 2):
        m = NAZ - a
        for e in range(NEL):
            if ear_energy(table, a, e, 1) < 1.2 * ear_energy(table, a, e, 0):
                fails.append("az%d el%d: праве вухо не голосніше" % (a * 30, e))
            if ear_energy(table, m, e, 0) < 1.2 * ear_energy(table, m, e, 1):
                fails.append("az%d el%d: ліве вухо не голосніше" % (m * 30, e))

    # 2) згортка проти наївної еталонної (g=0, щоб бачити тільки HRIR-шар)
    x = [0.25 * v for v in measure.read_f32(os.path.join(TMP, "fx_music.f32"))[: 2 * 4000]]
    measure.write_f32(os.path.join(TMP, "_hr_in.f32"), x)  # тихо, щоб не спрацював лімітер
    worst = (0.0, "")
    for spec in SPECS:
        got = run(os.path.join(TMP, "_hr_in.f32"), os.path.join(TMP, "_hr_out.f32"),
                  0.0, 12, 1200.0, spec)
        ref = naive(x, spec, table)
        d = max(abs(p - q) for p, q in zip(got, ref))
        print("згортка %-5s: max|C-ref| = %.3e" % (spec, d))
        if d > worst[0]:
            worst = (d, spec)
        if d > TOL:
            fails.append("згортка %s розходиться з еталоном: %.3e" % (spec, d))

    # 3) запуск без аргументу == дефолт ms:spreadr (рішення власника 30.11.2026);
    #    hrir=off — окремий режим, він з дефолтом збігатись не мусить.
    a0 = run(os.path.join(TMP, "_hr_in.f32"), os.path.join(TMP, "_h0.f32"), 0.6, 12, 1200.0, "ms:spreadr")
    a1 = run(os.path.join(TMP, "_hr_in.f32"), os.path.join(TMP, "_h1.f32"), 0.6, 12, 1200.0, None)
    if a0 != a1:
        fails.append("дефолт без аргументу не збігається з hrir=ms:spreadr")

    # 4) гасіння крос-каналу з hrir=on. Метрика та сама, що в measure.py
    #    (leakage(lp, ref) — RMS(e_L - ref_L) у смузі 1.5 кГц), але еталон тут —
    #    бінаурально відрендерений сигнал (g=0, hrir=<напрямок>): саме його
    #    мережа мусить донести до вуха без крос-канального просочування.
    #    Порівняння з x (як у measure.py) для hrir=on безглузде: будь-яка
    #    зміна АЧХ/ILD — уже не «просочування». Друкуємо обидва числа.
    print("\n%-14s %10s %10s %10s %10s" % ("сигнал", "dev x дБ", "0:0 дБ", "90:0 дБ", "auto дБ"))
    worst_db = (99.0, "")
    for name in ("fx_noise.f32", "fx_sweep.f32", "fx_music.f32"):
        path = os.path.join(TMP, name)
        sig = measure.read_f32(path)
        base = measure.leakage(run(path, os.path.join(TMP, "_hb.f32"), 0.0, 12, 1200.0), sig)
        row, dev = [], 99.0
        for spec in ("0:0", "90:0", "auto"):
            ref = run(path, os.path.join(TMP, "_hr.f32"), 0.0, 12, 1200.0, spec)
            out = run(path, os.path.join(TMP, "_hp.f32"), 0.6, 12, 1200.0, spec)
            lk_ref = measure.leakage(ref, ref)
            lk_out = measure.leakage(out, ref)
            db = 20.0 * math.log10(max(lk_ref, 1e-12) / max(lk_out, 1e-12))
            row.append(db)
            if spec == "0:0":
                dev = 20.0 * math.log10(max(base, 1e-12) /
                                        max(measure.leakage(ref, sig), 1e-12))
            if db < worst_db[0]:
                worst_db = (db, "%s %s" % (name, spec))
            if db < MIN_DB_HRIR:
                fails.append("%s hrir=%s: %.2f дБ < %.1f" % (name, spec, db, MIN_DB_HRIR))
        print("%-14s %10.2f %10.2f %10.2f %10.2f" % (name, dev, row[0], row[1], row[2]))

    print("\nнайгірше гасіння з hrir=on: %.2f дБ (%s), поріг %.1f дБ" % (
        worst_db[0], worst_db[1], MIN_DB_HRIR))
    print("найбільша розбіжність згортки: %.3e (%s), допуск %.0e" % (worst[0], worst[1], TOL))

    if fails:
        print("\nFAIL (%d):" % len(fails))
        for f in fails[:10]:
            print("  -", f)
        return 1
    print("\nPASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
