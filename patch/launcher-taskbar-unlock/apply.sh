#!/usr/bin/env bash
# Фікс CE-prefs у HermesTaskbarPrefs (падіння TouchInteractionService до розблокування).
# Ідемпотентний. Запускати на білд-хості з деревом; після нього — перезбірка Launcher3QuickStep.
#
#   AOSP=/mnt/src/aosp ./apply.sh
#
set -euo pipefail
AOSP="${AOSP:-/mnt/src/aosp}"
F="$AOSP/packages/apps/Launcher3/src/com/android/launcher3/HermesTaskbarPrefs.kt"
[ -f "$F" ] || { echo "!! немає $F" >&2; exit 1; }

if grep -q "private fun locked(context: Context)" "$F"; then
    echo "вже застосовано"
    exit 0
fi

python3 - "$F" <<'PY'
import sys, pathlib
p = pathlib.Path(sys.argv[1])
s = p.read_text(encoding="utf-8")
OLD = """    @JvmStatic
    fun prefs(context: Context): SharedPreferences =
            context.getSharedPreferences(LauncherFiles.SHARED_PREFERENCES_KEY, Context.MODE_PRIVATE)

    @JvmStatic
    fun pinnedCount(context: Context): Int =
            prefs(context).getInt(KEY_PINNED_COUNT, AUTO_PINNED).coerceIn(0, 12)

    @JvmStatic
    fun recentsEnabled(context: Context): Boolean =
            prefs(context).getBoolean(KEY_RECENTS_ENABLED, false)

    @JvmStatic
    fun recentsCount(context: Context): Int =
            prefs(context).getInt(KEY_RECENTS_COUNT, 4).coerceIn(1, 6)"""
NEW = """    /**
     * До першого розблокування сховище користувача (CE) недоступне: будь-який виклик
     * getSharedPreferences кидає IllegalStateException, і TouchInteractionService падає
     * ще до створення таскбара. Тому всі читачі, які можуть спрацювати в direct boot,
     * спершу перевіряють стан користувача й віддають дефолти.
     */
    private fun locked(context: Context): Boolean = !context.isUserUnlocked()

    @JvmStatic
    fun prefs(context: Context): SharedPreferences =
            context.getSharedPreferences(LauncherFiles.SHARED_PREFERENCES_KEY, Context.MODE_PRIVATE)

    @JvmStatic
    fun pinnedCount(context: Context): Int =
            if (locked(context)) AUTO_PINNED
            else prefs(context).getInt(KEY_PINNED_COUNT, AUTO_PINNED).coerceIn(0, 12)

    @JvmStatic
    fun recentsEnabled(context: Context): Boolean =
            !locked(context) && prefs(context).getBoolean(KEY_RECENTS_ENABLED, false)

    @JvmStatic
    fun recentsCount(context: Context): Int =
            if (locked(context)) 4
            else prefs(context).getInt(KEY_RECENTS_COUNT, 4).coerceIn(1, 6)"""
if "private fun locked(context: Context)" in s:
    print("вже застосовано"); sys.exit(0)
if s.count(OLD) != 1:
    print("!! якір не знайдено", file=sys.stderr); sys.exit(2)
p.write_text(s.replace(OLD, NEW, 1), encoding="utf-8")
print("застосовано")
PY
echo "== перевірка:"
grep -n "locked(context)" "$F" | head -3
echo "== наступне: перезбрати модуль (m Launcher3QuickStep) і переконатись, що в лог-виводі немає помилок."
