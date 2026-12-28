/* This file is part of libmspack.
 *
 * libmspack is free software; you can redistribute it and/or modify it under
 * the terms of the GNU Lesser General Public License (LGPL) version 2.1
 *
 * For further details, see the file COPYING.LIB distributed with libmspack
 */

/* fuzz_system.h - an in-memory mspack_system for fuzzing libmspack.
 *
 * - No file I/O at all: "files" opened for reading are byte ranges of the
 *   fuzz input, looked up by name; files opened for writing are sinks.
 * - Fault injection, driven by a fixed-size control block at the start of
 *   the fuzz input: the Nth read/write/seek/open/alloc can be made to fail,
 *   and reads/writes can be made short.
 * - Every byte the library writes is read back by the sink, so that
 *   sanitizers see out-of-bounds or uninitialised output data.
 *
 * Fuzz input layout:   [ FZ_CTRL_SIZE control bytes ][ payload ... ]
 *
 *   ctrl[0]      flags: FZ_F_* below; bits 2..6 are free for the harness
 *   ctrl[1..3]   harness options (window bits, buffer sizes, ...)
 *   ctrl[4..5]   LE16: fail the Nth read   (0 = never)
 *   ctrl[6..7]   LE16: fail the Nth alloc  (0 = never)
 *   ctrl[8..9]   LE16: fail the Nth write  (0 = never)
 *   ctrl[10]     fail the Nth seek         (0 = never)
 *   ctrl[11]     fail the Nth open         (0 = never)
 *
 * A control block of 12 zero bytes means "no faults, default options", so
 * an existing test file becomes a seed by prepending 12 zero bytes.
 *
 * Some harnesses take more than one file from a single input. Those split
 * the payload on FZ_SEP.
 */
#ifndef FUZZ_SYSTEM_H
#define FUZZ_SYSTEM_H 1

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <mspack.h>

#if defined(__has_feature)
# if __has_feature(memory_sanitizer)
#  include <sanitizer/msan_interface.h>
#  define FZ_MSAN 1
# endif
#endif

#define FZ_CTRL_SIZE   12
#define FZ_MAX_BLOBS   4
#define FZ_MAGIC       0x465A5359u

#define FZ_F_SHORT_READ  0x01 /* reads return fewer bytes than asked for */
#define FZ_F_SHORT_WRITE 0x02 /* writes accept fewer bytes than asked for */
#define FZ_F_H1          0x04 /* harness-specific */
#define FZ_F_H2          0x08
#define FZ_F_H3          0x10
#define FZ_F_H4          0x20
#define FZ_F_H5          0x40
#define FZ_F_STICKY      0x80 /* a fault repeats on every later call */

/* payload separator for multi-file harnesses */
#define FZ_SEP      "\xF5SEP"
#define FZ_SEP_LEN  4

/* largest single allocation honoured (LZX DELTA window is 32MiB) */
#ifndef FZ_MAX_ALLOC
# define FZ_MAX_ALLOC ((size_t) 48 << 20)
#endif
/* total output accepted from one input, to keep executions short */
#ifndef FZ_MAX_OUTPUT
# define FZ_MAX_OUTPUT ((uint64_t) 16 << 20)
#endif

struct fz_blob {
    const char *name;
    const uint8_t *data;
    size_t len;
};

struct fz_system {
    struct mspack_system base; /* must be first: an fz_system is an mspack_system */
    uint32_t magic;
    struct fz_blob blobs[FZ_MAX_BLOBS];
    int nblobs;
    uint8_t flags;
    uint8_t opt[3];
    uint32_t n_read, n_write, n_alloc, n_seek, n_open;
    uint32_t fail_read, fail_write, fail_alloc, fail_seek, fail_open;
    uint32_t rng;
    uint64_t total_out;
    int open_handles;
};

struct fz_file {
    struct fz_system *sys;
    const uint8_t *data; /* NULL for a sink */
    off_t len;
    off_t pos;
    int writable;
};

static volatile uint32_t fz_sink_sum;

static void fz_die(const char *why) {
    fprintf(stderr, "fuzz_system: %s\n", why);
    abort();
}

static uint32_t fz_rand(struct fz_system *s) {
    s->rng = s->rng * 1664525u + 1013904223u;
    return s->rng >> 8;
}

