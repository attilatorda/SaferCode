#ifndef SC_MEMFILE_H
#define SC_MEMFILE_H

/*
 * sc_memfile.h
 * One file interface over five storage strategies.
 *
 * @sc_version 2.0.1
 *
 * Modes
 *   SC_MEMFILE_MEMORY_VOLATILE   load into memory, discard changes on close
 *   SC_MEMFILE_MEMORY_WRITEBACK  load into memory, save on flush and close
 *   SC_MEMFILE_MEMORY_WRITETHRU  load into memory, every write also hits disk
 *   SC_MEMFILE_CLASSIC           ordinary FILE* access, nothing cached
 *   SC_MEMFILE_MAPPED            read-only and memory-mapped: opens at once
 *                                however large the file is, and the system
 *                                loads only the parts you look at
 *
 * Shortcuts
 *   sc_memfile_load(&mf, path)     an existing file, into memory
 *   sc_memfile_map(&mf, path)      an existing file, memory-mapped
 *   sc_memfile_create(&mf)         an empty file that exists only in memory
 *   sc_memfile_save_as(&mf, path)  write the content to any path, atomically
 *
 * In the MEMORY modes a file that does not exist counts as empty, except for
 * sc_memfile_load(). Any other error (no permission, for example) fails the
 * open: an unreadable file is never mistaken for an empty one and overwritten.
 *
 * WRITEBACK and sc_memfile_save_as() save to a temporary file, sync it and then
 * swap it in. After a crash or on a full disk the previous version is intact.
 *
 * You can replace a file that is mapped; the mapping keeps showing the old
 * content. But nobody may shorten or edit it in place meanwhile: reading a part
 * that is gone ends the program on Linux and macOS.
 *
 * ALWAYS check the result of sc_memfile_close(). If it returns -1 the changes
 * were not saved; the memfile stays open so you can retry, or give up with
 * sc_memfile_discard().
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "sc_file.h"

#ifndef _WIN32
#  include <sys/mman.h>
#endif

SC_HEADER_BEGIN

typedef enum sc_memfile_mode {
    SC_MEMFILE_MEMORY_VOLATILE  = 1,
    SC_MEMFILE_MEMORY_WRITEBACK = 2,
    SC_MEMFILE_MEMORY_WRITETHRU = 3,
    SC_MEMFILE_CLASSIC          = 4,
    SC_MEMFILE_MAPPED           = 5
} sc_memfile_mode_t;

typedef enum sc_memfile_open_result {
    SC_MEMFILE_OPEN_OK               = 0,
    SC_MEMFILE_OPEN_INVALID_ARGUMENT = -1,
    SC_MEMFILE_OPEN_IO_ERROR         = -2,
    SC_MEMFILE_OPEN_OUT_OF_MEMORY    = -3,
    SC_MEMFILE_OPEN_INVALID_MODE     = -4,
    SC_MEMFILE_OPEN_NOT_FOUND        = -5,
    SC_MEMFILE_OPEN_TOO_LARGE        = -6   /* larger than the address space */
} sc_memfile_open_result_t;

/* A zeroed sc_memfile_t is a closed file; every function accepts it. */
typedef struct sc_memfile {
    sc_memfile_mode_t requested_mode;
    sc_memfile_mode_t active_mode;   /* 0 while closed */
    char    *path;        /* NULL if the file exists only in memory */
    FILE    *fp;          /* CLASSIC and WRITETHRU */
    uint8_t *data;        /* MEMORY modes and MAPPED (read-only) */
    size_t   size;
    size_t   capacity;
    size_t   pos;
    int      dirty;
} sc_memfile_t;

static inline int sc_memfile_is_open(const sc_memfile_t *mf) {
    return mf != NULL && (int)mf->active_mode != 0;
}

/* ======================================================================
 * Internal
 * ====================================================================== */
static inline int _sc_memfile_is_memory_mode(sc_memfile_mode_t mode) {
    return mode == SC_MEMFILE_MEMORY_VOLATILE  ||
           mode == SC_MEMFILE_MEMORY_WRITEBACK ||
           mode == SC_MEMFILE_MEMORY_WRITETHRU;
}

