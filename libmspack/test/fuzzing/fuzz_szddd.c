/* This file is part of libmspack.
 *
 * libmspack is free software; you can redistribute it and/or modify it under
 * the terms of the GNU Lesser General Public License (LGPL) version 2.1
 *
 * For further details, see the file COPYING.LIB distributed with libmspack
 */

/* fuzz_szddd - SZDD (COMPRESS.EXE / QBasic): open()+extract(), decompress().
 *
 * flags: H1 = also run the one-call decompress()
 */
#include "fuzz_system.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    struct fz_system fz;
    struct msszdd_decompressor *szddd;
    struct msszddd_header *hdr;
    size_t used;

    if (!(used = fz_init(&fz, data, size))) return 0;
    fz_add_blob(&fz, "in0", data + used, size - used);

    if ((szddd = mspack_create_szdd_decompressor(&fz.base))) {
        if ((hdr = szddd->open(szddd, "in0"))) {
            fz_sink_sum ^= (uint32_t) hdr->format ^ (uint32_t) hdr->length
                         ^ (uint32_t) hdr->missing_char;
            szddd->extract(szddd, hdr, "out");
            szddd->close(szddd, hdr);
        }
        if (fz.flags & FZ_F_H1) szddd->decompress(szddd, "in0", "out");
        (void) szddd->last_error(szddd);
        mspack_destroy_szdd_decompressor(szddd);
    }
    fz_finish(&fz);
    return 0;
}
