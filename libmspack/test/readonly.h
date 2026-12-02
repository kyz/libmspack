/* an mspack_system implementation which reads files but fakes writing them */

#include <stdio.h>
#include <stdarg.h>

struct mspack_file_p {
    FILE *fh;
    const char *filename;
};

static struct mspack_file *m_open(struct mspack_system *self, const char *filename, int mode) {
    struct mspack_file_p *fh;
    if (mode != MSPACK_SYS_OPEN_WRITE &&
        mode != MSPACK_SYS_OPEN_READ) return NULL;

    if ((fh = malloc(sizeof(struct mspack_file_p)))) {
        if (mode == MSPACK_SYS_OPEN_WRITE) {
            fh->fh = NULL;
            fh->filename = "<output>";
            return (struct mspack_file *) fh;
        }
        else {
            if ((fh->fh = fopen(filename, "rb"))) {
                fh->filename = filename;
                return (struct mspack_file *) fh;
            }
        }
        /* error - free file handle and return NULL */
        free(fh);
    }
    return NULL;
}

static void m_close(struct mspack_file *file) {
  struct mspack_file_p *self = (struct mspack_file_p *) file;
  if (self) {
      if (self->fh) fclose(self->fh);
      free(self);
  }
}

static int m_read(struct mspack_file *file, void *buffer, int bytes) {
  struct mspack_file_p *self = (struct mspack_file_p *) file;
  if (self && self->fh && buffer && bytes >= 0) {
      size_t count = fread(buffer, 1, bytes, self->fh);
      if (!ferror(self->fh)) return (int) count;
  }
  return -1;
}

static int m_write(struct mspack_file *file, void *buffer, int bytes) {
    struct mspack_file_p *self = (struct mspack_file_p *) file;
    return (!self || self->fh || !buffer || bytes < 0) ? -1 : bytes;
}

static int m_seek(struct mspack_file *file, off_t offset, int mode) {
    struct mspack_file_p *self = (struct mspack_file_p *) file;
    if (self && self->fh) {
        switch (mode) {
        case MSPACK_SYS_SEEK_START: mode = SEEK_SET; break;
        case MSPACK_SYS_SEEK_CUR:   mode = SEEK_CUR; break;
        case MSPACK_SYS_SEEK_END:   mode = SEEK_END; break;
        default: return -1;
        }
#if HAVE_FSEEKO
        return fseeko(self->fh, offset, mode);
#else
        return fseek(self->fh, offset, mode);
#endif
    }
    return -1;
}

static off_t m_tell(struct mspack_file *file) {
    struct mspack_file_p *self = (struct mspack_file_p *) file;
#if HAVE_FSEEKO
    return (self && self->fh) ? (off_t) ftello(self->fh) : 0;
#else
    return (self && self->fh) ? (off_t) ftell(self->fh) : 0;
#endif
}

static void m_msg(struct mspack_file *file, const char *format, ...) {
    va_list ap;
    if (file) {
        fprintf(stderr, "%s: ", ((struct mspack_file_p *) file)->filename);
    }
    va_start(ap, format);
    vfprintf(stderr, format, ap);
    va_end(ap);
    fputc((int) '\n', stderr);
    fflush(stderr);
}
static void *m_alloc(struct mspack_system *self, size_t bytes) {
    return malloc(bytes);
}
static void m_free(void *buffer) {
    free(buffer);
}
static void m_copy(void *src, void *dest, size_t bytes) {
    memcpy(dest, src, bytes);
}

static struct mspack_system read_only = {
    &m_open, &m_close, &m_read, &m_write, &m_seek,
    &m_tell, &m_msg, &m_alloc, &m_free, &m_copy, NULL
};