/* long is 32 bits on Windows, so plain fseek/ftell stop at 2 GB there. */
static inline int _sc_memfile_fseek(FILE *fp, int64_t offset, int origin) {
#ifdef _WIN32
    return _fseeki64(fp, offset, origin);
#else
    return fseeko(fp, (off_t)offset, origin);
#endif
}
static inline int64_t _sc_memfile_ftell(FILE *fp) {
#ifdef _WIN32
    return _ftelli64(fp);
#else
    return (int64_t)ftello(fp);
#endif
}

static inline sc_memfile_open_result_t _sc_memfile_file_size(FILE *fp, size_t *out_size) {
    if (_sc_memfile_fseek(fp, 0, SEEK_END) != 0) return SC_MEMFILE_OPEN_IO_ERROR;
    int64_t end = _sc_memfile_ftell(fp);
    if (end < 0 || _sc_memfile_fseek(fp, 0, SEEK_SET) != 0) return SC_MEMFILE_OPEN_IO_ERROR;
    if ((uint64_t)end > SIZE_MAX) return SC_MEMFILE_OPEN_TOO_LARGE;
    *out_size = (size_t)end;
    return SC_MEMFILE_OPEN_OK;
}

static inline int _sc_memfile_reserve(sc_memfile_t *mf, size_t needed) {
    if (needed <= mf->capacity) return 0;
    size_t cap = _sc_grow_capacity(mf->capacity, needed, 64);
    uint8_t *p = (uint8_t*)SC_REALLOC(mf->data, cap);
    if (!p) return -1;
    mf->data     = p;
    mf->capacity = cap;
    return 0;
}

/* Open for update, creating the file only if it really does not exist. "x"
 * makes creation fail rather than truncate if the file appears meanwhile. */
static inline FILE *_sc_memfile_open_or_create(const char *path, const char *mode) {
    FILE *fp = fopen(path, mode);
    if (!fp && errno == ENOENT) fp = fopen(path, "wb+x");
    return fp;
}

static inline void _sc_memfile_release(sc_memfile_t *mf) {
    if (mf->fp) (void)fclose(mf->fp);
    if (mf->active_mode != SC_MEMFILE_MAPPED) SC_FREE(mf->data);
#ifdef _WIN32
    else if (mf->data) (void)UnmapViewOfFile(mf->data);
#else
    else if (mf->data) (void)munmap(mf->data, mf->size);
#endif
    SC_FREE(mf->path);
    memset(mf, 0, sizeof *mf);
}

/* Why an fopen() or open() just failed. */
static inline sc_memfile_open_result_t _sc_memfile_open_error(void) {
    return errno == ENOENT ? SC_MEMFILE_OPEN_NOT_FOUND : SC_MEMFILE_OPEN_IO_ERROR;
}

static inline sc_memfile_open_result_t _sc_memfile_read_all(sc_memfile_t *mf) {
    FILE *f = fopen(mf->path, "rb");
    if (!f) return _sc_memfile_open_error();

    sc_memfile_open_result_t rc = SC_MEMFILE_OPEN_OK;
    size_t size = 0;
    int regular = 1;
#ifndef _WIN32
    /* fopen() happily opens a directory for reading on POSIX. */
    struct stat st;
    regular = fstat(fileno(f), &st) == 0 && S_ISREG(st.st_mode);
#endif
    rc = regular ? _sc_memfile_file_size(f, &size) : SC_MEMFILE_OPEN_IO_ERROR;
    if (rc == SC_MEMFILE_OPEN_OK && size > 0) {
        if (_sc_memfile_reserve(mf, size) != 0)          rc = SC_MEMFILE_OPEN_OUT_OF_MEMORY;
        else if (fread(mf->data, 1, size, f) != size)    rc = SC_MEMFILE_OPEN_IO_ERROR;
        else                                             mf->size = size;
    }
    (void)fclose(f);
    return rc;
}

