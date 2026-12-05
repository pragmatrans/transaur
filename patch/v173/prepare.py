#!/usr/bin/env python3
"""v17.3: (1) прибрати невалідні <stream type="movie|game"> (вони наші, Dolby не зачіпаємо),
(2) видати ua.pp.audioeq дозволи MODIFY_AUDIO_ROUTING + MODIFY_AUDIO_SETTINGS_PRIVILEGED,
     щоб застосунок створював ефект на session 0 так само, як це робить Dolby."""
import pathlib
import re
import sys

A = pathlib.Path("/mnt/src/aosp")
XML = A / "vendor/lenovo/lapis/proprietary/vendor/etc/audio/sku_pineapple/audio_effects.xml"
DEV = A / "device/lenovo/lapis"
MK = DEV / "device.mk"
PERM_DIR = DEV / "audioeq"
PERM = PERM_DIR / "privapp-permissions-ua.pp.audioeq.xml"

changed = []

# 1. прибрати стріми movie/game (лише наші блоки)
xml = XML.read_text()
for st in ("movie", "game"):
    pattern = re.compile(r'[ \t]*<stream type="%s">.*?</stream>\s*\n' % st, re.S)
    xml, n = pattern.subn("", xml)
    if n:
        changed.append(f"xml: видалено stream {st}")
XML.write_text(xml)

# 2. privapp-permissions для нашого застосунку
PERM_DIR.mkdir(parents=True, exist_ok=True)
PERM.write_text("""<?xml version="1.0" encoding="utf-8"?>
<!-- transaur: застосунок-еквалайзер створює системний ефект на session 0 (як Dolby),
     тому потребує routing-дозволів. Це НЕ SELinux: звичайний privapp-whitelist. -->
<permissions>
    <privapp-permissions package="ua.pp.audioeq">
        <permission name="android.permission.MODIFY_AUDIO_ROUTING"/>
        <permission name="android.permission.MODIFY_AUDIO_SETTINGS_PRIVILEGED"/>
    </privapp-permissions>
</permissions>
""")
changed.append("створено privapp-permissions-ua.pp.audioeq.xml")

# 3. підключити у device.mk
mk = MK.read_text()
if "privapp-permissions-ua.pp.audioeq.xml" not in mk:
    anchor = "    device/lenovo/lapis/launcher/privapp-permissions-launcher3-extra.xml:$(TARGET_COPY_OUT_SYSTEM_EXT)/etc/permissions/privapp-permissions-launcher3-extra.xml"
    if anchor not in mk:
        sys.exit("!! не знайдено анкер у device.mk")
    mk = mk.replace(
        anchor,
        anchor + " \\\n    device/lenovo/lapis/audioeq/privapp-permissions-ua.pp.audioeq.xml:$(TARGET_COPY_OUT_SYSTEM_EXT)/etc/permissions/privapp-permissions-ua.pp.audioeq.xml",
    )
    MK.write_text(mk)
    changed.append("device.mk: додано privapp-permissions для audioeq")

print("\n".join(changed) if changed else "нічого не змінено")

# контроль: Dolby-записи лишились
x = XML.read_text()
print("dap у xml:", x.count('name="dap"'), "| gamedap:", x.count('name="gamedap"'), "| stream movie/game:", x.count('type="movie"') + x.count('type="game"'))
