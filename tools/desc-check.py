#!/usr/bin/env python3
"""Гейт для зібраного libtransaur.so: читає kDescriptor з .rodata і каже, чи
придатний він для EffectsFactory.

Навіщо (05.12.2026): прошитий .so мав apiVersion=0x00000200, і завантажувач
відкидав ефект («Bad API version 0x000200 ... expected major 0x000002»)
ще до створення — ефекту не було ні в queryEffects, ні в ланцюжку мікшера.

Вжиток: python3 tools/desc-check.py out/.../vendor/lib64/soundfx/libtransaur.so
"""
import struct, sys

TYPE = "d3467faa-acc7-4d34-acaf-0002a5d5c51b"
IMPL = "7a1f0c2f-9b21-4c33-9a55-1e2b3c4d5e6f"
API_MAJOR_OK = 2


def uuid_bytes(s):
    p = s.split("-")
    return (struct.pack("<IHHH", int(p[0], 16), int(p[1], 16), int(p[2], 16), int(p[3], 16))
            + bytes.fromhex(p[4]))


def fmt(b):
    l, m, h, c = struct.unpack("<IHHH", b[:10])
    return "%08x-%04x-%04x-%04x-%s" % (l, m, h, c, b[10:16].hex())


def main(path):
    d = open(path, "rb").read()
    i = d.find(uuid_bytes(TYPE))
    if i < 0:
        print("FAIL: у %s немає дескриптора з type=%s" % (path, TYPE)); return 1
    b = d[i:i + 172]
    api, flags = struct.unpack("<II", b[32:40])
    name = b[44:108].split(b"\0")[0].decode("utf-8", "replace")
    impl = fmt(b[16:32])
    ok = True
    print("type    %s" % fmt(b[0:16]))
    print("impl    %s" % impl)
    print("api    0x%08x  (major %d)" % (api, api >> 16))
    print("flags  0x%08x" % flags)
    print("name    %s" % name)
    if impl != IMPL:
        print("FAIL: impl uuid не збігається з kImpl (%s)" % IMPL); ok = False
    if (api >> 16) != API_MAJOR_OK:
        print("FAIL: major API %d, треба %d (0x%08x)" % (api >> 16, API_MAJOR_OK, API_MAJOR_OK << 16)); ok = False
    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    if len(sys.argv) != 2:
        print(__doc__); sys.exit(2)
    sys.exit(main(sys.argv[1]))
