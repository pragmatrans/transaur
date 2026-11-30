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

echo
echo "== готово. Далі:"
echo "   m libtransaur && ls -l \$OUT/vendor/lib64/soundfx/libtransaur.so"
echo "   readelf -d \$(find \$OUT -name libtransaur.so | head -1) | grep NEEDED"
echo "   повна збірка OTA → прошивка → dumpsys media.audio_flinger | grep -i transaur"
