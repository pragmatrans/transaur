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

say() { printf '  %s\n' "$*"; }
die() { printf '!! %s\n' "$*" >&2; exit 1; }

[ -d "$AOSP" ] || die "нема дерева AOSP: $AOSP (задай AOSP=...)"
[ -f "$AOSP/$DEVICE/device.mk" ] || die "нема $AOSP/$DEVICE/device.mk"
FX="$AOSP/$VENDOR/proprietary/vendor/etc/audio/sku_pineapple/audio_effects.xml"
[ -f "$FX" ] || FX="$AOSP/$VENDOR/vendor/etc/audio/sku_pineapple/audio_effects.xml"
[ -f "$FX" ] || die "нема audio_effects.xml у $VENDOR"

echo "== перевірка стану"
if grep -q "libtransaur" "$FX"; then
    say "audio_effects.xml: вже зареєстровано"
    FX_DONE=1
else
    say "audio_effects.xml: треба додати"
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
rsync -a --delete --exclude .git --exclude build --exclude 'effect/stubs' \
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
if [ "$MK_DONE" = 0 ]; then
    python3 - "$AOSP/$DEVICE/device.mk" <<'PY'
import sys
p = sys.argv[1]
s = open(p, encoding="utf-8").read()
anchor = "    LunarisDolby\n"
if "libtransaur" not in s:
    assert anchor in s, "немає якоря LunarisDolby у device.mk"
    s = s.replace(anchor, anchor +
        "\n# Transaural crossfeed: власний системний ефект просторовості (external/transaur)\n"
        "PRODUCT_PACKAGES += \\\n    libtransaur\n", 1)
    open(p, "w", encoding="utf-8").write(s)
PY
    grep -q "libtransaur" "$AOSP/$DEVICE/device.mk" || die "не вдалось оновити device.mk"
    say "PRODUCT_PACKAGES += libtransaur"
fi

echo "== прибираємо LunarisDolby (UI-обгортка Dolby, на цьому порі інертна)"
MK="$AOSP/$DEVICE/device.mk"
if grep -q "# transaur: LunarisDolby вимкнено" "$MK"; then
    say "LunarisDolby: вже вимкнено"
elif ! grep -q "    LunarisDolby" "$MK"; then
    say "LunarisDolby: у device.mk не згадується — нічого робити"
else
    python3 - "$MK" <<'PYX'
import sys
p = sys.argv[1]
s = open(p, encoding="utf-8").read()
old = """PRODUCT_PACKAGES += \\
    LunarisDolby"""
new = """# transaur: LunarisDolby вимкнено (UI-обгортка інертна; DAP-бекенд лишається).
# Повернути: розкоментувати два рядки нижче й перезібрати.
# PRODUCT_PACKAGES += \\
#     LunarisDolby"""
assert old in s, "немає блоку LunarisDolby"
open(p, "w", encoding="utf-8").write(s.replace(old, new, 1))
PYX
    grep -q "# transaur: LunarisDolby вимкнено" "$MK" \
        && say "LunarisDolby: закоментовано (DAP-бекенд не чіпали)" \
        || say "УВАГА: не вдалось закоментувати LunarisDolby — зроби вручну"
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
if ! grep -q "ua.pp.audioeq" "$SEAPP" 2>/dev/null; then
    cat "$HERE/../../rom/sepolicy/seapp_contexts.fragment" >> "$SEAPP"
    say "seapp_contexts: додано домен transaur_app"
else
    say "seapp_contexts: вже є"
fi

# конфіг + init + політика для конфігу
mkdir -p "$AOSP/$DEVICE/transaur/init" "$AOSP/$DEVICE/transaur/conf" "$AOSP/$DEVICE/sepolicy/vendor"
cp "$HERE/../../rom/init/transaur.rc"  "$AOSP/$DEVICE/transaur/init/transaur.rc"
cp "$HERE/../../rom/conf/transaur.conf" "$AOSP/$DEVICE/transaur/conf/transaur.conf"
cp "$HERE/../../rom/sepolicy/transaur_conf.te" "$AOSP/$DEVICE/sepolicy/vendor/transaur_conf.te"
FC="$AOSP/$DEVICE/sepolicy/vendor/file_contexts"
if ! grep -q "transaur_conf_file" "$FC" 2>/dev/null; then
    cat "$HERE/../../rom/sepolicy/file_contexts.fragment" >> "$FC"
    say "file_contexts: додано transaur_conf_file"
else
    say "file_contexts: вже є"
fi

MK="$AOSP/$DEVICE/device.mk"
if ! grep -q "transaur/conf/transaur.conf" "$MK"; then
    python3 - "$MK" <<'PYX'
import sys
p = sys.argv[1]
s = open(p, encoding="utf-8").read()
anchor = "    libtransaur\n"
add = """
# transaur: конфіг ефекту (init створює /data/vendor/transaur.conf) + init-скрипт
PRODUCT_COPY_FILES += \\
    $(LOCAL_PATH)/transaur/conf/transaur.conf:$(TARGET_COPY_OUT_VENDOR)/etc/transaur.conf \\
    $(LOCAL_PATH)/transaur/init/transaur.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/transaur.rc
"""
if anchor in s and "transaur/conf/transaur.conf" not in s:
    s = s.replace(anchor, anchor + add, 1)
    open(p, "w", encoding="utf-8").write(s)
PYX
    grep -q "transaur/conf/transaur.conf" "$MK" && say "PRODUCT_COPY_FILES: конфіг + init додано" || say "УВАГА: не вдалось додати PRODUCT_COPY_FILES"
else
    say "PRODUCT_COPY_FILES: вже є"
fi

if [ -n "${EQU_APK:-}" ] && [ -f "${EQU_APK:-}" ]; then
    MK="$AOSP/$DEVICE/device.mk"
    if ! grep -q "    audioeq" "$MK"; then
        python3 - "$MK" <<'PYX'
import sys
p = sys.argv[1]
s = open(p, encoding="utf-8").read()
old = "    libtransaur\n"
new = "    libtransaur \\\n    audioeq\n"
if old in s and "    audioeq\n" not in s:
    s = s.replace(old, new, 1)
    open(p, "w", encoding="utf-8").write(s)
PYX
        grep -q "    audioeq" "$MK" && say "PRODUCT_PACKAGES += audioeq" || say "УВАГА: не вдалось додати audioeq"
    else
        say "device.mk: audioeq вже є"
    fi
fi

echo
echo "== готово. Далі:"
echo "   m libtransaur && ls -l \$OUT/vendor/lib64/soundfx/libtransaur.so"
echo "   readelf -d \$(find \$OUT -name libtransaur.so | head -1) | grep NEEDED"
echo "   повна збірка OTA → прошивка → dumpsys media.audio_flinger | grep -i transaur"
