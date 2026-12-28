/* This file is part of libmspack.
 *
 * libmspack is free software; you can redistribute it and/or modify it under
 * the terms of the GNU Lesser General Public License (LGPL) version 2.1
 *
 * For further details, see the file COPYING.LIB distributed with libmspack
 */

/* fuzz_kwajd - KWAJ (all five methods: none, xor, SZDD, LZH, MSZIP):
 * open()+extract(), decompress().
 *
 * flags: H1 = also run the one-call decompress()
 */
#include "fuzz_system.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    struct fz_system fz;
    struct mskwaj_decompressor *kwajd;
    struct mskwajd_header *hdr;
    size_t used;

    if (!(used = fz_init(&fz, data, size))) return 0;
    fz_add_blob(&fz, "in0", data + used, size - used);

    if ((kwajd = mspack_create_kwaj_decompressor(&fz.base))) {
        if ((hdr = kwajd->open(kwajd, "in0"))) {
            fz_sink_sum ^= hdr->comp_type ^ (uint32_t) hdr->data_offset
                         ^ (uint32_t) hdr->headers ^ (uint32_t) hdr->length
                         ^ hdr->extra_length;
            if (hdr->filename) fz_sink_sum ^= (uint32_t) strlen(hdr->filename);
            if (hdr->extra && hdr->extra_length) {
                fz_sink_sum ^= (uint32_t) hdr->extra[hdr->extra_length - 1];
            }
            kwajd->extract(kwajd, hdr, "out");
            kwajd->close(kwajd, hdr);
        }
        if (fz.flags & FZ_F_H1) kwajd->decompress(kwajd, "in0", "out");
        (void) kwajd->last_error(kwajd);
        mspack_destroy_kwaj_decompressor(kwajd);
    }
    fz_finish(&fz);
    return 0;
}
