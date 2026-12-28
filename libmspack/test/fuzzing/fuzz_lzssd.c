/* This file is part of libmspack.
 *
 * libmspack is free software; you can redistribute it and/or modify it under
 * the terms of the GNU Lesser General Public License (LGPL) version 2.1
 *
 * For further details, see the file COPYING.LIB distributed with libmspack
 */

/* fuzz_lzssd - the LZSS decoder on its own, in its three modes
 * (EXPAND.EXE, MS Help, QBasic).
 *
 * opt[0] = mode, opt[1] = input buffer size
 */
#include "fuzz_system.h"
#include <system.h>
#include <lzss.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    struct fz_system fz;
    struct mspack_system *sys;
    struct mspack_file *in, *out;
    size_t used;
    off_t written = 0;

    if (!(used = fz_init(&fz, data, size))) return 0;
    fz_add_blob(&fz, "in0", data + used, size - used);
    sys = &fz.base;

    in  = sys->open(sys, "in0", MSPACK_SYS_OPEN_READ);
    out = sys->open(sys, "out", MSPACK_SYS_OPEN_WRITE);
    if (in && out) {
        lzss_decompress(sys, in, out, fz_bufsize(fz.opt[1]),
                        (fz.opt[0] & 0x80) ? NULL : &written, fz.opt[0] % 3);
    }
    if (out) sys->close(out);
    if (in)  sys->close(in);
    fz_finish(&fz);
    return 0;
}
