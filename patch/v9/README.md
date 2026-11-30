# v9: патч інтеграції transaur

Готовий до застосування на білд-хості. Усе, що нижче, перевірено локально на макеті дерева
(справжні `device.mk` і `audio_effects.xml` з репо `lenovo-sm8650`): патч застосовується,
XML лишається валідним, повторний прогін нічого не дублює.

## Що змінюється

| Файл | Зміна |
|---|---|
| `external/transaur/` | новий каталог: ядро DSP + обгортка ефекту + `Android.bp` |
| `vendor/lenovo/TB520FU/proprietary/vendor/etc/audio/sku_pineapple/audio_effects.xml` | `+<library name="transaur" path="libtransaur.so"/>` і `+<effect name="transaur" uuid="7a1f0c2f-9b21-4c33-9a55-1e2b3c4d5e6f"/>` |
| `device/lenovo/TB520FU/device.mk` | `PRODUCT_PACKAGES += libtransaur audioeq`; `PRODUCT_COPY_FILES` для конфігу й init; блок `LunarisDolby` закоментовано |
| `device/lenovo/TB520FU/audioeq/` | наш застосунок як `priv-app` (prebuilt, `presigned`) — щоб керувати ефектом без adb |
| `device/lenovo/TB520FU/sepolicy/vendor/` | `transaur_app.te` (домен застосунку), `transaur_conf.te` (тип файлу), `file_contexts`, `seapp_contexts` |
| `device/lenovo/TB520FU/transaur/` | `transaur.rc` (створює `/data/vendor/transaur.conf` при старті) + дефолтний конфіг |

Діфи для ручного застосування: `audio_effects.xml.diff`, `device.mk.diff`.

## Як застосувати

На білд-хості, з кореня дерева:

```bash
cd <patch/v9>
AOSP=/mnt/src/aosp EQU_APK=/path/to/app-debug.apk ./apply.sh   # застосувати
AOSP=/mnt/src/aosp ./apply.sh --check                          # перевірити стан
```

`EQU_APK` — APK нашого еквалайзера з CI (`eq-apk` артефакт). Без нього ефект поставиться,
але керувати можна буде лише через adb.

`apply.sh` ідемпотентний: якщо вже застосовано — просто скаже це й вийде.

## Перевірка перед повною збіркою

```bash
m libtransaur
ls -l $OUT/vendor/lib64/soundfx/libtransaur.so
readelf -d $OUT/vendor/lib64/soundfx/libtransaur.so | grep NEEDED   # liblog, libcutils, libc, libm
grep -c transaur $OUT/vendor/etc/audio/sku_pineapple/audio_effects.xml   # має бути 2
ls -l $OUT/system_ext/priv-app/audioeq/audioeq.apk
ls -l $OUT/vendor/etc/transaur.conf $OUT/vendor/etc/init/transaur.rc
# політика: у дереві мають з'явитись
grep -r transaur_app $OUT/../device/lenovo/TB520FU/sepolicy/vendor/ | head -2
```

## Після прошивки

```bash
adb shell dumpsys media.audio_flinger | grep -i transaur   # ефект у ланцюжку
# увімкнути/змінити силу (root):
adb root && adb shell "echo 'g=0.6 delay=12 fc=1200' > /data/vendor/transaur.conf; \
  chown media:audio /data/vendor/transaur.conf; chmod 660 /data/vendor/transaur.conf; \
  restorecon /data/vendor/transaur.conf"
# A/B без рестарту: g=0 (вимкнено) ↔ g=0.6
```

Очікування на слух: сцена виходить за межі корпусу, низькі «ширшають», центр не злипається.
Якщо стало порожньо/дзвінко — зменшити `g` до 0.4, потім 0.3.

## Відкат

LunarisDolby повертається розкоментуванням двох рядків у `device.mk` (у файлі лишився
маркер `# transaur: LunarisDolby вимкнено`).

```bash
git checkout -- device/lenovo/TB520FU/device.mk \
  vendor/lenovo/TB520FU/proprietary/vendor/etc/audio/sku_pineapple/audio_effects.xml
rm -rf external/transaur
```
