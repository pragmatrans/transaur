#!/usr/bin/env bash
# Застосовує патч transaur до дерева AOSP. Запускати НА БІЛД-ХОСТІ, з кореня дерева.
#
#   ./apply.sh            — застосувати (ідемпотентно)
#   ./apply.sh --check    — лише перевірити, чи вже застосовано
#
# Нічого не комітить і не збирає. Після успіху — див. README (крок «збірка»).
set -euo pipefail

AOSP="${AOSP:-/mnt/src/aosp}"
DEVICE="${DEVICE:-device/lenovo/TB520FU}"
VENDOR="${VENDOR:-vendor/lenovo/TB520FU}"
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC_REPO="${SRC_REPO:-$HERE/../..}"          # корінь репо transaur
CHECK=0
[ "${1:-}" = "--check" ] && CHECK=1
NO_DOLBY=0
for arg in "$@"; do [ "$arg" = "--no-dolby-ui" ] && NO_DOLBY=1; done

say() { printf '  %s\n' "$*"; }
die() { printf '!! %s\n' "$*" >&2; exit 1; }

[ -d "$AOSP" ] || die "нема дерева AOSP: $AOSP (задай AOSP=...)"
[ -f "$AOSP/$DEVICE/device.mk" ] || die "нема $AOSP/$DEVICE/device.mk"
FX="$AOSP/$VENDOR/proprietary/vendor/etc/audio/sku_pineapple/audio_effects.xml"
[ -f "$FX" ] || FX="$AOSP/$VENDOR/vendor/etc/audio/sku_pineapple/audio_effects.xml"
[ -f "$FX" ] || die "нема audio_effects.xml у $VENDOR"

echo "== перевірка стану"
# «Готово» = є І library, І effect. Інакше після збою посередині (вставили library,
# effect не вставили) повторний запуск бачив би «вже зареєстровано» і лишав файл напівпатченим.
if grep -q "libtransaur" "$FX" && grep -q 'uuid="7a1f0c2f' "$FX"; then
    say "audio_effects.xml: вже зареєстровано"
    FX_DONE=1
else
    say "audio_effects.xml: треба додати (або дозаповнити)"
    FX_DONE=0
fi
if grep -q "libtransaur" "$AOSP/$DEVICE/device.mk"; then
    say "device.mk: вже є libtransaur"
    MK_DONE=1
else
    say "device.mk: треба додати"
    MK_DONE=0
fi
if grep -q "libaudioeq\|audioeq" "$AOSP/$DEVICE/device.mk"; then say "device.mk: audioeq є"; APP_DONE=1; else say "device.mk: audioeq немає"; APP_DONE=0; fi
if [ -f "$AOSP/$DEVICE/sepolicy/vendor/transaur_app.te" ]; then say "sepolicy: transaur_app.te є"; POL_DONE=1; else say "sepolicy: немає"; POL_DONE=0; fi
if [ "$CHECK" = 1 ]; then
    [ "$FX_DONE" = 1 ] && [ "$MK_DONE" = 1 ] && echo "== усе застосовано" || echo "== НЕ застосовано повністю"
    exit 0
fi

echo "== код у дерево"
mkdir -p "$AOSP/external/transaur"
# rom/ НЕ копіюємо: його вміст їде окремо в device tree. Інакше Soong підхоплює
# external/transaur/rom/audioeq/Android.bp і падає — там android_app_import шукає
# audioeq.apk поруч із собою (знайдено на реальній збірці 01.12).
rsync -a --delete --exclude .git --exclude build --exclude 'effect/stubs' \
      --exclude 'rom' --exclude 'patch' --exclude 'tools' --exclude '.github' \
      "$SRC_REPO/" "$AOSP/external/transaur/"
say "external/transaur: $(du -sh "$AOSP/external/transaur" | cut -f1)"

echo "== патч audio_effects.xml"
if [ "$FX_DONE" = 0 ]; then
    python3 - "$FX" <<'PY'
import sys
p = sys.argv[1]
s = open(p, encoding="utf-8").read()
if "libtransaur" not in s:
    s = s.replace(
        '        <library name="gamedap" path="libswgamedap.so"/>',
        '        <library name="gamedap" path="libswgamedap.so"/>\n'
        '        <!--TRANSAUR-->\n'
        '        <library name="transaur" path="libtransaur.so"/>', 1)
