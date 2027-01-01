#ifndef SC_MEMFILE_H
#define SC_MEMFILE_H

/*
 * sc_memfile.h
 * One file interface over four storage strategies.
 *
 * @sc_version 0.10.0
 *
 * Modes
 *   SC_MEMFILE_MEMORY_VOLATILE   load into memory, discard changes on close
 *   SC_MEMFILE_MEMORY_WRITEBACK  load into memory, save on flush and close
 *   SC_MEMFILE_MEMORY_WRITETHRU  load into memory, every write also hits disk
 *   SC_MEMFILE_CLASSIC           ordinary FILE* access, nothing cached
 *
 * In the memory modes a file that does not exist counts as empty. Any other
 * error (no permission, for example) fails the open: an unreadable file is
 * never mistaken for an empty one and overwritten.
 *
 * WRITEBACK saves to a temporary file and then swaps it in, so a crash or a
 * full disk leaves the previous version intact.
 *
 * ALWAYS check the result of sc_memfile_close(). If it returns -1 the changes
 * were not saved; the memfile stays open so you can retry, or give up with
 * sc_memfile_discard().
 */

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "sc_raii.h"

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <io.h>
#else
#  include <sys/stat.h>
#  include <unistd.h>
#endif

SC_HEADER_BEGIN

typedef enum sc_memfile_mode {
    SC_MEMFILE_MEMORY_VOLATILE  = 1,
    SC_MEMFILE_MEMORY_WRITEBACK = 2,
    SC_MEMFILE_MEMORY_WRITETHRU = 3,
    SC_MEMFILE_CLASSIC          = 4
} sc_memfile_mode_t;

typedef enum sc_memfile_open_result {
    SC_MEMFILE_OPEN_OK               = 0,
    SC_MEMFILE_OPEN_INVALID_ARGUMENT = -1,
    SC_MEMFILE_OPEN_IO_ERROR         = -2,
    SC_MEMFILE_OPEN_OUT_OF_MEMORY    = -3,
    SC_MEMFILE_OPEN_INVALID_MODE     = -4
} sc_memfile_open_result_t;

/* A zeroed sc_memfile_t is a closed file; every function accepts it. */
typedef struct sc_memfile {
    sc_memfile_mode_t requested_mode;
    sc_memfile_mode_t active_mode;
    char    *path;
    FILE    *fp;          /* CLASSIC and WRITETHRU */
    uint8_t *data;        /* memory modes */
    size_t   size;
    size_t   capacity;
    size_t   pos;
    int      dirty;
} sc_memfile_t;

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

static inline int _sc_memfile_file_size(FILE *fp, size_t *out_size) {
    if (_sc_memfile_fseek(fp, 0, SEEK_END) != 0) return -1;
    int64_t end = _sc_memfile_ftell(fp);
    if (end < 0 || (uint64_t)end > SIZE_MAX) return -1;
    if (_sc_memfile_fseek(fp, 0, SEEK_SET) != 0) return -1;
    *out_size = (size_t)end;
    return 0;
}