static inline sc_memfile_open_result_t _sc_memfile_map_file(sc_memfile_t *mf) {
    sc_memfile_open_result_t rc = SC_MEMFILE_OPEN_IO_ERROR;
#ifdef _WIN32
    LARGE_INTEGER size;
    HANDLE file = CreateFileA(mf->path, GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        return e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND
                   ? SC_MEMFILE_OPEN_NOT_FOUND : SC_MEMFILE_OPEN_IO_ERROR;
    }
    if (!GetFileSizeEx(file, &size)) {
        /* rc is already IO_ERROR */
    } else if ((uint64_t)size.QuadPart > SIZE_MAX) {
        rc = SC_MEMFILE_OPEN_TOO_LARGE;
    } else {
        mf->size = (size_t)size.QuadPart;
        if (mf->size == 0) {
            rc = SC_MEMFILE_OPEN_OK;             /* an empty file cannot be mapped */
        } else {
            HANDLE mapping = CreateFileMappingA(file, NULL, PAGE_READONLY, 0, 0, NULL);
            if (mapping) {
                mf->data = (uint8_t*)MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
                if (mf->data) rc = SC_MEMFILE_OPEN_OK;
                (void)CloseHandle(mapping);
            }
        }
    }
    (void)CloseHandle(file);                     /* the view stays valid */
#else
    struct stat st;
    int fd = open(mf->path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return _sc_memfile_open_error();
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        /* rc is already IO_ERROR */
    } else if ((uint64_t)st.st_size > SIZE_MAX) {
        rc = SC_MEMFILE_OPEN_TOO_LARGE;
    } else {
        mf->size = (size_t)st.st_size;
        if (mf->size == 0) {
            rc = SC_MEMFILE_OPEN_OK;             /* an empty file cannot be mapped */
        } else {
            void *view = mmap(NULL, mf->size, PROT_READ, MAP_PRIVATE, fd, 0);
            if (view != MAP_FAILED) { mf->data = (uint8_t*)view; rc = SC_MEMFILE_OPEN_OK; }
        }
    }
    (void)close(fd);                             /* the mapping stays valid */
#endif
    return rc;
}

/* ======================================================================
 * Open and close
 * ====================================================================== */

/*
 * `mode` is an fopen() mode used only by SC_MEMFILE_CLASSIC. NULL means "rb+".
 * The modes that update an existing file ("r+", "rb+", "r+b") also create it
 * when it does not exist. All other modes behave exactly as in fopen().
 *
 * On failure the memfile is left closed and nothing needs to be freed.
 */
static inline sc_memfile_open_result_t sc_memfile_open(sc_memfile_t *mf, const char *path,
                                                       const char *mode,
                                                       sc_memfile_mode_t open_mode) {
    if (!mf) return SC_MEMFILE_OPEN_INVALID_ARGUMENT;
    memset(mf, 0, sizeof *mf);
    if (!path || !path[0]) return SC_MEMFILE_OPEN_INVALID_ARGUMENT;
    if (open_mode != SC_MEMFILE_CLASSIC && open_mode != SC_MEMFILE_MAPPED &&
        !_sc_memfile_is_memory_mode(open_mode)) return SC_MEMFILE_OPEN_INVALID_MODE;

    mf->requested_mode = open_mode;
    mf->active_mode    = open_mode;
    mf->path = _sc_path_concat(path, "");
    if (!mf->path) { memset(mf, 0, sizeof *mf); return SC_MEMFILE_OPEN_OUT_OF_MEMORY; }

    sc_memfile_open_result_t rc = SC_MEMFILE_OPEN_OK;
    if (open_mode == SC_MEMFILE_CLASSIC) {
        if (!mode) mode = "rb+";
        mf->fp = (mode[0] == 'r' && strchr(mode, '+')) ? _sc_memfile_open_or_create(path, mode)
                                                       : fopen(path, mode);
        if (!mf->fp) rc = _sc_memfile_open_error();
    } else if (open_mode == SC_MEMFILE_MAPPED) {
        rc = _sc_memfile_map_file(mf);
    } else {
        rc = _sc_memfile_read_all(mf);
        if (rc == SC_MEMFILE_OPEN_NOT_FOUND) rc = SC_MEMFILE_OPEN_OK;   /* empty */
        if (rc == SC_MEMFILE_OPEN_OK && open_mode == SC_MEMFILE_MEMORY_WRITETHRU) {
            mf->fp = _sc_memfile_open_or_create(path, "rb+");
            if (!mf->fp) rc = SC_MEMFILE_OPEN_IO_ERROR;
        }
    }
    if (rc != SC_MEMFILE_OPEN_OK) _sc_memfile_release(mf);
    return rc;
}