if 'uuid="7a1f0c2f' not in s:
    s = s.replace(
        '<effect name="gamedap" library="gamedap" uuid="3783c334-d3a0-4d13-874f-0032e5fb80e2" />',
        '<effect name="gamedap" library="gamedap" uuid="3783c334-d3a0-4d13-874f-0032e5fb80e2" />\n'
        '        <effect name="transaur" library="transaur" '
        'uuid="7a1f0c2f-9b21-4c33-9a55-1e2b3c4d5e6f" />', 1)
open(p, "w", encoding="utf-8").write(s)
PY
    grep -q "libtransaur" "$FX" || die "не вдалось вставити library"
    grep -q 'uuid="7a1f0c2f' "$FX" || die "не вдалось вставити effect"
    say "вставлено library + effect"
fi

echo "== патч device.mk"
# Без якорів: PRODUCT_PACKAGES/PRODUCT_COPY_FILES — накопичувальні, порядок не важливий.
# Раніше чіплялись за рядок "    LunarisDolby", і якби в дереві він стояв не останнім,
# патч падав би на assert — або, гірше, тихо не додавав пакет. Тепер — один блок у кінець.
MK="$AOSP/$DEVICE/device.mk"
# УВАГА: якщо на дереві застосовувалась ДО-маркерна версія цього патчу, у device.mk могли
# лишитись «сирітські» рядки (PRODUCT_PACKAGES += \\ / PRODUCT_COPY_FILES += \\) без вмісту —
# їх треба прибрати вручну один раз. Далі блок переписується цілком.
# Блок delimit-нутий маркерами, щоб повторний прогін його ПЕРЕПИСУВАВ, а не лишав стару версію
# (перший варіант містив init.rc — і після переїзду конфігу в /data/misc він валив init-верифікатор).
python3 - "$MK" "${EQU_APK:-}" <<'PYX'
import sys
mk, apk = sys.argv[1], (sys.argv[2] if len(sys.argv) > 2 else "")
lines = open(mk, encoding="utf-8").read().splitlines()
out, skip = [], False
for l in lines:
    if l.strip() == "# >>> transaur":
        skip = True
        continue
    if l.strip() == "# <<< transaur":
        skip = False
        continue
    if not skip:
        out.append(l)
pkgs = ["libtransaur"] + (["audioeq"] if apk else [])
block = ["", "# >>> transaur", "# (керується apply.sh з репо transaur — не редагувати вручну)",
         "PRODUCT_PACKAGES += \\"] + ["    %s%s" % (x, " \\" if i < len(pkgs) - 1 else "")
                                        for i, x in enumerate(pkgs)] + [
         "",
         "PRODUCT_COPY_FILES += \\",
         "    $(LOCAL_PATH)/transaur/conf/transaur.conf:$(TARGET_COPY_OUT_VENDOR)/etc/transaur.conf",
         "# <<< transaur"]
while out and not out[-1].strip():
    out.pop()
open(mk, "w", encoding="utf-8").write("\n".join(out + block) + "\n")
PYX
grep -q "libtransaur" "$MK" || die "не вдалось оновити device.mk"
say "device.mk: блок transaur переписано"

echo "== LunarisDolby"
# За замовчуванням НЕ чіпаємо: це лише UI-обгортка Dolby, вона нічого не ламає, а будь-яка
# зміна списку пакетів — зайвий ризик для прошивки. Прибрати можна явно: --no-dolby-ui
MK="$AOSP/$DEVICE/device.mk"
if [ "$NO_DOLBY" = 0 ]; then
    say "LunarisDolby: лишаємо (щоб прибрати — ./apply.sh --no-dolby-ui)"
elif grep -q "# transaur: LunarisDolby вимкнено" "$MK"; then
    say "LunarisDolby: вже вимкнено"
else
    python3 - "$MK" <<'PYX'
import sys
p = sys.argv[1]
s = open(p, encoding="utf-8").read()
old = "PRODUCT_PACKAGES += \\\n    LunarisDolby"
if old not in s:
    print("SKIP: LunarisDolby не останній у списку — пакет лишено (це безпечно)")
    raise SystemExit(0)
new = ("# transaur: LunarisDolby вимкнено (UI-обгортка інертна; DAP-бекенд лишається).\n"
       "# Повернути: розкоментувати два рядки нижче й перезібрати.\n"
       "# PRODUCT_PACKAGES += \\\n#     LunarisDolby")
