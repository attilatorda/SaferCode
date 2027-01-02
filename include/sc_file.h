#ifndef SC_FILE_H
#define SC_FILE_H

/*
 * sc_file.h
 * File operations that survive a crash, and a lock between processes.
 *
 * @sc_version 2.0.1
 *
 * fclose() and rename() only hand data to the operating system. After a power
 * failure a file can be empty although every call succeeded. These functions
 * return once the data is on the disk:
 *
 *   sc_file_save("settings.ini", text, strlen(text));   // all or nothing
 *
 * To read a file, change it and save it again is more than one step. A lock keeps
 * others out meanwhile:
 *
 *   sc_file_lock_t lock;
 *   if (sc_file_lock(&lock, "data.db.lock") == SC_FILE_OK) {
 *       ...
 *       sc_file_unlock(&lock);
 *   }
 *
 * Paths have the same encoding as in fopen().
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "sc_alloc.h"

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <fcntl.h>
#  include <io.h>
#else
#  include <fcntl.h>
#  include <sys/file.h>
#  include <sys/stat.h>
#  include <unistd.h>
#  ifndef O_CLOEXEC
#    error "POSIX functions are hidden. Include SaferCode before any system header, or use -std=gnu11."
#  endif
#endif

/* Windows cannot replace a file while another program has it open. Wait this
 * long for it to be closed before giving up. */
#ifndef SC_FILE_RETRY_MS
#  define SC_FILE_RETRY_MS 1000
#endif

SC_HEADER_BEGIN

enum {
    SC_FILE_OK     =  0,
    SC_FILE_ERROR  = -1,
    SC_FILE_LOCKED = -2    /* sc_file_lock: somebody else has it */
};

/* ======================================================================
 * Queries
 * ====================================================================== */

/* 1 if there is a file or directory with this name. */
static inline int sc_file_exists(const char *path) {
    if (!path) return 0;
#ifdef _WIN32
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
#else
    struct stat st;
    return stat(path, &st) == 0;
#endif
}

