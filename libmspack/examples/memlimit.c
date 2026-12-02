/* memlimit - tests extracting cab file(s) repeatedly, each time lowering
 * how much memory libmspack is allowed to use. Reports memory usage of
 * each round. After round 1, you can expect "out of memory" errors.
 *
 * Usage: memlimit [-cab|-chm] <cab or chm files>
 */

#ifdef HAVE_CONFIG_H
# include <config.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <mspack.h>

#include <readonly.h>
#include <error.h>

/* an example mspack_system that applies memory limits */
struct memlimit_system {
    struct mspack_system base; /* a memlimit_system is an mspack_system */
    struct mspack_system *orig;
    size_t current_usage;      /* current memory usage at the given time */
    size_t max_usage;          /* highest memory usage at any given time */
    size_t allocations;        /* number of allocations made */
    size_t total_allocated;    /* size of all allocations in total */
    size_t last_allocation;    /* size of the last successful allocation */
    size_t usage_limit;        /* maximum memory usage allowed (0 = no limit) */
};

/* header in front of each allocation to point back to system that allocated it */
struct memlimit_entry {
    struct memlimit_system *sys;
    size_t size;
};

/* passes through the original mspack_system to its open() function */
static struct mspack_file *memlimit_ms_open(struct mspack_system *self,
                                            const char *filename, int mode)
{
    struct memlimit_system *sys = (struct memlimit_system *) self;
    return self ? sys->orig->open(sys->orig, filename, mode) : NULL;
}

static void *memlimit_ms_alloc(struct mspack_system *self, size_t bytes) {
    struct memlimit_system *memsys = (struct memlimit_system *) self;
    struct memlimit_entry *mem;
    if (!self) return NULL;

    /* enforce limit (if one is set) */
    if (memsys->usage_limit > 0 &&
        memsys->current_usage + bytes > memsys->usage_limit)
    {
        return NULL;
    }

    if (!(mem = malloc(sizeof(struct memlimit_entry) + bytes))) return NULL;
    mem->sys = memsys;
    mem->size = bytes;

    /* track memory usage stats */
    memsys->current_usage += bytes;
    if (memsys->current_usage > memsys->max_usage) {
        memsys->max_usage = memsys->current_usage;
    }
    memsys->allocations++;
    memsys->total_allocated += bytes;
    memsys->last_allocation = bytes;

    return mem + 1;
}

static void memlimit_ms_free(void *buffer) {
    struct memlimit_entry *mem = ((struct memlimit_entry *) buffer) - 1;
    if (!buffer) return;
    mem->sys->current_usage -= mem->size;
    free(mem);
}

/* resets all counters and updates the memory limit */
void memlimit_reset(struct memlimit_system *sys, size_t limit) {
    sys->current_usage = sys->max_usage = 0;
    sys->allocations = sys->total_allocated = sys->last_allocation = 0;
    sys->usage_limit = limit;
}

/* creates a memlimit_system from another mspack_system e.g. mspack_default_system */
struct memlimit_system *memlimit_create(struct mspack_system *base, size_t limit) {
    struct memlimit_system *sys = malloc(sizeof(struct memlimit_system));
    if (sys) {
        sys->base = *base;
        sys->orig = base;
        sys->base.open = memlimit_ms_open;
        sys->base.alloc = memlimit_ms_alloc;
        sys->base.free = memlimit_ms_free;
        memlimit_reset(sys, limit);
    }
    return sys;
}

/* frees a memlimit_system */
void memlimit_free(struct memlimit_system *sys) {
    free(sys);
}

/* extracts cabinets to NULL */
void extract_cabs(struct mspack_system *sys, int argc, char *argv[]) {
    struct mscab_decompressor *cabd;
    struct mscabd_cabinet *cab;
    struct mscabd_file *file;
    int i;

    if ((cabd = mspack_create_cab_decompressor(sys))) {
        for (i = 1; i < argc; i++) {
            if ((cab = cabd->open(cabd, argv[i]))) {
                for (file = cab->files; file; file = file->next) {
                    if (cabd->extract(cabd, file, NULL)) {
                        fprintf(stderr, "%s: can't extract %s: %s\n",
                            argv[i], file->filename, ERROR(cabd));
                    }
                }
                cabd->close(cabd, cab);
            }
            else {
                fprintf(stderr, "%s: can't open - %s\n", argv[i], ERROR(cabd));
            }
        }
        mspack_destroy_cab_decompressor(cabd);
    }
    else {
        fprintf(stderr, "can't create CAB decompressor\n");
    }
}

/* extracts CHM files to NULL */
void extract_chms(struct mspack_system *sys, int argc, char *argv[]) {
    struct mschm_decompressor *chmd;
    struct mschmd_header *chm;
    struct mschmd_file *file;
    int i;

    if ((chmd = mspack_create_chm_decompressor(sys))) {
        for (i = 1; i < argc; i++) {
            if ((chm = chmd->open(chmd, argv[i]))) {
                for (file = chm->files; file; file = file->next) {
                        printf("EXTRACTING %s\n", file->filename);
                    if (chmd->extract(chmd, file, NULL)) {
                        fprintf(stderr, "%s: can't extract %s: %s\n",
                            argv[i], file->filename, ERROR(chmd));
                    }
                }
                chmd->close(chmd, chm);
            }
            else {
                fprintf(stderr, "%s: can't open - %s\n", argv[i], ERROR(chmd));
            }
        }
        mspack_destroy_chm_decompressor(chmd);
    }
    else {
        fprintf(stderr, "can't create CHM decompressor\n");
    }
}

#define cab_type 0
#define chm_type 1

int main(int argc, char *argv[]) {
    struct memlimit_system *sys;
    size_t limit;
    int err, type = cab_type;

    /* parse command line */
    if (argc <= 1) {
        fprintf(stderr, "Usage: %s [-cab|-chm] <cab or chm file(s)>\n", argv[0]);
        exit(1);
    }
    while (argc > 1 && argv[1][0] == '-') {
        if (strcmp(argv[1], "-cab") == 0) type = cab_type;
        if (strcmp(argv[1], "-chm") == 0) type = chm_type;
        argc--; argv++;
    }

    /* if self-test reveals an error */
    MSPACK_SYS_SELFTEST(err);
    if (err || mspack_version(MSPACK_VER_SYSTEM) < 2) exit(1);

    /* create a memory-limiting mspack_system on the basis of another
     * mspack_system which allows reading files on disk but fakes writing them */
    if (!(sys = memlimit_create(&read_only, 0))) exit(1);

    /* start with no memory limit in place */
    limit = 0;
    do {
        memlimit_reset(sys, limit);
        if (type == cab_type) {
            printf("Extracting CAB files with memory limit %lu\n", limit);
            extract_cabs((struct mspack_system *) sys, argc, argv);
        }
        else if (type == chm_type) {
            printf("Extracting CHM files with memory limit %lu\n", limit);
            extract_chms((struct mspack_system *) sys, argc, argv);
        }

        /* print memory usage statistics */
        printf("MEMUSAGE: #allocs=%lu max=%lu total=%lu limit=%lu\n",
            sys->allocations, sys->max_usage, sys->total_allocated, sys->usage_limit);

        if (sys->current_usage != 0) {
            printf("MSPACK DID NOT FREE %lu BYTES OF MEMORY\n", sys->current_usage);
        }

        /* run the extraction test again, with a lower memory limit */
        limit = (sys->last_allocation > 0 && sys->last_allocation < sys->max_usage)
            ? sys->max_usage - sys->last_allocation
            : 0;
    } while (limit);

    memlimit_free(sys);

    return 0;
}
