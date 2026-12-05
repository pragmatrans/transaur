#!/usr/bin/env python3
"""v14: try/catch навколо читань HermesTaskbarPrefs — щоб CE-виняток не вбивав TouchInteractionService."""
import pathlib

p = pathlib.Path("/mnt/src/aosp/packages/apps/Launcher3/src/com/android/launcher3/HermesTaskbarPrefs.kt")
s = p.read_text()

if "catch (e: IllegalStateException)" in s:
    print("вже застосовано")
    raise SystemExit(0)

old_helpers = """    @JvmStatic
    fun pinnedCount(context: Context): Int =
            if (locked(context)) AUTO_PINNED
            else prefs(context).getInt(KEY_PINNED_COUNT, AUTO_PINNED).coerceIn(0, 12)

    @JvmStatic
    fun recentsEnabled(context: Context): Boolean =
            if (locked(context)) false
            else prefs(context).getBoolean(KEY_RECENTS_ENABLED, false)

    @JvmStatic
    fun recentsCount(context: Context): Int =
            if (locked(context)) 4
            else prefs(context).getInt(KEY_RECENTS_COUNT, 4).coerceIn(1, 6)"""

new_helpers = """    /**
     * Читання префіксів ніколи не має валити TouchInteractionService: під час раннього старту
     * сховище може бути ще не готове навіть після isUserUnlocked()==true (гонка з unlock).
     * Тому будь-який IllegalStateException перетворюється на дефолт.
     */
    @JvmStatic
    fun pinnedCount(context: Context): Int = try {
        if (locked(context)) AUTO_PINNED
        else prefs(context).getInt(KEY_PINNED_COUNT, AUTO_PINNED).coerceIn(0, 12)
    } catch (e: IllegalStateException) {
        AUTO_PINNED
    }

    @JvmStatic
    fun recentsEnabled(context: Context): Boolean = try {
        if (locked(context)) false
        else prefs(context).getBoolean(KEY_RECENTS_ENABLED, false)
    } catch (e: IllegalStateException) {
        false
    }

    @JvmStatic
    fun recentsCount(context: Context): Int = try {
        if (locked(context)) 4
        else prefs(context).getInt(KEY_RECENTS_COUNT, 4).coerceIn(1, 6)
    } catch (e: IllegalStateException) {
        4
    }"""

if old_helpers not in s:
    raise SystemExit("!! не знайдено очікуваний блок — перевір файл вручну")
p.write_text(s.replace(old_helpers, new_helpers))
print("try/catch додано")