/* The size in bytes. An error for anything but a regular file. */
static inline int sc_file_size(const char *path, uint64_t *size) {
    if (!path || !size) return SC_FILE_ERROR;
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &a) ||
        (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return SC_FILE_ERROR;
    *size = (uint64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow;
#else
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return SC_FILE_ERROR;
    *size = (uint64_t)st.st_size;
#endif
    return SC_FILE_OK;
}

/* ======================================================================
 * Getting data onto the disk
 * ====================================================================== */
#ifndef _WIN32
static inline int _sc_fd_sync(int fd) {
#  ifdef F_FULLFSYNC
    if (fcntl(fd, F_FULLFSYNC) == 0) return SC_FILE_OK;   /* macOS: fsync stops at the drive */
#  endif
    return fsync(fd) == 0 ? SC_FILE_OK : SC_FILE_ERROR;
}
#endif

/* Write everything buffered in fp to the disk itself. */
static inline int sc_file_sync(FILE *fp) {
    if (!fp || fflush(fp) != 0) return SC_FILE_ERROR;
#ifdef _WIN32
    return _commit(_fileno(fp)) == 0 ? SC_FILE_OK : SC_FILE_ERROR;
#else
    return _sc_fd_sync(fileno(fp));
#endif
}

/* After creating a file, make its name durable too: sync the directory that
 * contains `path`. Windows journals names, so there is nothing to do there. */
static inline int sc_file_sync_dir(const char *path) {
    if (!path) return SC_FILE_ERROR;
#ifndef _WIN32
    const char *slash = strrchr(path, '/');
    size_t len = slash == NULL ? 0 : slash == path ? 1 : (size_t)(slash - path);
    char *dir  = (char*)SC_ALLOC(len + 2);
    if (!dir) return SC_FILE_ERROR;
    memcpy(dir, len ? path : ".", len ? len : 1);
    dir[len ? len : 1] = '\0';
    int fd = open(dir, O_RDONLY | O_CLOEXEC);
    SC_FREE(dir);
    if (fd < 0) return SC_FILE_ERROR;
    (void)fsync(fd);             /* some file systems cannot sync a directory */
    (void)close(fd);
#endif
    return SC_FILE_OK;
}

static inline int _sc_file_move_over(const char *from, const char *to, int keep_attributes) {
#ifdef _WIN32
    /* Often that program is a virus scanner or indexer, and done in no time. */
    for (DWORD waited = 0, wait = 1; ; waited += wait, wait = wait < 32 ? wait * 2 : wait) {
        /* ReplaceFile keeps the target's permissions but needs it to exist. */
        if (keep_attributes &&
            ReplaceFileA(to, from, NULL, REPLACEFILE_IGNORE_MERGE_ERRORS, NULL, NULL)) {
            HANDLE h = CreateFileA(to, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE |
                                   FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
            if (h != INVALID_HANDLE_VALUE) { (void)FlushFileBuffers(h); (void)CloseHandle(h); }
            return SC_FILE_OK;
        }
        if (MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return SC_FILE_OK;
        DWORD e = GetLastError(), attributes = GetFileAttributesA(to);
        if ((e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED) || waited >= SC_FILE_RETRY_MS)
            return SC_FILE_ERROR;
        if (attributes != INVALID_FILE_ATTRIBUTES &&
            (attributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_DIRECTORY)))
            return SC_FILE_ERROR;              /* waiting will not help */
        Sleep(wait);
    }
#else
    (void)keep_attributes;
    if (rename(from, to) != 0) return SC_FILE_ERROR;
    (void)sc_file_sync_dir(to);
    return SC_FILE_OK;
#endif
}

/* Rename `from` to `to`, replacing it if it exists. At every moment `to` is
 * either the old or the new file. Sync the content of `from` first. On Windows
 * this can wait up to SC_FILE_RETRY_MS if another program is using `to`. */
static inline int sc_file_replace(const char *from, const char *to) {
    return from && to ? _sc_file_move_over(from, to, 0) : SC_FILE_ERROR;
}

static inline char *_sc_path_concat(const char *a, const char *b) {
    size_t la = strlen(a), lb = strlen(b), total;
    if (sc_size_add(la, lb + 1, &total) != 0) return NULL;
    char *p = (char*)SC_ALLOC(total);
    if (!p) return NULL;
    memcpy(p, a, la);
    memcpy(p + la, b, lb + 1);
    return p;
}

#ifndef _WIN32
/* The file that a path leads to, which need not exist, or NULL. Saving must not replace
 * a symbolic link. Release it with SC_FREE. */
static inline char *_sc_file_follow(const char *path) {
    char *at = _sc_path_concat(path, "");
    for (int links = 0; at; links++) {
        char  name[4096], *next = realpath(at, NULL);
        if (next) {
            SC_FREE(at);
            at = _sc_path_concat(next, "");
            free(next);
            return at;
        }
        ssize_t length = readlink(at, name, sizeof name);
        if (length < 0) return at;                    /* a new file */
        if (links == 40 || (size_t)length == sizeof name) break;
        name[length] = '\0';
        char *slash = name[0] == '/' ? NULL : strrchr(at, '/');   /* it starts from its folder */
        if (slash) slash[1] = '\0';
        next = _sc_path_concat(slash ? at : "", name);
        SC_FREE(at);
        at = next;
    }
    SC_FREE(at);
    return NULL;
}
#endif

/* All who save the same file put it together in the same temporary file, so they have
 * to take turns. The system ends the turn of a program that dies. */
#ifdef _WIN32
/* Keeps others out with a second file, which is gone when its handle is closed.
 * INVALID_HANDLE_VALUE if it cannot be created. */
static inline HANDLE _sc_file_begin_save(const char *target) {
    char  *name = _sc_path_concat(target, ".sc-lock");
    HANDLE h    = INVALID_HANDLE_VALUE;
    for (DWORD denied = 0; name; Sleep(1)) {
        h = CreateFileA(name, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                        FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
        if (h != INVALID_HANDLE_VALUE) break;
        DWORD e = GetLastError();
        if (e == ERROR_SHARING_VIOLATION) continue;
        /* While it is being deleted, access is denied. If it does not exist, the folder
         * is read-only. */
        if (e != ERROR_ACCESS_DENIED || denied++ >= SC_FILE_RETRY_MS ||
            (GetFileAttributesA(name) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND &&
             denied > 20)) break;
    }
    SC_FREE(name);
    return h;
}
#else
/* Open the temporary file and lock it, with the permissions of the file that it will
 * replace, or NULL for a new one. Closing it ends the turn. */
static inline FILE *_sc_file_begin_save(const char *temp, const struct stat *old) {
    for (int missing = 0; missing < 20; ) {
        struct stat mine, now;
        int writable = 1, fd = open(temp, O_WRONLY | O_CREAT | O_CLOEXEC, old ? old->st_mode & 0777 : 0666);
        if (fd < 0 && errno == EACCES) {             /* it belongs to a read-only file */
            writable = 0;
            fd = open(temp, O_RDONLY | O_CLOEXEC);
            if (fd < 0 && errno == ENOENT) { missing++; continue; }      /* or the folder is read-only */
        }
        if (fd < 0) return NULL;
        while (flock(fd, LOCK_EX) != 0 && errno == EINTR) { }
        /* Whoever had it before has given it its final name. Then begin a new one. */
        int current = fstat(fd, &mine) == 0 && stat(temp, &now) == 0
                   && mine.st_ino == now.st_ino && mine.st_dev == now.st_dev;
        if (current && writable) {
            if (old) (void)fchmod(fd, old->st_mode & 0777);
            FILE *fp = ftruncate(fd, 0) == 0 ? fdopen(fd, "wb") : NULL;
            if (!fp) (void)close(fd);
            return fp;
        }
        if (current) (void)unlink(temp);             /* left behind by a crash */
        (void)close(fd);
    }
    return NULL;
}
#endif

/* Make `data` the whole content of `path`. After an error or a crash the file
 * has its old content. Permissions and symbolic links are kept. The new data
 * is put together in <path>.sc-tmp. If several threads or programs save the same
 * file, one waits for the other, and the last one wins. */
static inline int sc_file_save(const char *path, const void *data, size_t size) {
    if (!path || !path[0] || (!data && size > 0)) return SC_FILE_ERROR;
    int rc = SC_FILE_ERROR;
#ifdef _WIN32
    const char *target = path;
    char *temp = _sc_path_concat(target, ".sc-tmp");
    HANDLE turn = temp ? _sc_file_begin_save(target) : INVALID_HANDLE_VALUE;
    FILE  *fp   = turn != INVALID_HANDLE_VALUE ? fopen(temp, "wb") : NULL;
    if (fp) {
        int ok = size == 0 || fwrite(data, 1, size, fp) == size;
        ok = ok && sc_file_sync(fp) == SC_FILE_OK;
        ok = fclose(fp) == 0 && ok;              /* an open file cannot be renamed */
        if (ok) rc = _sc_file_move_over(temp, target, 1);
        if (rc != SC_FILE_OK) (void)remove(temp);
    }
    if (turn != INVALID_HANDLE_VALUE) (void)CloseHandle(turn);
#else
    struct stat old;
    char *target = _sc_file_follow(path);
    char *temp   = target ? _sc_path_concat(target, ".sc-tmp") : NULL;
    FILE *fp = temp ? _sc_file_begin_save(temp, stat(target, &old) == 0 ? &old : NULL) : NULL;
    if (fp) {
        int ok = size == 0 || fwrite(data, 1, size, fp) == size;
        /* Writing may have cleared some of the permissions. */
        if (ok && stat(target, &old) == 0) ok = fchmod(fileno(fp), old.st_mode & 07777) == 0;
        if (ok && sc_file_sync(fp) == SC_FILE_OK) rc = _sc_file_move_over(temp, target, 1);
        if (rc != SC_FILE_OK) (void)remove(temp);
        (void)fclose(fp);                        /* now it is the turn of the next one */
    }
    SC_FREE(target);
#endif
    SC_FREE(temp);
    return rc;
}

/* ======================================================================
 * Cutting a file short
 * ====================================================================== */
static inline int _sc_fd_resize(int fd, uint64_t size) {
    if (size > INT64_MAX) return SC_FILE_ERROR;
#ifdef _WIN32
    return _chsize_s(fd, (long long)size) == 0 ? SC_FILE_OK : SC_FILE_ERROR;
#else
    return ftruncate(fd, (off_t)size) == 0 ? SC_FILE_OK : SC_FILE_ERROR;
#endif
}

/* Set the size of an existing file: cut off its end, or extend it with zeros. */
static inline int sc_file_truncate(const char *path, uint64_t size) {
    if (!path) return SC_FILE_ERROR;
#ifdef _WIN32
    int fd = _open(path, _O_RDWR | _O_BINARY | _O_NOINHERIT);
    if (fd < 0) return SC_FILE_ERROR;
    int rc = _sc_fd_resize(fd, size);
    if (_commit(fd) != 0) rc = SC_FILE_ERROR;
    (void)_close(fd);
#else
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0) return SC_FILE_ERROR;
    int rc = _sc_fd_resize(fd, size);
    if (_sc_fd_sync(fd) != SC_FILE_OK) rc = SC_FILE_ERROR;
    (void)close(fd);
#endif
    return rc;
}

/* ======================================================================
 * Lock
 * ====================================================================== */
typedef struct {
    int    held;
#ifdef _WIN32
    HANDLE handle;
#else
    int    fd;
#endif
} sc_file_lock_t;

/* Take the lock called `path`, which is created as an empty file. Returns at
 * once: SC_FILE_OK, SC_FILE_LOCKED if another lock on it is held, in this or
 * any other process, or SC_FILE_ERROR.
 *
 * Use a name of its own such as "data.db.lock", not the file you protect. The
 * operating system releases the lock if the process dies, so it is never stuck.
 * The empty file may stay behind; that does not mean it is locked. */
static inline int sc_file_lock(sc_file_lock_t *lock, const char *path) {
    if (!lock) return SC_FILE_ERROR;
    memset(lock, 0, sizeof *lock);
    if (!path || !path[0]) return SC_FILE_ERROR;
#ifdef _WIN32
    for (int attempt = 0; ; attempt++) {
        lock->handle = CreateFileA(path, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                                   FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, NULL);
        if (lock->handle != INVALID_HANDLE_VALUE) break;
        DWORD e = GetLastError();
        if (e == ERROR_SHARING_VIOLATION) return SC_FILE_LOCKED;
        /* A lock that is being released right now is "denied" for a moment. */
        if (e != ERROR_ACCESS_DENIED || attempt == 5) return SC_FILE_ERROR;
        Sleep(5);
    }
#else
    lock->fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0666);
    if (lock->fd < 0) return SC_FILE_ERROR;
    if (flock(lock->fd, LOCK_EX | LOCK_NB) != 0) {
        int locked = errno == EWOULDBLOCK;
        (void)close(lock->fd);
        return locked ? SC_FILE_LOCKED : SC_FILE_ERROR;
    }
#endif
    lock->held = 1;
    return SC_FILE_OK;
}

/* Does nothing if the lock is not held. */
static inline void sc_file_unlock(sc_file_lock_t *lock) {
    if (!lock || !lock->held) return;
#ifdef _WIN32
    (void)CloseHandle(lock->handle);
#else
    (void)close(lock->fd);       /* deleting the file here would be a race */
#endif
    memset(lock, 0, sizeof *lock);
}

SC_HEADER_END

#define SC_FILE_VERSION_MAJOR 2
#define SC_FILE_VERSION_MINOR 0
#define SC_FILE_VERSION_PATCH 1

#endif /* SC_FILE_H */