/* Load a file into memory. Changes are not saved unless you ask for it with
 * sc_memfile_save_as(). A missing file is SC_MEMFILE_OPEN_NOT_FOUND. */
static inline sc_memfile_open_result_t sc_memfile_load(sc_memfile_t *mf, const char *path) {
    if (!mf) return SC_MEMFILE_OPEN_INVALID_ARGUMENT;
    memset(mf, 0, sizeof *mf);
    if (!path || !path[0]) return SC_MEMFILE_OPEN_INVALID_ARGUMENT;
    mf->requested_mode = mf->active_mode = SC_MEMFILE_MEMORY_VOLATILE;
    mf->path = _sc_path_concat(path, "");
    sc_memfile_open_result_t rc = mf->path ? _sc_memfile_read_all(mf)
                                           : SC_MEMFILE_OPEN_OUT_OF_MEMORY;
    if (rc != SC_MEMFILE_OPEN_OK) _sc_memfile_release(mf);
    return rc;
}

/* Map an existing file, read-only. */
static inline sc_memfile_open_result_t sc_memfile_map(sc_memfile_t *mf, const char *path) {
    return sc_memfile_open(mf, path, NULL, SC_MEMFILE_MAPPED);
}

/* Start an empty file that exists only in memory. Cannot fail. */
static inline void sc_memfile_create(sc_memfile_t *mf) {
    if (!mf) return;
    memset(mf, 0, sizeof *mf);
    mf->requested_mode = mf->active_mode = SC_MEMFILE_MEMORY_VOLATILE;
}

/* Write the whole content to `path`, which then holds either its old or the new
 * content, never a mixture, and is on the disk. The memfile does not change and
 * keeps its own path. Not for CLASSIC mode. 0, or -1 if nothing was changed. */
static inline int sc_memfile_save_as(const sc_memfile_t *mf, const char *path) {
    if (!sc_memfile_is_open(mf) || mf->active_mode == SC_MEMFILE_CLASSIC) return -1;
    return sc_file_save(path, mf->data, mf->size) == SC_FILE_OK ? 0 : -1;
}

/* Hand pending changes to the operating system, as fflush() does; in WRITEBACK
 * mode, save the file. In VOLATILE and MAPPED mode there is nothing to do. */
static inline int sc_memfile_flush(sc_memfile_t *mf) {
    if (!sc_memfile_is_open(mf)) return -1;
    if (mf->fp) return fflush(mf->fp) == 0 ? 0 : -1;
    if (mf->active_mode == SC_MEMFILE_MEMORY_WRITEBACK && mf->dirty) {
        if (sc_file_save(mf->path, mf->data, mf->size) != SC_FILE_OK) return -1;
        mf->dirty = 0;
    }
    return 0;
}

/* Like flush, but return only once the data is on the disk itself, where it
 * survives a power failure. Much slower than sc_memfile_flush(). */
static inline int sc_memfile_sync(sc_memfile_t *mf) {
    if (sc_memfile_flush(mf) != 0) return -1;
    return !mf->fp || sc_file_sync(mf->fp) == SC_FILE_OK ? 0 : -1;
}

/* Save if the mode calls for it, then close. On -1 the file is still open and
 * its data still in memory. Closing a closed memfile returns 0. */
static inline int sc_memfile_close(sc_memfile_t *mf) {
    if (!mf) return -1;
    if (!sc_memfile_is_open(mf)) return 0;
    if (sc_memfile_flush(mf) != 0) return -1;
    _sc_memfile_release(mf);
    return 0;
}

/* Close without saving. Writes already made in CLASSIC or WRITETHRU mode stay. */
static inline void sc_memfile_discard(sc_memfile_t *mf) {
    if (sc_memfile_is_open(mf)) _sc_memfile_release(mf);
}

/* ======================================================================
 * Read, write, seek: same meaning as fread, fwrite, fseek and ftell
 * ====================================================================== */
