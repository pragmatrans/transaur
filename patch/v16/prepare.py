#!/usr/bin/env python3
"""v16: додати transaur у legacy audio_effects.conf (HAL-бік)."""
import pathlib
import re
import sys

p = pathlib.Path("/mnt/src/aosp/vendor/lenovo/lapis/proprietary/vendor/etc/audio/sku_pineapple/audio_effects.conf")
s = p.read_text()

if "transaur" in s:
    print("вже є")
    sys.exit(0)

LIB = "  transaur {\n    path /vendor/lib64/soundfx/libtransaur.so\n  }\n"
FX = ("  transaur {\n"
      "    library transaur\n"
      "    uuid 7a1f0c2e-9b21-4c33-9a55-1e2b3c4d5e6f\n"
      "  }\n")

# 1) libraries
s = s.replace("libraries {\n", "libraries {\n" + LIB, 1)
# 2) effects
s = s.replace("effects {\n", "effects {\n" + FX, 1)

# 3) output_session_processing -> music
m = re.search(r"output_session_processing \{\n(\s*)music \{\n(.*?)\n(\s*)\}", s, re.S)
if m:
    body = m.group(2)
    indent = "        "
    s = s[:m.start(2)] + body + "\n" + indent + "transaur {\n" + indent + "}" + s[m.end(2):]
else:
    print("!! не знайдено блок music в output_session_processing")

p.write_text(s)
print("додано у libraries, effects, output_session_processing/music")
