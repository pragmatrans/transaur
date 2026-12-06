#!/usr/bin/env python3
"""Впаяти «тихі» властивості логів у device.mk (v17.17).

Глобально лишаємо E (помилки видно), а шість перевірених джерел шуму глушимо
точково. Кожен рядок має причину — якщо колись знадобиться подивитись, що
там коїться, знімається однією командою (tools/logs.sh tag <Tag> I).
"""
import pathlib

MK = pathlib.Path("/mnt/src/aosp/device/lenovo/lapis/device.mk")

BLOCK = """
# Тихі логи: E глобально + точкові заглушки для перевіреного шуму.
#   VoiceSearchConfigProtoU — Google-застосунок у циклі парсить конфіг (~2600 рядків/8 с)
#   ANDR-PERF-GLUELAYER     — Qualcomm perf HAL, спамить E кожні кілька мс
#   BTAudioLeAudioAIDL      — BT LE Audio, помилки на кожному скануванні
#   KeyMasterHalDevice      — keystore ret -28 (немає слота), шум із заводу
#   Finsky                  — Play Store, мережеві помилки в офлайні
#   msys                    — системний помічник, дублює ті самі E
# Зняти точково: adb shell setprop persist.log.tag.<Tag> I
PRODUCT_PROPERTY_OVERRIDES += \\
    persist.log.tag.VoiceSearchConfigProtoU=S \\
    persist.log.tag.ANDR-PERF-GLUELAYER=S \\
    persist.log.tag.BTAudioLeAudioAIDL=W \\
    persist.log.tag.KeyMasterHalDevice=W \\
    persist.log.tag.Finsky=W \\
    persist.log.tag.msys=W
"""

s = MK.read_text()
if "persist.log.tag.VoiceSearchConfigProtoU" in s:
    print("вже є")
else:
    MK.write_text(s.rstrip("\n") + "\n" + BLOCK)
    print("додано заглушки тегів у device.mk")
