/* This file is part of libmspack.
 *
 * libmspack is free software; you can redistribute it and/or modify it under
 * the terms of the GNU Lesser General Public License (LGPL) version 2.1
 *
 * For further details, see the file COPYING.LIB distributed with libmspack
 */

/* fuzz_cabd_multi - multi-part CAB sets.
 *
 * The payload is split on FZ_SEP into up to three cabinets. Each is opened
 * with open(), they are joined with a fuzzer-chosen sequence of append() and
 * prepend() calls, and then every file of every resulting set is extracted.
 *
 * flags: H1 = salvage mode, H2 = fix MSZIP,
 *        H4 = extract everything a second time, last file first
 * opt[0] = four 2-bit operations, opt[1] = which pair each one joins,
 * opt[2] = decompression buffer size
 */
#include "fuzz_system.h"

#define MAX_CABS  3
#define MAX_FILES 64

static const char *names[MAX_CABS] = { "in0", "in1", "in2" };
static const int pairs[6][2] = { {0,1}, {1,2}, {0,2}, {1,0}, {2,1}, {2,0} };

static void extract_all(struct mscab_decompressor *cabd,
                        struct mscabd_cabinet *cab, int twice)
{
    struct mscabd_file *list[MAX_FILES], *file;
    int n = 0, i;

    for (file = cab->files; file; file = file->next) {
        if (file->filename) fz_sink_sum ^= (uint32_t) strlen(file->filename);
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
    struct mscabd_cabinet *cab[MAX_CABS] = { NULL, NULL, NULL };
    const uint8_t *part[MAX_CABS];
    size_t part_len[MAX_CABS], used;
    int set[MAX_CABS] = { 0, 1, 2 }; /* which cabinet set each cab is in */
    int nparts, i, j, step;

    if (!(used = fz_init(&fz, data, size))) return 0;
    nparts = fz_split(data + used, size - used, MAX_CABS, part, part_len);
    for (i = 0; i < nparts; i++) fz_add_blob(&fz, names[i], part[i], part_len[i]);

    if ((cabd = mspack_create_cab_decompressor(&fz.base))) {
        cabd->set_param(cabd, MSCABD_PARAM_SALVAGE,  (fz.flags & FZ_F_H1) != 0);
        cabd->set_param(cabd, MSCABD_PARAM_FIXMSZIP, (fz.flags & FZ_F_H2) != 0);
        cabd->set_param(cabd, MSCABD_PARAM_DECOMPBUF, fz_bufsize(fz.opt[2]));

        for (i = 0; i < nparts; i++) cab[i] = cabd->open(cabd, names[i]);

        for (step = 0; step < 4; step++) {
            int op = (fz.opt[0] >> (2 * step)) & 3;
            const int *p = pairs[((fz.opt[1] >> (2 * step)) + step) % 6];
            int a = p[0], b = p[1], err;
            if (op == 3 || !cab[a] || !cab[b]) continue;
            /* cabinets already in one set must not be joined again */
            if (set[a] == set[b]) continue;
            err = (op == 0) ? cabd->append(cabd, cab[a], cab[b])
                            : cabd->prepend(cabd, cab[b], cab[a]);
            if (err == MSPACK_ERR_OK) {
                int from = set[b], to = set[a];
                for (j = 0; j < MAX_CABS; j++) if (set[j] == from) set[j] = to;
            }
        }

        /* extract from, and close, exactly one cabinet of each set */
        for (i = 0; i < MAX_CABS; i++) {
            if (!cab[i] || set[i] != i) continue;
            extract_all(cabd, cab[i], (fz.flags & FZ_F_H4) != 0);
        }
        for (i = 0; i < MAX_CABS; i++) {
            if (!cab[i]) continue;
            if (set[i] == i) {
                cabd->close(cabd, cab[i]);
            }
            else if (!cab[set[i]]) {
                fz_die("cabinet joined to a set with no owner");
            }
        }
        mspack_destroy_cab_decompressor(cabd);
    }
    fz_finish(&fz);
    return 0;
}
