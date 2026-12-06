#!/usr/bin/env python3
"""Заміна uuid ефекту transaur у конфігах HAL на implementation uuid.

Причина: framework шукає ефект за полем descriptor.uuid (не type), тому
uuid у audio_effects.xml/.conf мусить дорівнювати kImpl.
"""
import pathlib
import sys

OLD = "d3467faa-acc7-4d34-acaf-0002a5d5c51b"
NEW = "7a1f0c2f-9b21-4c33-9a55-1e2b3c4d5e6f"

base = pathlib.Path("/mnt/src/aosp/vendor/lenovo/lapis/proprietary/vendor/etc/audio/sku_pineapple")
targets = [base / "audio_effects.xml", base / "audio_effects.conf"]

total = 0
for f in targets:
    if not f.exists():
        print("НЕМА:", f)
        continue
    s = f.read_text()
    n = s.count(OLD)
    if n:
        f.write_text(s.replace(OLD, NEW))
    total += n
    print(f"{f.name}: замінено {n}, лишилось старих {f.read_text().count(OLD)}, нових {f.read_text().count(NEW)}")

print("усього замінено:", total)
sys.exit(0 if total else 1)
