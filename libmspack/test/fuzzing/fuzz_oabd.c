/* This file is part of libmspack.
 *
 * libmspack is free software; you can redistribute it and/or modify it under
 * the terms of the GNU Lesser General Public License (LGPL) version 2.1
 *
 * For further details, see the file COPYING.LIB distributed with libmspack
 */

/* fuzz_oabd - Exchange Offline Address Book: full files (LZX DELTA with no
 * reference data) and incremental patches (LZX DELTA against a base file).
 *
 * The payload is "OAB file or patch [FZ_SEP base file]". Both decompress()
 * and decompress_incremental() are called: the header version decides which
 * of them accepts the input.
 *
 * opt[0] = decompression buffer size
 */
#include "fuzz_system.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    struct fz_system fz;
    struct msoab_decompressor *oabd;
    const uint8_t *part[2];
    size_t part_len[2], used;
    int nparts;

    if (!(used = fz_init(&fz, data, size))) return 0;
    nparts = fz_split(data + used, size - used, 2, part, part_len);
    fz_add_blob(&fz, "in0", part[0], part_len[0]);
    if (nparts > 1) fz_add_blob(&fz, "base", part[1], part_len[1]);
    else            fz_add_blob(&fz, "base", NULL, 0);

    if ((oabd = mspack_create_oab_decompressor(&fz.base))) {
        oabd->set_param(oabd, MSOABD_PARAM_DECOMPBUF, fz_bufsize(fz.opt[0]) + 12);
        oabd->decompress(oabd, "in0", "out");
        oabd->decompress_incremental(oabd, "in0", "base", "out");
        mspack_destroy_oab_decompressor(oabd);
    }
    fz_finish(&fz);
    return 0;
}
