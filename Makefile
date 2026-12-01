CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -std=c11 -Isrc
LDLIBS ?= -lm

all: build/transaur_offline

build:
	mkdir -p build

build/transaur_offline: src/transaur.c src/hrir_table.c src/offline_main.c src/transaur.h src/hrir_table.h | build
	$(CC) $(CFLAGS) -o $@ src/transaur.c src/hrir_table.c src/offline_main.c $(LDLIBS)

# Компіляційна перевірка самого ефекту (у AOSP-дереві його збирає Soong, а локально —
# ні, тому помилки в effect/*.c виявлялись лише на білд-хості. Тепер ловимо тут.)
effect-check: | build
	$(CC) -fsyntax-only -std=c11 -Wall -Wextra -Ieffect/stubs -Isrc \
	    effect/transaur_effect.c effect/transaur_conf.c

fixtures: | build
	python3 tools/gen_fixtures.py

test: all effect-check fixtures
	python3 tools/measure.py
	python3 tools/hrir_check.py
	python3 tools/stability.py

stability: all
	python3 tools/stability.py

ms: all
	python3 tools/ms_check.py

clean:
	rm -rf build

.PHONY: all fixtures test stability ms clean
