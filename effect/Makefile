# Локальна перевірка синтаксису ефекту проти стабів ABI.
# У дереві AOSP цей файл не використовується — там Soong і справжні заголовки.
CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -std=c11 -fPIC -I../src -Istubs -Wno-unused-parameter

check: transaur_effect.c ../src/transaur.c ../src/transaur.h stubs/system/audio_effects/effect.h
	$(CC) $(CFLAGS) -fsyntax-only transaur_effect.c
	$(CC) $(CFLAGS) -fsyntax-only ../src/transaur.c

.PHONY: check
