#!/usr/bin/env bash
# fast-check.sh — синтаксична перевірка ефекту проти РЕАЛЬНИХ заголовків AOSP-дерева.
#
# Навіщо: повна збірка (`m libtransaur`) — це ~20 хвилин на один цикл, а локальні стаби
# вже двічі «допомагали» тим, чого немає в платформі (вигаданий effect_param_t, fxp_get_id,
# implementor vs implementation). Ця перевірка ловить такі розбіги за секунди.
#
# Запуск НА БІЛД-ХОСТІ, з кореня дерева:
#   tools/fast-check.sh                 # AOSP=$PWD
#   AOSP=/mnt/src/aosp tools/fast-check.sh
set -uo pipefail
AOSP="${AOSP:-$PWD}"
SRC="${SRC:-$AOSP/external/transaur/effect/transaur_effect.c}"
CL=$(ls -d "$AOSP"/prebuilts/clang/host/linux-x86/clang-r* 2>/dev/null | tail -1)
[ -x "$CL/bin/clang" ] || { echo "нема clang у $CL"; exit 2; }
[ -f "$SRC" ] || { echo "нема $SRC (спершу apply.sh)"; exit 2; }

cd "$AOSP" || exit 2
"$CL/bin/clang" -fsyntax-only -nostdlibinc -std=gnu23 \
    -D__ANDROID_VNDK__ -D__ANDROID_VENDOR__ -D__ANDROID_VENDOR_API__=202604 \
    -Iexternal/transaur -Iexternal/transaur/src \
    -Isystem/media/audio_effects/include -Ihardware/libhardware/include_all \
    -Ihardware/libhardware/include_vendor -Isystem/media/audio/include \
    -Isystem/core/libcutils/include -Isystem/core/libsystem/include \
    -Isystem/core/libprocessgroup/include -Isystem/logging/liblog/include \
    -isystem bionic/libc/include -isystem bionic/libc/kernel/uapi \
    -isystem bionic/libc/kernel/uapi/asm-arm64 -isystem bionic/libc/kernel/android/scsi \
    -isystem bionic/libc/kernel/android/uapi \
    -I"$CL/android_libc++/platform/aarch64/include/c++/v1" \
    -target aarch64-linux-android37 "$SRC" 2>&1 | grep -E "error" | head -20

rc=${PIPESTATUS[0]}
[ "$rc" -eq 0 ] && echo "fast-check: OK"
exit "$rc"
