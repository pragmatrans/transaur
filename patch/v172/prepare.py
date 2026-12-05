#!/usr/bin/env python3
"""v17.2 (варіант B): зробити transaur ЄДИНОЮ реалізацією типу `virtualizer`.
- у .xml прибираємо effectProxy virtualizer, а наш <effect> отримує uuid типу virtualizer
- у .conf прибираємо блок virtualizer, наш effect uuid -> той самий тип
Ідемпотентно, з бекапами .bak-<ts>.
"""
import pathlib
import re
import shutil
import sys
import time

VT = "d3467faa-acc7-4d34-acaf-0002a5d5c51b"          # SL_IID_VIRTUALIZER
IMPL = "7a1f0c2f-9b21-4c33-9a55-1e2b3c4d5e6f"
BASE = pathlib.Path("/mnt/src/aosp/vendor/lenovo/lapis/proprietary/vendor/etc/audio/sku_pineapple")
XML = BASE / "audio_effects.xml"
CONF = BASE / "audio_effects.conf"
ts = time.strftime("%Y%m%d-%H%M%S")


def drop_balanced(text, start_marker):
    """Видалити блок, що починається з start_marker і тримається на балансі {}."""
    i = text.find(start_marker)
    if i < 0:
        return text, False
    # початок рядка
    ls = text.rfind("\n", 0, i) + 1
    j = text.find("{", i)
    if j < 0:
        return text, False
    depth = 0
    k = j
    while k < len(text):
        if text[k] == "{":
            depth += 1
        elif text[k] == "}":
            depth -= 1
            if depth == 0:
                break
        k += 1
    # кінець рядка після блока
    le = text.find("\n", k)
    le = len(text) if le < 0 else le + 1
    return text[:ls] + text[le:], True


def drop_proxy(text):
    """Прибрати <effectProxy name="virtualizer" ...>…</effectProxy>."""
    m = re.search(r'[ \t]*<effectProxy name="virtualizer".*?</effectProxy>\s*\n', text, re.S)
    if not m:
        return text, False
    return text[:m.start()] + text[m.end():], True


xml = XML.read_text()
conf = CONF.read_text()

if f'uuid="{VT}"' in xml and "effectProxy name=\"virtualizer\"" not in xml and f"uuid {VT}" in conf:
    print("вже застосовано")
    sys.exit(0)

shutil.copyfile(XML, XML.with_suffix(f".xml.bak-{ts}"))
shutil.copyfile(CONF, CONF.with_suffix(f".conf.bak-{ts}"))

xml, d1 = drop_proxy(xml)
xml = xml.replace(f'<effect name="transaur" library="transaur" uuid="{IMPL}" />',
                  f'<effect name="transaur" library="transaur" uuid="{VT}" />')
XML.write_text(xml)

conf, d2 = drop_balanced(conf, "\n  virtualizer {")
conf = conf.replace(f"    library transaur\n    uuid {IMPL}", f"    library transaur\n    uuid {VT}")
CONF.write_text(conf)

print(f"xml proxy removed={d1}, conf block removed={d2}")
print("--- xml transaur:")
for ln in XML.read_text().splitlines():
    if "transaur" in ln:
        print("   ", ln.strip())
print("--- conf transaur (effects):")
inside = False
for ln in CONF.read_text().splitlines():
    if ln.strip() == "transaur {":
        inside = True
    if inside:
        print("   ", ln.strip())
        if ln.strip() == "}":
            inside = False
print("--- чи лишився proxy/virtualizer:")
print("   xml:", "effectProxy name=\"virtualizer\"" in XML.read_text())
print("   conf:", "\n  virtualizer {" in CONF.read_text())
