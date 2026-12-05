#!/usr/bin/env python3
"""Додає <apply effect="transaur"/> у postprocess для music/movie/game (ідемпотентно)."""
import re
import sys

path = sys.argv[1]
with open(path, encoding="utf-8") as f:
    src = f.read()

if '<apply effect="transaur"' in src:
    print("вже застосовано")
    sys.exit(0)

STREAMS = ("music", "movie", "game")
m = re.search(r"<postprocess>(.*?)</postprocess>", src, re.S)
if not m:
    print("!! немає <postprocess>")
    sys.exit(1)

block = m.group(1)
new_block = block
for st in STREAMS:
    sm = re.search(rf'(\s*)<stream type="{st}">(.*?)</stream>', new_block, re.S)
    if sm:
        indent = sm.group(1) + "    "
        insert_at = sm.end(2)
        new_block = (
            new_block[:insert_at]
            + f'{indent}<apply effect="transaur"/>\n'
            + new_block[insert_at:]
        )
    else:
        new_block = (
            new_block
            + f'\n        <stream type="{st}">\n'
            + f'            <apply effect="transaur"/>\n'
            + f'        </stream>'
        )

src = src[: m.start(1)] + new_block + src[m.end(1):]
with open(path, "w", encoding="utf-8") as f:
    f.write(src)
print("додано apply для:", ", ".join(STREAMS))
