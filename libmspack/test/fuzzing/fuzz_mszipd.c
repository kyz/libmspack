/* This file is part of libmspack.
 *
 * libmspack is free software; you can redistribute it and/or modify it under
 * the terms of the GNU Lesser General Public License (LGPL) version 2.1
 *
 * For further details, see the file COPYING.LIB distributed with libmspack
 */

/* fuzz_mszipd - the MSZIP (deflate) decoder on its own, in both the CAB
 * form (32k frames, each starting "CK") and the KWAJ form.
 *
 * flags: H1 = repair mode, H2 = KWAJ form
 * opt[0] = input buffer size, opt[1] = size of each mszipd_decompress() call
 */
#include "fuzz_system.h"
#include <system.h>
#include <mszip.h>

#define TOTAL_OUT (4 << 20)

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static const off_t chunks[8] = { 32768, 1, 100, 4096, 32767, 32769, 65536, 500000 };
    struct fz_system fz;
    struct mspack_system *sys;
    struct mspack_file *in, *out;
    struct mszipd_stream *zip;
    size_t used;
    off_t chunk, done = 0, written = 0;
    int calls = 0;

    if (!(used = fz_init(&fz, data, size))) return 0;
    fz_add_blob(&fz, "in0", data + used, size - used);
    sys = &fz.base;
    chunk = chunks[fz.opt[1] & 7];

    in  = sys->open(sys, "in0", MSPACK_SYS_OPEN_READ);
    out = sys->open(sys, "out", MSPACK_SYS_OPEN_WRITE);
    if (in && out) {
        zip = mszipd_init(sys, in, out, fz_bufsize(fz.opt[0]),
                          (fz.flags & FZ_F_H1) != 0);
        if (zip) {
            if (fz.flags & FZ_F_H2) {
                mszipd_decompress_kwaj(zip, &written);
            }
            else {
                int err = MSPACK_ERR_OK;
                while (err == MSPACK_ERR_OK && done < TOTAL_OUT && calls++ < 4096) {
                    err = mszipd_decompress(zip, chunk);
                    done += chunk;
                }
            }
            mszipd_free(zip);
        }
    }
    if (out) sys->close(out);
    if (in)  sys->close(in);
    fz_finish(&fz);
    return 0;
}
