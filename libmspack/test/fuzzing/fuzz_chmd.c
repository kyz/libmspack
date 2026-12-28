/* This file is part of libmspack.
 *
 * libmspack is free software; you can redistribute it and/or modify it under
 * the terms of the GNU Lesser General Public License (LGPL) version 2.1
 *
 * For further details, see the file COPYING.LIB distributed with libmspack
 */

/* fuzz_chmd - CHM: open() or fast_open(), fast_find(), extract.
 *
 * The payload is "CHM file [FZ_SEP filename to look up]".
 *
 * flags: H1 = fast_open() instead of open(),
 *        H2 = extract everything a second time, last file first
 */
#include "fuzz_system.h"

#define MAX_FILES 48
#define MAX_NAME  512

static void find_and_extract(struct mschm_decompressor *chmd,
                             struct mschmd_header *chm, const char *name)
{
    struct mschmd_file found;
    if (chmd->fast_find(chmd, chm, name, &found, (int) sizeof(found)) == MSPACK_ERR_OK
        && found.section)
    {
        fz_sink_sum ^= (uint32_t) found.offset ^ (uint32_t) found.length;
        chmd->extract(chmd, &found, "out");
    }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    struct fz_system fz;
    struct mschm_decompressor *chmd;
    struct mschmd_header *chm;
    struct mschmd_file *list[MAX_FILES], *file;
    const uint8_t *part[2];
    size_t part_len[2], used;
    char name[MAX_NAME + 1];
    int nparts, n = 0, i;

    if (!(used = fz_init(&fz, data, size))) return 0;
    nparts = fz_split(data + used, size - used, 2, part, part_len);
    fz_add_blob(&fz, "in0", part[0], part_len[0]);

    name[0] = '\0';
    if (nparts > 1) {
        size_t len = part_len[1] < MAX_NAME ? part_len[1] : MAX_NAME;
        memcpy(name, part[1], len);
        name[len] = '\0';
    }

    if ((chmd = mspack_create_chm_decompressor(&fz.base))) {
        chm = (fz.flags & FZ_F_H1) ? chmd->fast_open(chmd, "in0")
                                   : chmd->open(chmd, "in0");
        if (chm) {
            fz_sink_sum ^= chm->version ^ chm->num_chunks ^ chm->chunk_size
                         ^ chm->density ^ chm->depth ^ chm->index_root
                         ^ chm->first_pmgl ^ chm->last_pmgl;

            for (file = chm->sysfiles; file; file = file->next) {
                if (file->filename) fz_sink_sum ^= (uint32_t) strlen(file->filename);
                if (n < MAX_FILES / 4) list[n++] = file;
            }
            for (file = chm->files; file; file = file->next) {
                if (file->filename) fz_sink_sum ^= (uint32_t) strlen(file->filename);
                if (n < MAX_FILES) list[n++] = file;
            }

            /* look names up in the on-disk index: the fuzzer's own name,
             * names known to exist, and well-known system names */
            if (nparts > 1) find_and_extract(chmd, chm, name);
            for (i = 0; i < n && i < 4; i++) {
                if (list[i]->filename) find_and_extract(chmd, chm, list[i]->filename);
            }
            find_and_extract(chmd, chm, "::DataSpace/Storage/MSCompressed/Content");
            find_and_extract(chmd, chm, "/");

            for (i = 0; i < n; i++) chmd->extract(chmd, list[i], "out");
            if (fz.flags & FZ_F_H2) {
                for (i = n - 1; i >= 0; i--) chmd->extract(chmd, list[i], "out");
            }
            (void) chmd->last_error(chmd);
            chmd->close(chmd, chm);
        }
        mspack_destroy_chm_decompressor(chmd);
    }
    fz_finish(&fz);
    return 0;
}
