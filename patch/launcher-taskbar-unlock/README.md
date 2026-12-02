# Фікс: HermesTaskbarPrefs читає CE-prefs до розблокування

## Симптом
`TouchInteractionService` падає в циклі при старті (v8: кожні ~1 с кілька разів, далі бекоф 30 хв;
у v9 — підозра, що це і є «G зі смужкою», бо лаунчер не піднімається):

```
E AndroidRuntime: Unable to create service com.android.quickstep.TouchInteractionService
  at com.android.launcher3.HermesTaskbarPrefs.prefs(HermesTaskbarPrefs.kt:27)
  at com.android.launcher3.HermesTaskbarPrefs.pinnedCount(HermesTaskbarPrefs.kt:31)
  at com.android.launcher3.deviceprofile.TaskbarDeviceProfileFactory.createDeviceProfile(...:32)
  at com.android.launcher3.taskbar.TaskbarActivityContext.applyDeviceProfile(...:556)
  at com.android.launcher3.taskbar.TaskbarManagerImpl.createTaskbarActivityContext(...:1087)
  at com.android.launcher3.taskbar.TaskbarManagerImpl.initPerDisplayResource(...:465)
Caused by: java.lang.IllegalStateException: SharedPreferences in credential encrypted storage
            are not available until after user (id 0) is unlocked
```

## Лік
`pinnedCount` / `recentsEnabled` / `recentsCount` перевіряють `context.isUserUnlocked` і до
розблокування віддають дефолти (0 / false / 4). `prefs()` лишається для UI налаштувань — там
користувач уже розблокований.

Це **не** те саме, що `patch/launcher-taskbar-prefs` (той лікував реєстрацію слухача
`TASKBAR_PINNING`, інший виклик). Знадобляться обидва.

## Застосування
```bash
AOSP=/mnt/src/aosp ./apply.sh
# далі: m Launcher3QuickStep (або повна збірка), потім перевірити в logcat -b crash
```

## Перевірка після прошивки
```
adb logcat -b crash -d | grep -c "credential encrypted"   # 0
adb shell dumpsys activity processes | grep -c launcher3   # PID стабільний
```