static inline size_t sc_memfile_read(void *ptr, size_t size, size_t count, sc_memfile_t *mf) {
    if (!sc_memfile_is_open(mf) || !ptr || size == 0 || count == 0) return 0;
    if (mf->active_mode == SC_MEMFILE_CLASSIC) return fread(ptr, size, count, mf->fp);

    if (mf->pos >= mf->size) return 0;
    size_t avail = mf->size - mf->pos;
    size_t items = avail / size < count ? avail / size : count;
    size_t bytes = items < count ? avail : items * size;   /* like fread, use up a partial item */
    memcpy(ptr, mf->data + mf->pos, bytes);
    mf->pos += bytes;
    return items;
}

/* All or nothing in the MEMORY modes: returns count or 0. MAPPED is read-only. */
static inline size_t sc_memfile_write(const void *ptr, size_t size, size_t count,
                                      sc_memfile_t *mf) {
    if (!sc_memfile_is_open(mf) || !ptr || size == 0 || count == 0) return 0;
    if (mf->active_mode == SC_MEMFILE_CLASSIC) return fwrite(ptr, size, count, mf->fp);
    if (mf->active_mode == SC_MEMFILE_MAPPED)  return 0;

    size_t total, end;
    if (sc_size_mul(size, count, &total) != 0 || sc_size_add(mf->pos, total, &end) != 0) return 0;
    /* The data may be a part of this file, which moves when it grows. */
    size_t inside = (uintptr_t)ptr - (uintptr_t)mf->data;
    if (_sc_memfile_reserve(mf, end) != 0) return 0;
    if (inside < mf->size) ptr = mf->data + inside;

    if (mf->active_mode == SC_MEMFILE_MEMORY_WRITETHRU) {
        /* Disk first, so memory never claims something the disk refused. */
        if (_sc_memfile_fseek(mf->fp, (int64_t)mf->pos, SEEK_SET) != 0 ||
            fwrite(ptr, 1, total, mf->fp) != total || fflush(mf->fp) != 0) return 0;
    }
    if (mf->pos > mf->size) memset(mf->data + mf->size, 0, mf->pos - mf->size);
    memmove(mf->data + mf->pos, ptr, total);
    mf->pos = end;
    if (mf->size < end) mf->size = end;
    mf->dirty = 1;
    return count;
}

/* printf() into the file. Returns the number of bytes, or -1. */
SC_PRINTF_LIKE(2, 3)
static inline int sc_memfile_printf(sc_memfile_t *mf, const char *fmt, ...) {
    va_list args, again;
    if (!sc_memfile_is_open(mf) || !fmt) return -1;
    va_start(args, fmt);
    va_copy(again, args);
    int len = vsnprintf(NULL, 0, fmt, args);
    va_end(args);
    char *text = len < 0 ? NULL : (char*)SC_ALLOC((size_t)len + 1);
    if (text) (void)vsnprintf(text, (size_t)len + 1, fmt, again);
    va_end(again);
    if (!text) return -1;
    int ok = len == 0 || sc_memfile_write(text, 1, (size_t)len, mf) == (size_t)len;
    SC_FREE(text);
    return ok ? len : -1;
}

/* Read a line like fgets(): up to out_size - 1 bytes, including the newline.
 * NULL at the end of the file. */
static inline char *sc_memfile_gets(char *out, int out_size, sc_memfile_t *mf) {
    if (!sc_memfile_is_open(mf) || !out || out_size < 1) return NULL;
    if (mf->active_mode == SC_MEMFILE_CLASSIC) return fgets(out, out_size, mf->fp);
    if (mf->pos >= mf->size) return NULL;
    size_t n = mf->size - mf->pos;
    if (n > (size_t)out_size - 1) n = (size_t)out_size - 1;
    const uint8_t *start = mf->data + mf->pos;
    const uint8_t *newline = n > 0 ? (const uint8_t*)memchr(start, '\n', n) : NULL;
    if (newline) n = (size_t)(newline - start) + 1;
    memcpy(out, start, n);
    out[n] = '\0';
    mf->pos += n;
    return out;
}