open(p, "w", encoding="utf-8").write(s.replace(old, new, 1))
PYX
    grep -q "# transaur: LunarisDolby вимкнено" "$MK" \
        && say "LunarisDolby: закоментовано (DAP-бекенд не чіпали)" \
        || say "LunarisDolby: лишено — блок не останній (безпечно)"
fi

echo "== застосунок у збірку + SELinux-політика"
if [ -z "${EQU_APK:-}" ] || [ ! -f "${EQU_APK:-}" ]; then
    say "EQU_APK не заданий — застосунок НЕ додано (ефект працюватиме, але керувати можна лише через adb)"
else
    mkdir -p "$AOSP/$DEVICE/audioeq"
    cp "$HERE/../../rom/audioeq/Android.bp" "$AOSP/$DEVICE/audioeq/Android.bp"
    cp "$EQU_APK" "$AOSP/$DEVICE/audioeq/audioeq.apk"
    say "audioeq.apk: $(du -h "$AOSP/$DEVICE/audioeq/audioeq.apk" | cut -f1)"
fi

mkdir -p "$AOSP/$DEVICE/sepolicy/vendor"
cp "$HERE/../../rom/sepolicy/transaur_app.te" "$AOSP/$DEVICE/sepolicy/vendor/transaur_app.te"
SEAPP="$AOSP/$DEVICE/sepolicy/vendor/seapp_contexts"
# Ідемпотентно І оновлювано: якщо рядок для нашого пакета вже є, але відрізняється
# від фрагмента (напр. seinfo=untrusted_app замість isPrivApp=true) — переписуємо його.
# Інакше стара версія тихо лишалась у дереві, і політика не застосовувалась.
FRAG="$HERE/../../rom/sepolicy/seapp_contexts.fragment"
if grep -q "ua.pp.audioeq" "$SEAPP" 2>/dev/null; then
    if diff -q <(grep "ua.pp.audioeq" "$SEAPP") "$FRAG" >/dev/null 2>&1; then
        say "seapp_contexts: вже є (збігається)"
    else
        python3 - "$SEAPP" "$FRAG" <<'PYX'
import sys
dst, frag = sys.argv[1], sys.argv[2]
lines = [l for l in open(dst, encoding="utf-8").read().splitlines() if "ua.pp.audioeq" not in l]
lines += [l for l in open(frag, encoding="utf-8").read().splitlines() if l.strip()]
open(dst, "w", encoding="utf-8").write("\n".join(lines) + "\n")
PYX
        say "seapp_contexts: оновлено (було застаріле)"
    fi
else
    cat "$FRAG" >> "$SEAPP"
    say "seapp_contexts: додано домен transaur_app"
fi

# конфіг + init + політика для конфігу
mkdir -p "$AOSP/$DEVICE/transaur/init" "$AOSP/$DEVICE/transaur/conf" "$AOSP/$DEVICE/sepolicy/vendor"
cp "$HERE/../../rom/init/transaur.rc"  "$AOSP/$DEVICE/transaur/init/transaur.rc"
cp "$HERE/../../rom/conf/transaur.conf" "$AOSP/$DEVICE/transaur/conf/transaur.conf"
# transaur_conf.te більше не потрібен: конфіг живе в /data/misc/audio з типом audio_data_file
FC="$AOSP/$DEVICE/sepolicy/vendor/file_contexts"
if grep -q "transaur_conf_file" "$FC" 2>/dev/null; then
    python3 - "$FC" <<'PYX'
import sys
p = sys.argv[1]
keep = [l for l in open(p, encoding="utf-8").read().splitlines() if "transaur_conf_file" not in l]
open(p, "w", encoding="utf-8").write("\n".join(keep) + "\n")
PYX
    say "file_contexts: прибрано застарілий transaur_conf_file"
fi
rm -f "$AOSP/$DEVICE/sepolicy/vendor/transaur_conf.te"

echo
echo "== готово. Далі:"
echo "   m libtransaur && ls -l \$OUT/vendor/lib64/soundfx/libtransaur.so"
echo "   readelf -d \$(find \$OUT -name libtransaur.so | head -1) | grep NEEDED"
echo "   повна збірка OTA → прошивка → dumpsys media.audio_flinger | grep -i transaur"