static inline char *_sc_memfile_concat(const char *a, const char *b) {
    size_t la = strlen(a), lb = strlen(b), total;
    if (sc_size_add(la, lb + 1, &total) != 0) return NULL;
    char *p = (char*)SC_ALLOC(total);
    if (!p) return NULL;
    memcpy(p, a, la);
    memcpy(p + la, b, lb + 1);
    return p;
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

/* Push stdio's buffer all the way to the disk. */
static inline int _sc_memfile_sync(FILE *fp) {
    if (fflush(fp) != 0) return -1;
#ifdef _WIN32
    return _commit(_fileno(fp)) == 0 ? 0 : -1;
#else
    return fsync(fileno(fp)) == 0 ? 0 : -1;
#endif
}

/* Replace the contents of `path` in one step: the file holds either the old
 * or the new data, never a mixture. */
static inline int _sc_memfile_save(const char *path, const uint8_t *data, size_t len) {
    int rc = -1;
    const char *target = path;
#ifndef _WIN32
    /* Follow a symbolic link so that the link itself survives. */
    char *resolved = realpath(path, NULL);
    if (resolved) target = resolved;
#endif
    char *temp = _sc_memfile_concat(target, ".sc-tmp");
    FILE *fp   = temp ? fopen(temp, "wb") : NULL;
    if (fp) {
        int ok = (len == 0 || fwrite(data, 1, len, fp) == len);
#ifndef _WIN32
        struct stat st;
        if (ok && stat(target, &st) == 0) ok = fchmod(fileno(fp), st.st_mode & 07777) == 0;
#endif
        ok = ok && _sc_memfile_sync(fp) == 0;
        ok = (fclose(fp) == 0) && ok;
        if (ok) {
#ifdef _WIN32
            /* ReplaceFile keeps the target's permissions but needs it to exist. */
            ok = ReplaceFileA(target, temp, NULL, REPLACEFILE_IGNORE_MERGE_ERRORS, NULL, NULL)
              || MoveFileExA(temp, target, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
            ok = rename(temp, target) == 0;
#endif
        }
        if (ok) rc = 0;
        else    (void)remove(temp);
    }
    SC_FREE(temp);
#ifndef _WIN32
    free(resolved);
#endif
    return rc;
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
    SC_FREE(mf->data);
    SC_FREE(mf->path);
    memset(mf, 0, sizeof *mf);
}

static inline sc_memfile_open_result_t _sc_memfile_load(sc_memfile_t *mf) {
    FILE *f = fopen(mf->path, "rb");
    if (!f) return errno == ENOENT ? SC_MEMFILE_OPEN_OK : SC_MEMFILE_OPEN_IO_ERROR;

    sc_memfile_open_result_t rc = SC_MEMFILE_OPEN_OK;
    size_t size = 0;
    int regular = 1;
#ifndef _WIN32
    /* fopen() happily opens a directory for reading on POSIX. */
    struct stat st;
    regular = fstat(fileno(f), &st) == 0 && S_ISREG(st.st_mode);
#endif
    if (!regular || _sc_memfile_file_size(f, &size) != 0) {
        rc = SC_MEMFILE_OPEN_IO_ERROR;
    } else if (size > 0) {
        if (_sc_memfile_reserve(mf, size) != 0)          rc = SC_MEMFILE_OPEN_OUT_OF_MEMORY;
        else if (fread(mf->data, 1, size, f) != size)    rc = SC_MEMFILE_OPEN_IO_ERROR;
        else                                             mf->size = size;
    }
    (void)fclose(f);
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
    if (open_mode != SC_MEMFILE_CLASSIC && !_sc_memfile_is_memory_mode(open_mode))
        return SC_MEMFILE_OPEN_INVALID_MODE;

    mf->requested_mode = open_mode;
    mf->active_mode    = open_mode;
    mf->path = _sc_memfile_concat(path, "");
    if (!mf->path) { memset(mf, 0, sizeof *mf); return SC_MEMFILE_OPEN_OUT_OF_MEMORY; }

    sc_memfile_open_result_t rc = SC_MEMFILE_OPEN_OK;
    if (open_mode == SC_MEMFILE_CLASSIC) {
        if (!mode) mode = "rb+";
        mf->fp = (mode[0] == 'r' && strchr(mode, '+')) ? _sc_memfile_open_or_create(path, mode)
                                                       : fopen(path, mode);
        if (!mf->fp) rc = SC_MEMFILE_OPEN_IO_ERROR;
    } else {
        rc = _sc_memfile_load(mf);
        if (rc == SC_MEMFILE_OPEN_OK && open_mode == SC_MEMFILE_MEMORY_WRITETHRU) {
            mf->fp = _sc_memfile_open_or_create(path, "rb+");
            if (!mf->fp) rc = SC_MEMFILE_OPEN_IO_ERROR;
        }
    }
    if (rc != SC_MEMFILE_OPEN_OK) _sc_memfile_release(mf);
    return rc;
}

/* Make pending changes permanent. In VOLATILE mode there is nothing to do. */
static inline int sc_memfile_flush(sc_memfile_t *mf) {
    if (!mf || !mf->path) return -1;
    if (mf->fp) return fflush(mf->fp) == 0 ? 0 : -1;
    if (mf->active_mode == SC_MEMFILE_MEMORY_WRITEBACK && mf->dirty) {
        if (_sc_memfile_save(mf->path, mf->data, mf->size) != 0) return -1;
        mf->dirty = 0;
    }
    return 0;
}

/* Save if the mode calls for it, then close. On -1 the file is still open and
 * its data still in memory. Closing a closed memfile returns 0. */
static inline int sc_memfile_close(sc_memfile_t *mf) {
    if (!mf) return -1;
    if (!mf->path) return 0;
    if (sc_memfile_flush(mf) != 0) return -1;
    _sc_memfile_release(mf);
    return 0;
}

/* Close without saving. Writes already made in CLASSIC or WRITETHRU mode stay. */
static inline void sc_memfile_discard(sc_memfile_t *mf) {
    if (mf) _sc_memfile_release(mf);
}

/* ======================================================================
 * Read, write, seek: same meaning as fread, fwrite, fseek and ftell
 * ====================================================================== */
static inline size_t sc_memfile_read(void *ptr, size_t size, size_t count, sc_memfile_t *mf) {
    if (!mf || !mf->path || !ptr || size == 0 || count == 0) return 0;
    if (mf->active_mode == SC_MEMFILE_CLASSIC) return fread(ptr, size, count, mf->fp);

    if (mf->pos >= mf->size) return 0;
    size_t avail = mf->size - mf->pos;
    size_t items = avail / size < count ? avail / size : count;
    size_t bytes = items < count ? avail : items * size;   /* like fread, use up a partial item */
    memcpy(ptr, mf->data + mf->pos, bytes);
    mf->pos += bytes;
    return items;
}

/* All or nothing in the memory modes: returns count or 0. */
static inline size_t sc_memfile_write(const void *ptr, size_t size, size_t count,
                                      sc_memfile_t *mf) {
    if (!mf || !mf->path || !ptr || size == 0 || count == 0) return 0;
    if (mf->active_mode == SC_MEMFILE_CLASSIC) return fwrite(ptr, size, count, mf->fp);

    size_t total, end;
    if (sc_size_mul(size, count, &total) != 0 || sc_size_add(mf->pos, total, &end) != 0) return 0;
    if (_sc_memfile_reserve(mf, end) != 0) return 0;

    if (mf->active_mode == SC_MEMFILE_MEMORY_WRITETHRU) {
        /* Disk first, so memory never claims something the disk refused. */
        if (_sc_memfile_fseek(mf->fp, (int64_t)mf->pos, SEEK_SET) != 0 ||
            fwrite(ptr, 1, total, mf->fp) != total || fflush(mf->fp) != 0) return 0;
    }
    if (mf->pos > mf->size) memset(mf->data + mf->size, 0, mf->pos - mf->size);
    memcpy(mf->data + mf->pos, ptr, total);
    mf->pos = end;
    if (mf->size < end) mf->size = end;
    mf->dirty = 1;
    return count;
}

static inline int sc_memfile_seek(sc_memfile_t *mf, long offset, int origin) {
    if (!mf || !mf->path) return -1;
    if (mf->active_mode == SC_MEMFILE_CLASSIC) return fseek(mf->fp, offset, origin);

    size_t base;
    if      (origin == SEEK_SET) base = 0;
    else if (origin == SEEK_CUR) base = mf->pos;
    else if (origin == SEEK_END) base = mf->size;
    else return -1;

    if (offset >= 0) {
        if (sc_size_add(base, (size_t)offset, &base) != 0) return -1;
    } else {
        size_t back = (size_t)(-(offset + 1)) + 1;
        if (back > base) return -1;
        base -= back;
    }
    mf->pos = base;
    return 0;
}

/* -1 on error, or if the position does not fit in a long. */
static inline long sc_memfile_tell(sc_memfile_t *mf) {
    if (!mf || !mf->path) return -1;
    if (mf->active_mode == SC_MEMFILE_CLASSIC) return ftell(mf->fp);
    return mf->pos > (size_t)LONG_MAX ? -1 : (long)mf->pos;
}

/* ======================================================================
 * Queries
 * ====================================================================== */

/* The content in memory, valid until the next write or close. NULL in CLASSIC
 * mode and for an empty file. */
static inline const uint8_t *sc_memfile_data(const sc_memfile_t *mf) {
    return mf ? mf->data : NULL;
}

static inline size_t sc_memfile_size(const sc_memfile_t *mf) {
    if (!mf || !mf->path) return 0;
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

#define SC_MEMFILE_VERSION_MAJOR 0
#define SC_MEMFILE_VERSION_MINOR 10
#define SC_MEMFILE_VERSION_PATCH 0

#endif /* SC_MEMFILE_H */
