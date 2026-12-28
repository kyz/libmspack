/* This file is part of libmspack.
 *
 * libmspack is free software; you can redistribute it and/or modify it under
 * the terms of the GNU Lesser General Public License (LGPL) version 2.1
 *
 * For further details, see the file COPYING.LIB distributed with libmspack
 */

/* fuzz_cabd - CAB: open() or search(), then extract every file.
 *
 * flags: H1 = salvage mode, H2 = fix MSZIP, H3 = search() instead of open(),
 *        H4 = extract everything a second time, last file first
 * opt[0] = search buffer size, opt[1] = decompression buffer size
 */
#include "fuzz_system.h"

#define MAX_FILES 64

static void extract_all(struct mscab_decompressor *cabd,
                        struct mscabd_cabinet *cab, int twice)
{
    struct mscabd_file *list[MAX_FILES], *file;
    struct mscabd_folder *fol;
    int n = 0, i;

    fz_sink_sum ^= cab->flags ^ cab->set_id ^ cab->set_index ^ cab->length;
    if (cab->prevname) fz_sink_sum ^= (uint32_t) strlen(cab->prevname);
    if (cab->nextname) fz_sink_sum ^= (uint32_t) strlen(cab->nextname);
    if (cab->previnfo) fz_sink_sum ^= (uint32_t) strlen(cab->previnfo);
    if (cab->nextinfo) fz_sink_sum ^= (uint32_t) strlen(cab->nextinfo);
    for (fol = cab->folders; fol; fol = fol->next) {
        fz_sink_sum ^= fol->comp_type ^ fol->num_blocks;
    }
    for (file = cab->files; file; file = file->next) {
        if (file->filename) fz_sink_sum ^= (uint32_t) strlen(file->filename);
        fz_sink_sum ^= file->length ^ file->offset ^ (uint32_t) file->attribs;
        if (n < MAX_FILES) list[n++] = file;
    }
    for (i = 0; i < n; i++) cabd->extract(cabd, list[i], "out");
    if (twice) {
        for (i = n - 1; i >= 0; i--) cabd->extract(cabd, list[i], "out");
    }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    struct fz_system fz;
    struct mscab_decompressor *cabd;
    struct mscabd_cabinet *cab, *c;
    size_t used;

    if (!(used = fz_init(&fz, data, size))) return 0;
    fz_add_blob(&fz, "in0", data + used, size - used);

    if ((cabd = mspack_create_cab_decompressor(&fz.base))) {
        cabd->set_param(cabd, MSCABD_PARAM_SALVAGE,  (fz.flags & FZ_F_H1) != 0);
        cabd->set_param(cabd, MSCABD_PARAM_FIXMSZIP, (fz.flags & FZ_F_H2) != 0);
        cabd->set_param(cabd, MSCABD_PARAM_SEARCHBUF, fz_bufsize(fz.opt[0]));
        cabd->set_param(cabd, MSCABD_PARAM_DECOMPBUF, fz_bufsize(fz.opt[1]));

        cab = (fz.flags & FZ_F_H3) ? cabd->search(cabd, "in0")
                                   : cabd->open(cabd, "in0");
        for (c = cab; c; c = c->next) {
            extract_all(cabd, c, (fz.flags & FZ_F_H4) != 0);
        }
        (void) cabd->last_error(cabd);
        if (cab) cabd->close(cabd, cab);
        mspack_destroy_cab_decompressor(cabd);
    }
    fz_finish(&fz);
    return 0;
}
