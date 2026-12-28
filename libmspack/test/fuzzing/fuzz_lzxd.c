/* This file is part of libmspack.
 *
 * libmspack is free software; you can redistribute it and/or modify it under
 * the terms of the GNU Lesser General Public License (LGPL) version 2.1
 *
 * For further details, see the file COPYING.LIB distributed with libmspack
 */

/* fuzz_lzxd - the LZX decoder on its own, with every parameter the callers
 * (cabd, chmd, oabd) can give it, and some they do not.
 *
 * The payload is "LZX stream [FZ_SEP LZX DELTA reference data]".
 *
 * flags: H1 = LZX DELTA (window 2^17..2^25, else 2^15..2^21)
 *        H2 = change the output length halfway, as cabd does
 *        H3 = output length is known up front, as chmd and oabd do
 * opt[0] = window bits, opt[1] = reset interval,
 * opt[2] = low 3 bits input buffer size, high 5 bits size of each
 *          lzxd_decompress() call
 */
#include "fuzz_system.h"
#include <system.h>
#include <lzx.h>

#define TOTAL_OUT (4 << 20)

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static const off_t chunks[8] = { 32768, 1, 100, 4096, 32767, 32769, 65536, 500000 };
    struct fz_system fz;
    struct mspack_system *sys;
    struct mspack_file *in, *out, *ref = NULL;
    struct lzxd_stream *lzx;
    const uint8_t *part[2];
    size_t part_len[2], used;
    int nparts, is_delta, window_bits, calls = 0;
    off_t chunk, done = 0, out_len;

    if (!(used = fz_init(&fz, data, size))) return 0;
    nparts = fz_split(data + used, size - used, 2, part, part_len);
    fz_add_blob(&fz, "in0", part[0], part_len[0]);
    if (nparts > 1) fz_add_blob(&fz, "ref", part[1], part_len[1]);
    sys = &fz.base;

    is_delta    = (fz.flags & FZ_F_H1) != 0;
    window_bits = is_delta ? 17 + fz.opt[0] % 9 : 15 + fz.opt[0] % 7;
    chunk       = chunks[(fz.opt[2] >> 3) & 7];
    out_len     = (fz.flags & FZ_F_H3) ? (off_t) (1 + (fz.opt[2] >> 6)) * 40000 : 0;

    in  = sys->open(sys, "in0", MSPACK_SYS_OPEN_READ);
    out = sys->open(sys, "out", MSPACK_SYS_OPEN_WRITE);
    if (in && out) {
        lzx = lzxd_init(sys, in, out, window_bits, fz.opt[1],
                        fz_bufsize(fz.opt[2]), out_len, (char) is_delta);
        if (lzx) {
            int err = MSPACK_ERR_OK;
            if (is_delta && nparts > 1 &&
                (ref = sys->open(sys, "ref", MSPACK_SYS_OPEN_READ)))
            {
                err = lzxd_set_reference_data(lzx, sys, ref,
                                              (unsigned int) part_len[1]);
            }
            while (err == MSPACK_ERR_OK && done < TOTAL_OUT && calls++ < 4096) {
                if ((fz.flags & FZ_F_H2) && calls == 3) {
                    lzxd_set_output_length(lzx, done + chunk + 12345);
                }
                err = lzxd_decompress(lzx, chunk);
                done += chunk;
            }
            lzxd_free(lzx);
        }
    }
    if (ref) sys->close(ref);
    if (out) sys->close(out);
    if (in)  sys->close(in);
    fz_finish(&fz);
    return 0;
}