static inline int sc_memfile_seek(sc_memfile_t *mf, int64_t offset, int origin) {
    if (!sc_memfile_is_open(mf)) return -1;
    if (mf->active_mode == SC_MEMFILE_CLASSIC) return _sc_memfile_fseek(mf->fp, offset, origin);

    size_t base;
    if      (origin == SEEK_SET) base = 0;
    else if (origin == SEEK_CUR) base = mf->pos;
    else if (origin == SEEK_END) base = mf->size;
    else return -1;

    if (offset >= 0) {
        if ((uint64_t)offset > SIZE_MAX || sc_size_add(base, (size_t)offset, &base) != 0) return -1;
    } else {
        uint64_t back = (uint64_t)(-(offset + 1)) + 1;
        if (back > base) return -1;
        base -= (size_t)back;
    }
    mf->pos = base;
    return 0;
}

/* The position, or -1 on error. */
static inline int64_t sc_memfile_tell(sc_memfile_t *mf) {
    if (!sc_memfile_is_open(mf)) return -1;
    if (mf->active_mode == SC_MEMFILE_CLASSIC) return _sc_memfile_ftell(mf->fp);
    return (uint64_t)mf->pos > INT64_MAX ? -1 : (int64_t)mf->pos;
}

/* ======================================================================
 * Size
 * ====================================================================== */

/* MEMORY modes: make room for a file of `size` bytes, so that writing up to
 * there cannot run out of memory. The other modes need no room: returns 0. */
static inline int sc_memfile_reserve(sc_memfile_t *mf, size_t size) {
    if (!sc_memfile_is_open(mf)) return -1;
    return _sc_memfile_is_memory_mode(mf->active_mode) ? _sc_memfile_reserve(mf, size) : 0;
}

/* Cut off the end of the file, or extend it with zeros. The position stays. */
static inline int sc_memfile_truncate(sc_memfile_t *mf, size_t size) {
    if (!sc_memfile_is_open(mf) || mf->active_mode == SC_MEMFILE_MAPPED) return -1;
    if (mf->active_mode != SC_MEMFILE_CLASSIC && _sc_memfile_reserve(mf, size) != 0) return -1;
    if (mf->fp) {
#ifdef _WIN32
        int fd = _fileno(mf->fp);
#else
        int fd = fileno(mf->fp);
#endif
        /* Seeking to where we are empties stdio's buffer in both directions. */
        if (_sc_memfile_fseek(mf->fp, 0, SEEK_CUR) != 0 || fflush(mf->fp) != 0 ||
            _sc_fd_resize(fd, size) != SC_FILE_OK) return -1;
    }
    if (mf->active_mode == SC_MEMFILE_CLASSIC) return 0;
    if (size > mf->size) memset(mf->data + mf->size, 0, size - mf->size);
    mf->size  = size;
    mf->dirty = 1;
    return 0;
}

/* ======================================================================
 * Queries
 * ====================================================================== */

/* The content in memory, valid until the next write or close. NULL in CLASSIC
 * mode, and it can be NULL for an empty file. */
static inline const uint8_t *sc_memfile_data(const sc_memfile_t *mf) {
    return mf ? mf->data : NULL;
}

static inline size_t sc_memfile_size(const sc_memfile_t *mf) {
    if (!sc_memfile_is_open(mf)) return 0;
    if (mf->active_mode != SC_MEMFILE_CLASSIC) return mf->size;
    int64_t cur = _sc_memfile_ftell(mf->fp);
    if (cur < 0 || _sc_memfile_fseek(mf->fp, 0, SEEK_END) != 0) return 0;
    int64_t end = _sc_memfile_ftell(mf->fp);
    (void)_sc_memfile_fseek(mf->fp, cur, SEEK_SET);
    return end > 0 ? (size_t)end : 0;
}

static inline sc_memfile_mode_t sc_memfile_mode(const sc_memfile_t *mf) {
    return mf ? mf->active_mode : SC_MEMFILE_CLASSIC;
}

SC_HEADER_END

#define SC_MEMFILE_VERSION_MAJOR 2
#define SC_MEMFILE_VERSION_MINOR 0
#define SC_MEMFILE_VERSION_PATCH 1

#endif /* SC_MEMFILE_H */
