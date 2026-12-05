#!/usr/bin/env python3
"""v13: (1) transaur.rc -> /data/misc/audio, (2) device.mk ставить rc у vendor/etc/init,
(3) зняти Launcher3QuickStep з OVERRIDES, щоб наш лончер потрапляв в образ."""
import pathlib
import re
import sys

A = pathlib.Path("/mnt/src/aosp")
dev = A / "device/lenovo/lapis"
changes = []

# 1. transaur.rc — правильний шлях + власник
rc = dev / "transaur/init/transaur.rc"
new_rc = """# Конфіг системного ефекту transaur.
# Ефект читає /data/misc/audio/transaur.conf (каталог audioserver), а якщо файлу немає —
# падає на /vendor/etc/transaur.conf. Тут створюємо runtime-копію з дефолтами.
# Права 0660 media:audio: писати може audioserver; застосунок — лише через політику.
on post-fs-data
    mkdir /data/misc/audio 0770 media audio
    copy /vendor/etc/transaur.conf /data/misc/audio/transaur.conf media audio 0660
    restorecon /data/misc/audio/transaur.conf
"""
rc.write_text(new_rc)
changes.append(f"transaur.rc -> {rc}")

# 2. device.mk — додати PRODUCT_COPY_FILES для rc
mk = dev / "device.mk"
s = mk.read_text()
if "transaur/init/transaur.rc" not in s:
    s = s.replace(
        "    $(LOCAL_PATH)/transaur/conf/transaur.conf:$(TARGET_COPY_OUT_VENDOR)/etc/transaur.conf",
        "    $(LOCAL_PATH)/transaur/conf/transaur.conf:$(TARGET_COPY_OUT_VENDOR)/etc/transaur.conf \\\n"
        "    $(LOCAL_PATH)/transaur/init/transaur.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/transaur.rc",
    )
    mk.write_text(s)
    changes.append("device.mk: додано transaur.rc у PRODUCT_COPY_FILES")
else:
    changes.append("device.mk: rc вже є")

# 3. блоб Pixel Launcher не має перекривати наш Launcher3QuickStep
for name in ("proprietary-files_tablet.txt", "proprietary-files.txt"):
    f = A / "vendor/pixel/launcher" / name
    if not f.exists():
        continue
    t = f.read_text()
    before = t
    t = t.replace(
        "OVERRIDES=Launcher3,Launcher3QuickStep,TrebuchetQuickStep,NexusLauncherRelease",
        "OVERRIDES=Launcher3,TrebuchetQuickStep,NexusLauncherRelease",
    ).replace(
        "OVERRIDES=Launcher3,Launcher3QuickStep,TrebuchetQuickStep",
        "OVERRIDES=Launcher3,TrebuchetQuickStep",
    )
    if t != before:
        f.write_text(t)
        changes.append(f"{name}: Launcher3QuickStep знято з OVERRIDES")
    else:
        changes.append(f"{name}: без змін")

print("\n".join(changes))
