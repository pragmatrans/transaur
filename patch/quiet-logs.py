#!/usr/bin/env python3
"""Патчі «тихої» збірки: менше логів, менше avc, менше запису у флеш."""
import pathlib
import sys

DEV = pathlib.Path("/mnt/src/aosp/device/lenovo/lapis")
MK = DEV / "device.mk"
RC = DEV / "transaur/init/transaur.rc"

PROPS = """
# Тихі логи: лишаємо тільки ERROR+ (фільтр спрацьовує на записі, економлячи CPU),
# менший розмір кільцевих буферів, без persistent-логу.
PRODUCT_PROPERTY_OVERRIDES += \\
    persist.log.tag=E \\
    persist.logd.size=1M \\
    persist.logd.logpersistd=off
"""

PRINTK = """
# Ядро: лише помилки/попередження в kmsg (менше шуму і запису).
on boot
    write /proc/sys/kernel/printk "3 4 1 7"
"""

changed = []

if "persist.log.tag=E" not in MK.read_text():
    with MK.open("a") as f:
        f.write(PROPS)
    changed.append("device.mk: log.tag=E, logd.size=1M")

if RC.exists() and "kernel/printk" not in RC.read_text():
    with RC.open("a") as f:
        f.write(PRINTK)
    changed.append("transaur.rc: printk 3 4 1 7")
elif not RC.exists():
    changed.append("УВАГА: transaur.rc не знайдено: %s" % RC)

print("; ".join(changed) if changed else "усе вже є")
