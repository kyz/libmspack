#!/usr/bin/env python3
"""Builds seed corpora for the fuzz harnesses from libmspack's own test files.

    python3 mkcorpus.py <libmspack git checkout> <output dir>

Every seed is "12 zero control bytes + payload" (see fuzz_system.h).
Raw LZX/Quantum/MSZIP streams are carved out of the CAB test files; the few
formats with no test files upstream (SZDD, OAB) get small handmade seeds.
"""
import glob
import os
import struct
import sys

CTRL = bytes(12)
SEP = b"\xF5SEP"


def put(outdir, harness, name, payload, ctrl=CTRL):
    d = os.path.join(outdir, harness)
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, name), "wb") as f:
        f.write(ctrl + payload)


def ctrl(flags=0, o0=0, o1=0, o2=0):
    return bytes([flags, o0, o1, o2]) + bytes(8)


def carve_cab(data):
    """Yields (comp_type, concatenated block data) for each folder of a CAB."""
    if data[:4] != b"MSCF" or len(data) < 36:
        return
    num_folders, num_files, flags = struct.unpack_from("<HHH", data, 26)
    pos = 36
    hres = fres = dres = 0
    if flags & 4:
        hres, fres, dres = struct.unpack_from("<HBB", data, pos)
        pos += 4 + hres
    for _ in (1, 2):  # prev name+info, next name+info
        if flags & _:
            for _s in range(2):
                pos = data.index(b"\0", pos) + 1
    for _ in range(num_folders):
        if pos + 8 > len(data):
            return
        off, nblocks, ctype = struct.unpack_from("<IHH", data, pos)
        pos += 8 + fres
        out = b""
        for _b in range(nblocks):
            if off + 8 > len(data):
                break
            csize = struct.unpack_from("<H", data, off + 4)[0]
            out += data[off + 8 + dres: off + 8 + dres + csize]
            off += 8 + dres + csize
        yield ctype, out


def main():
    src, out = sys.argv[1], sys.argv[2]
    lib = os.path.join(src, "libmspack", "test", "test_files")
    cabx = os.path.join(src, "cabextract", "test", "cabs")

    cabs = sorted(glob.glob(os.path.join(lib, "cabd", "*.cab")) +
                  glob.glob(os.path.join(cabx, "*.cab")))
    for path in cabs:
        name = os.path.basename(path)
        data = open(path, "rb").read()
        put(out, "cabd", name, data)
        try:
            for i, (ctype, stream) in enumerate(carve_cab(data)):
                if not stream or len(stream) > 40000:
                    continue
                method, level = ctype & 15, (ctype >> 8) & 31
                tag = "%s.f%d" % (name, i)
                if method == 1:
                    put(out, "mszipd", tag, stream)
                elif method == 2:
                    put(out, "qtmd", tag, stream, ctrl(o0=(level - 10) % 12))
                elif method == 3:
                    put(out, "lzxd", tag, stream, ctrl(o0=(level - 15) % 7))
        except (ValueError, struct.error):
            pass
    # search() and salvage variants of a few
    for name in ("search_basic.cab", "search_tricky1.cab", "mszip_lzx_qtm.cab"):
        data = open(os.path.join(lib, "cabd", name), "rb").read()
        put(out, "cabd", "search-" + name, data, ctrl(flags=0x10))
        put(out, "cabd", "salvage-" + name, data, ctrl(flags=0x04 | 0x20))

    # multi-part sets: three consecutive parts, joined by append (op 0)
    def rd(d, n):
        return open(os.path.join(d, n), "rb").read()
    sets = [
        (lib + "/cabd", ["multi_basic_pt%d.cab" % i for i in range(1, 6)]),
        (cabx, ["split-%d.cab" % i for i in range(1, 6)]),
        (lib + "/cabd", ["bad-merge%d.cab" % i for i in range(1, 5)]),
    ]
    for d, names in sets:
        for i in range(len(names) - 1):
            parts = [rd(d, n) for n in names[i:i + 3]]
            tag = os.path.basename(names[i])
            # opt0: step0 append(0,1), step1 append(1,2), rest no-op
            put(out, "cabd_multi", "append-" + tag, SEP.join(parts),
                ctrl(o0=0xF0, o1=0x00))
            # the same with prepend
            put(out, "cabd_multi", "prepend-" + tag, SEP.join(parts),
                ctrl(o0=0xF5, o1=0x00))

    for path in sorted(glob.glob(os.path.join(lib, "chmd", "*.chm*"))):
        name = os.path.basename(path)
        data = open(path, "rb").read()
        if name.endswith(".xor"):
            data = bytes(b ^ 0xFF for b in data)
        put(out, "chmd", name, data)
        put(out, "chmd", "fast-" + name, data + SEP + b"/index.html",
            ctrl(flags=0x04))

    for path in sorted(glob.glob(os.path.join(lib, "kwajd", "*.kwj"))):
        put(out, "kwajd", os.path.basename(path), open(path, "rb").read())

    # SZDD: 8 literals per control byte 0xFF
    text = b"Hello, SZDD world!!!!!!!"
    lz = b"".join(b"\xFF" + text[i:i + 8] for i in range(0, len(text), 8))
    put(out, "szddd", "normal", b"SZDD\x88\xF0\x27\x33A_" +
        struct.pack("<I", len(text)) + lz)
    put(out, "szddd", "qbasic", b"SZ \x88\xF0\x27\x33\xD1" +
        struct.pack("<I", len(text)) + lz)
    put(out, "szddd", "match", b"SZDD\x88\xF0\x27\x33A_" +
        struct.pack("<I", 26) + b"\xFFabcdefgh" + b"\x00\xEE\xF0" * 1,
        ctrl(flags=0x04))
    for mode in range(3):
        put(out, "lzssd", "mode%d" % mode, lz, ctrl(o0=mode))

    # OAB: one uncompressed block; and a patch header with nothing valid after
    body = b"offline address book " * 4
    put(out, "oabd", "full-stored", struct.pack("<IIII", 3, 1, 65536, len(body)) +
        struct.pack("<IIII", 0, len(body), len(body), 0) + body)
    put(out, "oabd", "full-lzx-stub", struct.pack("<IIII", 3, 1, 65536, 64) +
        struct.pack("<IIII", 1, 32, 64, 0) + bytes(32))
    put(out, "oabd", "patch-stub", struct.pack("<IIIIIII", 3, 2, 65536, 16, 64, 0, 0) +
        struct.pack("<IIII", 32, 64, 16, 0) + bytes(32) + SEP + b"0123456789abcdef")

    # MSZIP: a stored deflate block inside a "CK" frame
    stored = b"CK\x01" + struct.pack("<HH", 5, 0xFFFA) + b"hello"
    put(out, "mszipd", "stored", stored)
    put(out, "mszipd", "stored-kwaj", stored, ctrl(flags=0x08))

    for h in sorted(os.listdir(out)):
        print("%-12s %d seeds" % (h, len(os.listdir(os.path.join(out, h)))))


if __name__ == "__main__":
    main()
