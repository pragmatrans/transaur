#!/usr/bin/env bash
# Фікс краху TouchInteractionService до першого розблокування (v8: панель не реєструвалась).
#
# Причина: конструктор TaskbarManagerImpl реєструє LauncherPrefs.addListener(TASKBAR_PINNING),
# а addListener одразу ЧИТАЄ prefs. Prefs лежать у CE-сховищі (ключ користувача), недоступному
# до першого unlock → виняток → сервіс падає → системі нема з чого малювати панель.
#
# Лікування: реєструвати слухача лише коли mUserUnlocked == true, і повторно — в onUserUnlocked().
# Жодного try/catch і жодного вимкнення directBootAware (це вбило б і панель, і recents).
#
#   AOSP=/mnt/src/aosp ./apply.sh
set -uo pipefail
AOSP="${AOSP:-/mnt/src/aosp}"
F="$AOSP/packages/apps/Launcher3/quickstep/src/com/android/launcher3/taskbar/TaskbarManagerImpl.java"
[ -f "$F" ] || { echo "нема $F"; exit 2; }
grep -q "registerPinningListener" "$F" && { echo "вже застосовано"; exit 0; }

python3 - "$F" <<'PY'
import sys
p = sys.argv[1]
s = open(p, encoding="utf-8").read()

s = s.replace(
    "    private final PostUnlockObject<InvariantDeviceProfile> mUnlockedIDP;",
    "    // Слухач налаштувань панелі реєструємо ЛИШЕ після розблокування: addListener\n"
    "    // одразу читає CE-prefs, а до першого unlock вони недоступні (crash у TIS.onCreate).\n"
    "    private final LauncherPrefs mLauncherPrefs;\n"
    "    private final ThreadSafeRunnableList mCleanupTasks;\n"
    "    private final LauncherPrefChangeListener mPinningListener;\n"
    "    private boolean mPinningListenerRegistered;\n"
    "    private final PostUnlockObject<InvariantDeviceProfile> mUnlockedIDP;", 1)

old = """        LauncherPrefChangeListener prefChangeListener = key -> {
            if (TASKBAR_PINNING_KEY.equals(key)) {
                getTaskbarUiThread().execute(this::recreateTaskbars);
            }
        };
        launcherPrefs.addListener(
                prefChangeListener,
                TASKBAR_PINNING,
                TASKBAR_PINNING_IN_DESKTOP_MODE);

        cleanupTasks.addCloseable(getTaskbarUiThread(), () -> launcherPrefs.removeListener(
                prefChangeListener,
                TASKBAR_PINNING, TASKBAR_PINNING_IN_DESKTOP_MODE));"""
new = """        mLauncherPrefs = launcherPrefs;
        mCleanupTasks = cleanupTasks;
        mPinningListener = key -> {
            if (TASKBAR_PINNING_KEY.equals(key)) {
                getTaskbarUiThread().execute(this::recreateTaskbars);
            }
        };
        if (mUserUnlocked) {
            registerPinningListener();
        }"""
assert old in s, "не знайдено блок реєстрації слухача"
s = s.replace(old, new, 1)

helper = """
    /** Реєструє слухач TASKBAR_PINNING. Лише коли CE-prefs доступні (після unlock). */
    private void registerPinningListener() {
        if (mPinningListenerRegistered) {
            return;
        }
        mPinningListenerRegistered = true;
        mLauncherPrefs.addListener(
                mPinningListener, TASKBAR_PINNING, TASKBAR_PINNING_IN_DESKTOP_MODE);
        mCleanupTasks.addCloseable(getTaskbarUiThread(), () -> {
            mLauncherPrefs.removeListener(
                    mPinningListener, TASKBAR_PINNING, TASKBAR_PINNING_IN_DESKTOP_MODE);
            mPinningListenerRegistered = false;
        });
    }
"""
i = s.index("    private void onUserUnlocked() {")
s = s[:i] + helper + "\n" + s[i:]

s = s.replace(
    """    private void onUserUnlocked() {
        mPrimaryResource.debugMsg("onUserUnlocked");
        mUserUnlocked = true;""",
    """    private void onUserUnlocked() {
        mPrimaryResource.debugMsg("onUserUnlocked");
        mUserUnlocked = true;
        registerPinningListener();   // тепер CE-prefs доступні""", 1)

open(p, "w", encoding="utf-8").write(s)
print("застосовано")
PY

grep -q "registerPinningListener" "$F" && echo "OK: фікс на місці" || { echo "НЕ ЗАСТОСОВАНО"; exit 1; }