static int fz_fault(struct fz_system *s, uint32_t *counter, uint32_t at) {
    uint32_t n = ++*counter;
    if (!at) return 0;
    return (s->flags & FZ_F_STICKY) ? (n >= at) : (n == at);
}

static struct mspack_file *fz_open(struct mspack_system *self,
                                   const char *filename, int mode)
{
    struct fz_system *s = (struct fz_system *) self;
    struct fz_file *f;
    int i;

    if (!s || !filename) return NULL;
    /* mspack_version(MSPACK_VER_SYSTEM) >= 2 promises that open() and
     * alloc() get the caller's own system pointer back */
    if (s->magic != FZ_MAGIC) fz_die("open() called with a foreign system");
    if (fz_fault(s, &s->n_open, s->fail_open)) return NULL;

    if (!(f = (struct fz_file *) calloc(1, sizeof(struct fz_file)))) return NULL;
    f->sys = s;

    if (mode == MSPACK_SYS_OPEN_READ) {
        for (i = 0; i < s->nblobs; i++) {
            if (strcmp(s->blobs[i].name, filename) == 0) {
                f->data = s->blobs[i].data;
                f->len  = (off_t) s->blobs[i].len;
                break;
            }
        }
        if (i == s->nblobs) { free(f); return NULL; } /* no such file */
    }
    else if (mode == MSPACK_SYS_OPEN_WRITE) {
        f->writable = 1;
    }
    else {
        free(f);
        return NULL;
    }
    s->open_handles++;
    return (struct mspack_file *) f;
}

static void fz_close(struct mspack_file *file) {
    struct fz_file *f = (struct fz_file *) file;
    if (!f) return;
    f->sys->open_handles--;
    free(f);
}

static int fz_read(struct mspack_file *file, void *buffer, int bytes) {
    struct fz_file *f = (struct fz_file *) file;
    struct fz_system *s;
    off_t avail;

    if (!f || !buffer || bytes < 0) return -1;
    s = f->sys;
    if (f->writable) return -1;
    if (fz_fault(s, &s->n_read, s->fail_read)) return -1;
    if (f->pos >= f->len) return 0;
    avail = f->len - f->pos;
    if ((off_t) bytes > avail) bytes = (int) avail;
    if ((s->flags & FZ_F_SHORT_READ) && bytes > 1) {
        bytes = 1 + (int) (fz_rand(s) % (uint32_t) bytes);
    }
    memcpy(buffer, f->data + f->pos, (size_t) bytes);
    f->pos += bytes;
    return bytes;
}

static int fz_write(struct mspack_file *file, void *buffer, int bytes) {
    struct fz_file *f = (struct fz_file *) file;
    struct fz_system *s;
    const uint8_t *p = (const uint8_t *) buffer;
    uint32_t sum = 0;
    int i;

    if (!f || !buffer || bytes < 0) return -1;
    s = f->sys;
    if (!f->writable) return -1;
    if (fz_fault(s, &s->n_write, s->fail_write)) return -1;
    if ((s->flags & FZ_F_SHORT_WRITE) && bytes > 1) {
        bytes = 1 + (int) (fz_rand(s) % (uint32_t) bytes);
    }
    if (s->total_out + (uint64_t) bytes > FZ_MAX_OUTPUT) return -1;

    /* read every output byte, so the sanitizers check it */
#ifdef FZ_MSAN
    __msan_check_mem_is_initialized(buffer, (size_t) bytes);
#endif
    for (i = 0; i < bytes; i++) sum = (sum << 1 | sum >> 31) ^ p[i];
    fz_sink_sum ^= sum;

    s->total_out += (uint64_t) bytes;
    f->pos += bytes;
    if (f->pos > f->len) f->len = f->pos;
    return bytes;
}

static int fz_seek(struct mspack_file *file, off_t offset, int mode) {
    struct fz_file *f = (struct fz_file *) file;
    struct fz_system *s;
    off_t base, target;

    if (!f) return -1;
    s = f->sys;
    if (fz_fault(s, &s->n_seek, s->fail_seek)) return -1;
    switch (mode) {
    case MSPACK_SYS_SEEK_START: base = 0;      break;
    case MSPACK_SYS_SEEK_CUR:   base = f->pos; break;
    case MSPACK_SYS_SEEK_END:   base = f->len; break;
    default: return -1;
    }
    if (__builtin_add_overflow(base, offset, &target)) return -1;
    if (target < 0) return -1;
    /* like fseeko(), seeking beyond the end of the file is not an error */
    f->pos = target;
    return 0;
}

