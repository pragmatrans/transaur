# Локальна перевірка синтаксису ефекту проти стабів ABI.
# У дереві AOSP цей файл не використовується — там Soong і справжні заголовки.
CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -std=c11 -fPIC -I../src -Istubs -Wno-unused-parameter

check: transaur_effect.c transaur_conf.c ../src/transaur.c ../src/hrir_table.c ../src/transaur.h
	$(CC) $(CFLAGS) -fsyntax-only transaur_effect.c
	$(CC) $(CFLAGS) -fsyntax-only ../src/transaur.c
	$(CC) $(CFLAGS) -o /tmp/transaur_parser_test parser_test.c transaur_conf.c
	/tmp/transaur_parser_test

.PHONY: check
