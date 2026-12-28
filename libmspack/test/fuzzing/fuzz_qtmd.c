/* This file is part of libmspack.
 *
 * libmspack is free software; you can redistribute it and/or modify it under
 * the terms of the GNU Lesser General Public License (LGPL) version 2.1
 *
 * For further details, see the file COPYING.LIB distributed with libmspack
 */

/* fuzz_qtmd - the Quantum decoder on its own.
 *
 * opt[0] = window bits (2^10..2^21), opt[1] = input buffer size,
 * opt[2] = size of each qtmd_decompress() call
 */
#include "fuzz_system.h"
#include <system.h>
#include <qtm.h>

#define TOTAL_OUT (4 << 20)

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static const off_t chunks[8] = { 32768, 1, 100, 4096, 32767, 32769, 65536, 500000 };
    struct fz_system fz;
    struct mspack_system *sys;
    struct mspack_file *in, *out;
    struct qtmd_stream *qtm;
    size_t used;
    off_t chunk, done = 0;
    int calls = 0;

    if (!(used = fz_init(&fz, data, size))) return 0;
    fz_add_blob(&fz, "in0", data + used, size - used);
    sys = &fz.base;
    chunk = chunks[fz.opt[2] & 7];

    in  = sys->open(sys, "in0", MSPACK_SYS_OPEN_READ);
    out = sys->open(sys, "out", MSPACK_SYS_OPEN_WRITE);
    if (in && out) {
        qtm = qtmd_init(sys, in, out, 10 + fz.opt[0] % 12, fz_bufsize(fz.opt[1]));
        if (qtm) {
            int err = MSPACK_ERR_OK;
            while (err == MSPACK_ERR_OK && done < TOTAL_OUT && calls++ < 4096) {
                err = qtmd_decompress(qtm, chunk);
                done += chunk;
            }
            qtmd_free(qtm);
        }
    }
    if (out) sys->close(out);
    if (in)  sys->close(in);
    fz_finish(&fz);
    return 0;
}