static off_t fz_tell(struct mspack_file *file) {
    struct fz_file *f = (struct fz_file *) file;
    return f ? f->pos : 0;
}

static void fz_message(struct mspack_file *file, const char *format, ...) {
    /* format the message (and throw it away), to check the arguments */
    char buf[256];
    va_list ap;
    (void) file;
    va_start(ap, format);
    vsnprintf(buf, sizeof(buf), format, ap);
    va_end(ap);
    fz_sink_sum ^= (uint32_t) buf[0];
}

static void *fz_alloc(struct mspack_system *self, size_t bytes) {
    struct fz_system *s = (struct fz_system *) self;
    if (!s) return NULL;
    if (s->magic != FZ_MAGIC) fz_die("alloc() called with a foreign system");
    if (fz_fault(s, &s->n_alloc, s->fail_alloc)) return NULL;
    if (bytes > FZ_MAX_ALLOC) return NULL;
    return malloc(bytes); /* deliberately not zeroed */
}

static void fz_free(void *ptr) {
    free(ptr);
}

static void fz_copy(void *src, void *dest, size_t bytes) {
    memcpy(dest, src, bytes);
}

/* reads the control block. Returns the number of bytes it used, or 0 if
 * the input is too short to hold one. */
static size_t fz_init(struct fz_system *s, const uint8_t *data, size_t size) {
    if (size < FZ_CTRL_SIZE) return 0;
    memset(s, 0, sizeof(*s));
    s->base.open    = fz_open;
    s->base.close   = fz_close;
    s->base.read    = fz_read;
    s->base.write   = fz_write;
    s->base.seek    = fz_seek;
    s->base.tell    = fz_tell;
    s->base.message = fz_message;
    s->base.alloc   = fz_alloc;
    s->base.free    = fz_free;
    s->base.copy    = fz_copy;
    s->base.null_ptr = NULL;
    s->magic      = FZ_MAGIC;
    s->flags      = data[0];
    s->opt[0]     = data[1];
    s->opt[1]     = data[2];
    s->opt[2]     = data[3];
    s->fail_read  = (uint32_t) data[4] | ((uint32_t) data[5] << 8);
    s->fail_alloc = (uint32_t) data[6] | ((uint32_t) data[7] << 8);
    s->fail_write = (uint32_t) data[8] | ((uint32_t) data[9] << 8);
    s->fail_seek  = data[10];
    s->fail_open  = data[11];
    s->rng        = 0x9E3779B9u ^ ((uint32_t) data[1] << 16) ^ data[0];
    return FZ_CTRL_SIZE;
}

/* registers a readable in-memory file */
static void fz_add_blob(struct fz_system *s, const char *name,
                        const uint8_t *data, size_t len)
{
    static const uint8_t empty = 0;
    if (s->nblobs >= FZ_MAX_BLOBS) fz_die("too many blobs");
    s->blobs[s->nblobs].name = name;
    s->blobs[s->nblobs].data = data ? data : &empty;
    s->blobs[s->nblobs].len  = len;
    s->nblobs++;
}

/* splits the payload on FZ_SEP into at most max parts; the last part takes
 * whatever is left. Returns the number of parts (at least 1). */
static int fz_split(const uint8_t *data, size_t size, int max,
                    const uint8_t **part, size_t *part_len)
{
    int n = 0;
    size_t start = 0, i = 0;
    while (n < max - 1 && i + FZ_SEP_LEN <= size) {
        if (memcmp(&data[i], FZ_SEP, FZ_SEP_LEN) == 0) {
            part[n] = &data[start];
            part_len[n] = i - start;
            n++;
            i += FZ_SEP_LEN;
            start = i;
        }
        else {
            i++;
        }
    }
    part[n] = &data[start];
    part_len[n] = size - start;
    return n + 1;
}

/* call at the end of every execution: the library must have closed every
 * file it opened, whatever went wrong */
static void fz_finish(struct fz_system *s) {
    if (s->open_handles != 0) fz_die("file handle leaked or closed twice");
}

/* input buffer sizes worth trying: tiny ones stress buffer refills */
static int fz_bufsize(unsigned int pick) {
    static const int sizes[8] = { 4096, 4, 6, 16, 64, 256, 1024, 32768 };
    return sizes[pick & 7];
}

#endif
