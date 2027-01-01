#ifndef SC_LOG_H
#define SC_LOG_H

/*
 * sc_log.h
 * Logging to the console, a file, the network or the system log.
 *
 * @sc_version 1.2.0
 *
 *   sc_log_init(SC_LOG_FILE, SC_LOG_INFO, "app.log");
 *   sc_log_set_fallback(SC_LOG_CONSOLE, NULL);
 *   sc_log_message(SC_LOG_WARN, "disk %d%% full", percent);
 *   sc_log_close();
 *
 * Targets and their parameter
 *   SC_LOG_CONSOLE   NULL              standard output
 *   SC_LOG_FILE      "path"            appended to
 *   SC_LOG_NETWORK   "host:port"       one TCP connection, one line per message
 *   SC_LOG_HTTP      "host:port/path"  one POST per message; any 2xx is success
 *   SC_LOG_SYSLOG    "host:port"       one UDP packet per message (RFC 5424)
 *                    NULL              the system log of this computer, not on
 *                                      Windows
 * For IPv6 use "[::1]:port". Traffic is not encrypted.
 *
 * If the main target fails, the message goes to the fallback, if there is one.
 *
 * More options
 *   sc_log_set_format(SC_LOG_JSON)            one JSON object per line
 *   sc_log_set_rotation(10 * 1024 * 1024, 5)  app.log, app.log.1 ... app.log.5
 *   sc_log_start_async(1000, SC_LOG_WAIT)     write in a background thread
 *   sc_log_set_name("app")                    the program's name in system logs
 *
 * There is one logger per program. All functions are thread-safe. Without
 * sc_log_start_async(), a slow network target makes its callers wait (see
 * SC_LOG_TIMEOUT_MS).
 *
 * Old names: log_init, LOG_INFO and so on still work and will be removed in
 * 2.0. They are left out if LOG_DEBUG already exists (<syslog.h> defines it)
 * or if you define SC_LOG_NO_LEGACY_NAMES.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  if SC_COMPILER_MSVC || defined(_MSC_VER)
#    pragma comment(lib, "ws2_32.lib")
#  endif
#else
#  include <errno.h>
#  include <fcntl.h>
#  include <netdb.h>
#  include <netinet/in.h>
#  include <sys/select.h>
#  include <sys/socket.h>
#  include <sys/time.h>
#  include <sys/un.h>
#  include <unistd.h>
#endif

#include "sc_sync.h"
#include "sc_utf8.h"

/* Limit for connecting, sending and waiting for an HTTP reply. */
#ifndef SC_LOG_TIMEOUT_MS
#  define SC_LOG_TIMEOUT_MS 1000
#endif
/* After a failed connection, use the fallback this long before retrying. */
#ifndef SC_LOG_RETRY_SECONDS
#  define SC_LOG_RETRY_SECONDS 5
#endif
/* Where the system log of this computer listens. */
#ifndef SC_LOG_SYSLOG_PATH
#  ifdef __APPLE__
#    define SC_LOG_SYSLOG_PATH "/var/run/syslog"
#  else
#    define SC_LOG_SYSLOG_PATH "/dev/log"
#  endif
#endif

SC_HEADER_BEGIN

typedef enum {
    SC_LOG_DEBUG = 0, SC_LOG_INFO = 1, SC_LOG_WARN = 2, SC_LOG_ERROR = 3
} sc_log_level_t;

typedef enum {
    SC_LOG_FILE, SC_LOG_CONSOLE, SC_LOG_NETWORK, SC_LOG_HTTP, SC_LOG_SYSLOG
} sc_log_target_t;

typedef enum {
    SC_LOG_TEXT,              /* [2027-01-31 14:05:09] [INFO] message */
    SC_LOG_JSON               /* {"time":"2027-01-31T13:05:09.123Z","level":"INFO","message":"..."} */
} sc_log_format_t;

/* What happens if messages come faster than they can be written. */
typedef enum {
    SC_LOG_WAIT,              /* the caller waits until there is room */
    SC_LOG_DROP               /* the message is lost; the log says how many were */
} sc_log_full_t;

#ifdef _WIN32
typedef SOCKET _sc_socket_t;
#  define _SC_BAD_SOCKET INVALID_SOCKET
#else
typedef int _sc_socket_t;
#  define _SC_BAD_SOCKET (-1)
#endif

typedef struct {
    int             enabled;
    sc_log_target_t target;
    char            param[512];
    FILE           *file;
    uint64_t        file_size;
    int             sock_open;
    _sc_socket_t    sock;
    int             has_failed;       /* the last connection attempt failed... */
    time_t          failed_at;        /* ...at this time */
} _sc_log_sink_t;

/* A message and the buffer it was formatted in. There is free space around the
 * text for the time stamp and the line break. */
#define _SC_LOG_ROOM 64
typedef struct _sc_log_item {
    struct _sc_log_item *next;
    int64_t              time_ms;     /* since 1970 */
    sc_log_level_t       level;
    size_t               length;
} _sc_log_item_t;

/* For an item at the beginning of a larger buffer, pass the address of the buffer
 * and not of a member: with _FORTIFY_SOURCE, the text would be outside of it. */
static inline char *_sc_log_text(void *item) { return (char*)item + sizeof(_sc_log_item_t) + _SC_LOG_ROOM; }

typedef struct {
    _sc_mutex_t     lock;
    sc_log_level_t  min_level;
    sc_log_format_t format;
    _sc_log_sink_t  main;             /* not enabled means console */
    _sc_log_sink_t  fallback;
    uint64_t        rotate_bytes;     /* 0: never */
    unsigned        rotate_keep;
    char            name[49];
    int             winsock_started;

    /* The background thread. queue_lock is never held while writing. */
    _sc_mutex_t     queue_lock;
    _sc_cond_t      queue_filled, queue_drained;
    _sc_os_thread_t thread;
    _sc_log_item_t *first, *last;
    size_t          waiting, limit, dropped;
    sc_log_full_t   when_full;
    int             running, stopping, writing, at_exit;
} _sc_logger_t;

SC_SHARED _sc_logger_t _sc_logger = {
    .lock = _SC_MUTEX_INIT, .min_level = SC_LOG_INFO,
    .queue_lock = _SC_MUTEX_INIT, .queue_filled = _SC_COND_INIT, .queue_drained = _SC_COND_INIT
};

/* ======================================================================
 * Sockets
 * ====================================================================== */
static inline void _sc_socket_close(_sc_socket_t s) {
#ifdef _WIN32
    (void)closesocket(s);
#else
    (void)close(s);
#endif
}

/* Lock held. Winsock must be started once before any socket call. */
static inline int _sc_log_net_start(void) {
#ifdef _WIN32
    if (!_sc_logger.winsock_started) {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return -1;
        _sc_logger.winsock_started = 1;
    }
#endif
    return 0;
}

static inline int _sc_socket_set_blocking(_sc_socket_t s, int blocking) {
#ifdef _WIN32
    u_long nonblocking = blocking ? 0 : 1;
    return ioctlsocket(s, (long)FIONBIO, &nonblocking) == 0 ? 0 : -1;
#else
    int flags = fcntl(s, F_GETFL, 0);
    if (flags < 0) return -1;
    flags = blocking ? (flags & ~O_NONBLOCK) : (flags | O_NONBLOCK);
    return fcntl(s, F_SETFL, flags) == 0 ? 0 : -1;
#endif
}

/* connect() on its own can block for minutes. */
static inline int _sc_socket_connect(_sc_socket_t s, const struct sockaddr *addr, int addr_len) {
    if (_sc_socket_set_blocking(s, 0) != 0) return -1;
#ifdef _WIN32
    int rc = connect(s, addr, addr_len);
    int pending = rc != 0 && WSAGetLastError() == WSAEWOULDBLOCK;
#else
    int rc = connect(s, addr, (socklen_t)addr_len);
    int pending = rc != 0 && errno == EINPROGRESS;
    if (pending && s >= FD_SETSIZE) return -1;   /* select() cannot watch it */
#endif
    if (pending) {
        fd_set writable, failed;
        struct timeval tv;
        tv.tv_sec  = SC_LOG_TIMEOUT_MS / 1000;
        tv.tv_usec = (SC_LOG_TIMEOUT_MS % 1000) * 1000;
        FD_ZERO(&writable); FD_SET(s, &writable);
        FD_ZERO(&failed);   FD_SET(s, &failed);
        if (select((int)s + 1, NULL, &writable, &failed, &tv) > 0) {
            int err = 0;
            socklen_t len = sizeof err;
            if (getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&err, &len) == 0 && err == 0) rc = 0;
        }
    }
    if (rc != 0) return -1;
    return _sc_socket_set_blocking(s, 1);
}

static inline void _sc_socket_configure(_sc_socket_t s) {
#ifdef _WIN32
    DWORD ms = SC_LOG_TIMEOUT_MS;
    (void)setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&ms, sizeof ms);
    (void)setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&ms, sizeof ms);
#else
    struct timeval tv;
    tv.tv_sec  = SC_LOG_TIMEOUT_MS / 1000;
    tv.tv_usec = (SC_LOG_TIMEOUT_MS % 1000) * 1000;
    (void)setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    (void)setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
#  ifdef SO_NOSIGPIPE
    int on = 1;
    (void)setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#  endif
#endif
}

static inline int _sc_socket_send_all(_sc_socket_t s, const char *data, size_t len) {
#ifdef MSG_NOSIGNAL
    const int flags = MSG_NOSIGNAL;   /* a closed peer must not raise SIGPIPE */
#else
    const int flags = 0;
#endif
    while (len > 0) {
#ifdef _WIN32
        int n = send(s, data, len > INT32_MAX ? INT32_MAX : (int)len, flags);
#else
        ssize_t n = send(s, data, len, flags);
        if (n < 0 && errno == EINTR) continue;
#endif
        if (n <= 0) return -1;
        data += n;
        len  -= (size_t)n;
    }
    return 0;
}

/* Split "host:port" or "[v6]:port". The result must be a valid port and a host
 * without spaces or control characters. */
static inline int _sc_log_split_address(const char *text, size_t len,
                                        char *host, size_t host_size, char port[6]) {
    for (size_t i = 0; i < len; i++) {
        if ((unsigned char)text[i] <= ' ' || text[i] == 0x7f) return -1;
    }
    size_t colon = len;
    while (colon > 0 && text[colon - 1] != ':') colon--;
    if (colon < 2) return -1;
    size_t host_len = colon - 1, port_len = len - colon;
    if (port_len < 1 || port_len > 5) return -1;
    long value = 0;
    for (size_t i = 0; i < port_len; i++) {
        char c = text[colon + i];
        if (c < '0' || c > '9') return -1;
        value = value * 10 + (c - '0');
    }
    if (value < 1 || value > 65535) return -1;
    memcpy(port, text + colon, port_len);
    port[port_len] = '\0';

    if (host_len > 2 && text[0] == '[' && text[host_len - 1] == ']') { text++; host_len -= 2; }
    if (host_len >= host_size) return -1;
    memcpy(host, text, host_len);
    host[host_len] = '\0';
    return 0;
}

/* Connect to "host:port". The type is SOCK_STREAM (TCP) or SOCK_DGRAM (UDP). 0
 * and *out on success. */
static inline int _sc_log_connect(const char *address, size_t address_len, int type, _sc_socket_t *out) {
    char host[256], port[6];
    struct addrinfo hints, *list = NULL;
    if (_sc_log_split_address(address, address_len, host, sizeof host, port) != 0) return -1;
    if (_sc_log_net_start() != 0) return -1;
    memset(&hints, 0, sizeof hints);
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = type;
    if (getaddrinfo(host, port, &hints, &list) != 0) return -1;

    int rc = -1;
    for (struct addrinfo *ai = list; ai && rc != 0; ai = ai->ai_next) {
        _sc_socket_t s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (s == _SC_BAD_SOCKET) continue;
        _sc_socket_configure(s);
        if (_sc_socket_connect(s, ai->ai_addr, (int)ai->ai_addrlen) == 0) { *out = s; rc = 0; }
        else _sc_socket_close(s);
    }
    freeaddrinfo(list);
    return rc;
}

/* The system log of this computer. */
static inline int _sc_log_connect_local(_sc_socket_t *out) {
#ifdef _WIN32
    (void)out;
    return -1;
#else
    static const char path[] = SC_LOG_SYSLOG_PATH;
    struct sockaddr_un addr;
    _SC_STATIC_ASSERT(sizeof path <= sizeof addr.sun_path, "SC_LOG_SYSLOG_PATH is too long");
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, path, sizeof path);
    _sc_socket_t s = socket(AF_UNIX, SOCK_DGRAM, 0);
    if (s == _SC_BAD_SOCKET) return -1;
    _sc_socket_configure(s);
    if (connect(s, (const struct sockaddr*)&addr, sizeof addr) == 0) { *out = s; return 0; }
    _sc_socket_close(s);
    return -1;
#endif
}

/* ======================================================================
 * Lines: how a message looks in the log
 * ====================================================================== */
static inline const char *sc_log_level_name(sc_log_level_t level) {
    static const char *const names[] = { "DEBUG", "INFO", "WARN", "ERROR" };
    return (unsigned)level < 4u ? names[(unsigned)level] : "UNKNOWN";
}

static inline int64_t _sc_log_now(void) {
#ifdef _WIN32
    FILETIME t;
    GetSystemTimeAsFileTime(&t);      /* units of 100 ns since 1601 */
    uint64_t ticks = ((uint64_t)t.dwHighDateTime << 32) | t.dwLowDateTime;
    return (int64_t)(ticks / 10000u) - INT64_C(11644473600000);
#else
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
#endif
}

static inline struct tm _sc_log_calendar(int64_t time_ms, int utc) {
    time_t    seconds = (time_t)(time_ms / 1000);
    struct tm t;
    memset(&t, 0, sizeof t);
#ifdef _WIN32
    if (utc) (void)gmtime_s(&t, &seconds); else (void)localtime_s(&t, &seconds);
#else
    if (utc) (void)gmtime_r(&seconds, &t); else (void)localtime_r(&seconds, &t);
#endif
    return t;
}

/* 2027-01-31T13:05:09.123Z */
static inline void _sc_log_iso_time(int64_t time_ms, char *out, size_t size) {
    struct tm t = _sc_log_calendar(time_ms, 1);
    /* The remainders change nothing. They tell GCC that the text has 24 characters. */
    (void)snprintf(out, size, "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ",
                   (unsigned)(t.tm_year + 1900) % 10000u, (unsigned)(t.tm_mon + 1) % 100u,
                   (unsigned)t.tm_mday % 100u, (unsigned)t.tm_hour % 100u, (unsigned)t.tm_min % 100u,
                   (unsigned)t.tm_sec % 100u, (unsigned)(time_ms % 1000) % 1000u);
}

/* A finished line: either in the message's own buffer, in `small`, or in
 * memory that _sc_log_line_free() releases. */
typedef struct {
    char  *data;
    size_t length;
    char  *owned;
    char   small[1024];
} _sc_log_line_t;

static inline void _sc_log_line_free(_sc_log_line_t *line) { SC_RAW_FREE(line->owned); }

/* Room for `size` bytes, or as much as there is. */
static inline size_t _sc_log_line_reserve(_sc_log_line_t *line, size_t size) {
    line->data  = line->small;
    line->owned = NULL;
    if (size <= sizeof line->small) return sizeof line->small;
    line->owned = (char*)SC_RAW_MALLOC(size);
    if (!line->owned) return sizeof line->small;
    line->data = line->owned;
    return size;
}

static inline void _sc_log_line_text(_sc_log_line_t *line, _sc_log_item_t *item) {
    char      prefix[_SC_LOG_ROOM];
    struct tm t = _sc_log_calendar(item->time_ms, 0);
    int n = snprintf(prefix, sizeof prefix, "[%04d-%02d-%02d %02d:%02d:%02d] [%s] ", t.tm_year + 1900,
                     t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, sc_log_level_name(item->level));
    size_t used = n > 0 && (size_t)n < sizeof prefix ? (size_t)n : 0;
    line->owned = NULL;
    line->data  = _sc_log_text(item) - used;
    memcpy(line->data, prefix, used);
    line->length = used + item->length;
    line->data[line->length++] = '\n';
}

/* Everything that JSON does not allow in a string is escaped, and broken UTF-8
 * replaced, so that each line can always be parsed. */
static inline void _sc_log_line_json(_sc_log_line_t *line, _sc_log_item_t *item) {
    const char *text = _sc_log_text(item);
    char   stamp[40];
    size_t room = sizeof line->small, wanted;
    if (sc_size_mul(item->length, 6, &wanted) == 0 && sc_size_add(wanted, 128, &wanted) == 0)
        room = _sc_log_line_reserve(line, wanted);
    else
        (void)_sc_log_line_reserve(line, 0);
    _sc_log_iso_time(item->time_ms, stamp, sizeof stamp);
    int n = snprintf(line->data, room, "{\"time\":\"%s\",\"level\":\"%s\",\"message\":\"", stamp,
                     sc_log_level_name(item->level));
    size_t at = n > 0 ? (size_t)n : 0;
    for (size_t i = 0; i < item->length && at + 12 < room; ) {
        uint32_t c;
        i += _sc_utf8_decode(text + i, item->length - i, &c, NULL);
        const char *shorter = c == '"' ? "\\\"" : c == '\\' ? "\\\\" : c == '\n' ? "\\n" :
                              c == '\r' ? "\\r" : c == '\t' ? "\\t" : NULL;
        if (shorter) { memcpy(line->data + at, shorter, 2); at += 2; }
        else if (c < 0x20 || c == 0x7F) at += (size_t)snprintf(line->data + at, room - at, "\\u%04x", (unsigned)c);
        else at += sc_utf8_encode(c, line->data + at);
    }
    memcpy(line->data + at, "\"}\n", 3);
    line->length = at + 3;
}

/* The name of this program for system logs: printable ASCII, no spaces. */
static inline const char *_sc_log_name(void) { return _sc_logger.name[0] ? _sc_logger.name : "program"; }

static inline unsigned long _sc_log_process_id(void) {
#ifdef _WIN32
    return (unsigned long)GetCurrentProcessId();
#else
    return (unsigned long)getpid();
#endif
}

/* RFC 5424 for the network, and the older form that local system logs expect.
 * There is no line break: a message is a packet. */
static inline void _sc_log_line_syslog(_sc_log_line_t *line, _sc_log_item_t *item, int local) {
    static const int severity[] = { 7, 6, 4, 3 };
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    int  priority = 8 + ((unsigned)item->level < 4u ? severity[(unsigned)item->level] : 5);
    /* Longer packets are likely to get lost. */
    sc_view_t text = sc_utf8_cut(sc_view_n(_sc_log_text(item), item->length), 8000);
    size_t room = _sc_log_line_reserve(line, text.length + 512);
    int n;
    if (local) {
        struct tm t = _sc_log_calendar(item->time_ms, 0);
        n = snprintf(line->data, room, "<%d>%.3s %2d %02d:%02d:%02d %s[%lu]: ", priority,
                     months + 3 * (t.tm_mon % 12), t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, _sc_log_name(),
                     _sc_log_process_id());
    } else {
        char stamp[40], host[256] = "-";
        _sc_log_iso_time(item->time_ms, stamp, sizeof stamp);
        (void)_sc_log_net_start();          /* Windows needs it for gethostname() */
        if (gethostname(host, sizeof host) != 0 || !host[0]) { host[0] = '-'; host[1] = '\0'; }
        host[sizeof host - 1] = '\0';
        n = snprintf(line->data, room, "<%d>1 %s %s %s %lu - - ", priority, stamp, host, _sc_log_name(),
                     _sc_log_process_id());
    }
    size_t at = n > 0 && (size_t)n < room ? (size_t)n : 0;
    text = sc_utf8_cut(text, room - at);
    if (text.length > 0) memcpy(line->data + at, text.data, text.length);
    line->length = at + text.length;
}

/* ======================================================================
 * Sinks
 * ====================================================================== */
static inline void _sc_log_sink_close(_sc_log_sink_t *k) {
    if (k->file) (void)fclose(k->file);
    if (k->sock_open) _sc_socket_close(k->sock);
    memset(k, 0, sizeof *k);
}

/* Length of the address part of "host:port/path". */
static inline size_t _sc_log_address_len(const char *param) {
    return strcspn(param, "/");
}

static inline int _sc_log_file_open(_sc_log_sink_t *k) {
    k->file = fopen(k->param, "a");
    if (!k->file) return -1;
#ifdef _WIN32
    int64_t size = _fseeki64(k->file, 0, SEEK_END) == 0 ? _ftelli64(k->file) : 0;
#else
    off_t size = fseeko(k->file, 0, SEEK_END) == 0 ? ftello(k->file) : 0;
#endif
    k->file_size = size > 0 ? (uint64_t)size : 0;
    return 0;
}

/* app.log.1 becomes app.log.2 and so on, app.log becomes app.log.1, and a new
 * app.log begins. If a file cannot be renamed, the log just goes on in it. */
static inline void _sc_log_rotate(_sc_log_sink_t *k) {
    char from[sizeof k->param + 16], to[sizeof k->param + 16];
    unsigned keep = _sc_logger.rotate_keep;
    (void)fclose(k->file);
    k->file = NULL;
    (void)snprintf(to, sizeof to, "%s.%u", k->param, keep);
    (void)remove(keep > 0 ? to : k->param);
    for (unsigned i = keep; i > 0; i--) {
        (void)snprintf(to, sizeof to, "%s.%u", k->param, i);
        if (i > 1) (void)snprintf(from, sizeof from, "%s.%u", k->param, i - 1);
        else       (void)snprintf(from, sizeof from, "%s", k->param);
        (void)rename(from, to);
    }
    (void)_sc_log_file_open(k);
    k->file_size = 0;       /* also if that failed: try again after as many bytes */
}

/* Check the parameter and open what can be opened now. An unreachable host is
 * not an error here: messages use the fallback until it comes back. */
static inline int _sc_log_sink_open(_sc_log_sink_t *k, sc_log_target_t target, const char *param) {
    char host[256], port[6];
    memset(k, 0, sizeof *k);
    k->target = target;
    if (target != SC_LOG_CONSOLE && !(target == SC_LOG_SYSLOG && !param)) {
        size_t len = param ? strlen(param) : 0;
        if (len == 0 || len >= sizeof k->param) return -1;
        memcpy(k->param, param, len + 1);
    }
    switch (target) {
    case SC_LOG_CONSOLE:
        break;
    case SC_LOG_FILE:
        if (_sc_log_file_open(k) != 0) return -1;
        break;
    case SC_LOG_SYSLOG:
#ifdef _WIN32
        if (!param) return -1;
#else
        if (!param) break;
#endif
        /* fall through */
    case SC_LOG_NETWORK:
        if (_sc_log_split_address(k->param, strlen(k->param), host, sizeof host, port) != 0)
            return -1;
        break;
    case SC_LOG_HTTP:
        if (_sc_log_split_address(k->param, _sc_log_address_len(k->param),
                                  host, sizeof host, port) != 0) return -1;
        /* A line break in the path could smuggle in extra HTTP headers. */
        for (const char *c = k->param; *c; c++)
            if ((unsigned char)*c <= ' ' || *c == 0x7f) return -1;
        break;
    default:
        return -1;
    }
    k->enabled = 1;
    return 0;
}

/* TCP, UDP or the local system log. The connection is kept. */
static inline int _sc_log_send_socket(_sc_log_sink_t *k, const char *text, size_t len) {
    if (!k->sock_open) {
        time_t now = time(NULL);
        if (k->has_failed && now >= k->failed_at && now - k->failed_at < SC_LOG_RETRY_SECONDS)
            return -1;
        if ((k->target != SC_LOG_SYSLOG ? _sc_log_connect(k->param, strlen(k->param), SOCK_STREAM, &k->sock)
             : k->param[0]            ? _sc_log_connect(k->param, strlen(k->param), SOCK_DGRAM, &k->sock)
                                      : _sc_log_connect_local(&k->sock)) != 0) {
            k->has_failed = 1;
            k->failed_at  = now;
            return -1;
        }
        k->sock_open  = 1;
        k->has_failed = 0;
    }
    if (_sc_socket_send_all(k->sock, text, len) == 0) return 0;
    _sc_socket_close(k->sock);
    k->sock_open = 0;
    return -1;
}

static inline int _sc_log_send_http(_sc_log_sink_t *k, const char *text, size_t len) {
    size_t address_len = _sc_log_address_len(k->param);
    const char *path = k->param[address_len] ? k->param + address_len : "/";
    char header[1024];
    int header_len = snprintf(header, sizeof header,
                              "POST %s HTTP/1.1\r\n"
                              "Host: %.*s\r\n"
                              "Content-Type: %s\r\n"
                              "Content-Length: %llu\r\n"
                              "Connection: close\r\n\r\n",
                              path, (int)address_len, k->param,
                              _sc_logger.format == SC_LOG_JSON ? "application/json"
                                                               : "text/plain; charset=utf-8",
                              (unsigned long long)len);
    if (header_len <= 0 || (size_t)header_len >= sizeof header) return -1;

    _sc_socket_t s;
    if (_sc_log_connect(k->param, address_len, SOCK_STREAM, &s) != 0) return -1;
    int rc = -1;
    if (_sc_socket_send_all(s, header, (size_t)header_len) == 0 &&
        _sc_socket_send_all(s, text, len) == 0) {
        /* "HTTP/1.1 204 No Content": the class of the status is byte 9 */
        char reply[13];
        size_t got = 0;
        while (got < sizeof reply - 1) {
#ifdef _WIN32
            int n = recv(s, reply + got, (int)(sizeof reply - 1 - got), 0);
#else
            ssize_t n = recv(s, reply + got, sizeof reply - 1 - got, 0);
#endif
            if (n <= 0) break;
            got += (size_t)n;
        }
        reply[got] = '\0';
        if (got == sizeof reply - 1 && strncmp(reply, "HTTP/1.", 7) == 0 && reply[9] == '2') rc = 0;
    }
    _sc_socket_close(s);
    return rc;
}

static inline int _sc_log_stream_write(FILE *stream, const char *text, size_t len) {
    clearerr(stream);
    return fwrite(text, 1, len, stream) == len && fflush(stream) == 0 ? 0 : -1;
}

static inline int _sc_log_sink_write(_sc_log_sink_t *k, _sc_log_item_t *item) {
    _sc_log_line_t line;
    int rc = -1;
    if (k->target == SC_LOG_SYSLOG) _sc_log_line_syslog(&line, item, !k->param[0]);
    else if (_sc_logger.format == SC_LOG_JSON) _sc_log_line_json(&line, item);
    else _sc_log_line_text(&line, item);

    switch (k->target) {
    case SC_LOG_SYSLOG:
    case SC_LOG_NETWORK: rc = _sc_log_send_socket(k, line.data, line.length); break;
    case SC_LOG_HTTP:    rc = _sc_log_send_http(k, line.data, line.length); break;
    case SC_LOG_CONSOLE: rc = _sc_log_stream_write(stdout, line.data, line.length); break;
    case SC_LOG_FILE:
        if (k->file && _sc_logger.rotate_bytes > 0 && k->file_size > 0 &&
            k->file_size + line.length > _sc_logger.rotate_bytes) _sc_log_rotate(k);
        if (!k->file && _sc_log_file_open(k) != 0) break;
        rc = _sc_log_stream_write(k->file, line.data, line.length);
        k->file_size += line.length;
        break;
    }
    _sc_log_line_free(&line);
    return rc;
}

/* Lock held. */
static inline void _sc_log_emit(_sc_log_item_t *item) {
    _sc_log_sink_t console;
    _sc_log_sink_t *k = &_sc_logger.main;
    if (!k->enabled) {
        console.target = SC_LOG_CONSOLE;
        k = &console;
    }
    if (_sc_log_sink_write(k, item) != 0 && _sc_logger.fallback.enabled)
        (void)_sc_log_sink_write(&_sc_logger.fallback, item);
}

static inline void _sc_log_write(_sc_log_item_t *item) {
    _sc_mutex_lock(&_sc_logger.lock);
    _sc_log_emit(item);
    _sc_mutex_unlock(&_sc_logger.lock);
}

/* ======================================================================
 * The background thread
 * ====================================================================== */
static inline void _sc_log_write_dropped(size_t dropped) {
    union { _sc_log_item_t item; char bytes[sizeof(_sc_log_item_t) + _SC_LOG_ROOM + 64]; } u;
    int n = snprintf(_sc_log_text(u.bytes), 64, "%llu log messages were dropped",
                     (unsigned long long)dropped);
    u.item.time_ms = _sc_log_now();
    u.item.level   = SC_LOG_WARN;
    u.item.length  = n > 0 ? (size_t)n : 0;
    _sc_log_write(&u.item);
}

static inline void _sc_log_worker(void *unused) {
    (void)unused;
    _sc_mutex_lock(&_sc_logger.queue_lock);
    for (;;) {
        while (!_sc_logger.first && !_sc_logger.dropped && !_sc_logger.stopping)
            _sc_cond_wait(&_sc_logger.queue_filled, &_sc_logger.queue_lock);
        _sc_log_item_t *item = _sc_logger.first;
        size_t dropped = item ? 0 : _sc_logger.dropped;      /* after what was kept */
        if (!item && !dropped) break;
        if (item) {
            _sc_logger.first = item->next;
            if (!_sc_logger.first) _sc_logger.last = NULL;
            _sc_logger.waiting--;
        } else {
            _sc_logger.dropped = 0;
        }
        _sc_logger.writing = 1;
        _sc_mutex_unlock(&_sc_logger.queue_lock);
        if (item) _sc_log_write(item);
        else      _sc_log_write_dropped(dropped);
        SC_RAW_FREE(item);
        _sc_mutex_lock(&_sc_logger.queue_lock);
        _sc_logger.writing = 0;
        _sc_cond_broadcast(&_sc_logger.queue_drained);
    }
    _sc_mutex_unlock(&_sc_logger.queue_lock);
}

/* 1 if the background thread has taken over the message, or dropped it. */
static inline int _sc_log_enqueue(_sc_log_item_t *item) {
    int taken = 0, keep = 1;
    _sc_mutex_lock(&_sc_logger.queue_lock);
    while (_sc_logger.running && !_sc_logger.stopping && _sc_logger.waiting >= _sc_logger.limit) {
        if (_sc_logger.when_full == SC_LOG_DROP) { keep = 0; break; }
        _sc_cond_wait(&_sc_logger.queue_drained, &_sc_logger.queue_lock);
    }
    if (_sc_logger.running && !_sc_logger.stopping) {
        taken = 1;
        if (keep) {
            item->next = NULL;
            if (_sc_logger.last) _sc_logger.last->next = item; else _sc_logger.first = item;
            _sc_logger.last = item;
            _sc_logger.waiting++;
        } else {
            _sc_logger.dropped++;
        }
        _sc_cond_signal(&_sc_logger.queue_filled);
    }
    _sc_mutex_unlock(&_sc_logger.queue_lock);
    if (!keep) SC_RAW_FREE(item);
    return taken;
}

/* ======================================================================
 * Public API
 * ====================================================================== */

/* Wait until everything that was logged so far has been written. Only needed
 * after sc_log_start_async(). */
static inline void sc_log_flush(void) {
    _sc_mutex_lock(&_sc_logger.queue_lock);
    while (_sc_logger.running && (_sc_logger.first || _sc_logger.dropped || _sc_logger.writing))
        _sc_cond_wait(&_sc_logger.queue_drained, &_sc_logger.queue_lock);
    _sc_mutex_unlock(&_sc_logger.queue_lock);
}

/* Write what is waiting, end the background thread, and log directly again. */
static inline void sc_log_stop_async(void) {
    _sc_mutex_lock(&_sc_logger.queue_lock);
    int mine = _sc_logger.running && !_sc_logger.stopping;
    if (mine) {
        _sc_logger.stopping = 1;
        _sc_cond_broadcast(&_sc_logger.queue_filled);
        _sc_cond_broadcast(&_sc_logger.queue_drained);
    }
    _sc_mutex_unlock(&_sc_logger.queue_lock);
    if (!mine) return;
    _sc_thread_join(_sc_logger.thread);
    _sc_mutex_lock(&_sc_logger.queue_lock);
    _sc_logger.running = _sc_logger.stopping = 0;
    _sc_cond_broadcast(&_sc_logger.queue_drained);
    _sc_mutex_unlock(&_sc_logger.queue_lock);
}

/* From now on, sc_log_message() only puts messages into a queue, and a thread
 * in the background writes them. At most max_messages wait there. 0 on success,
 * -1 if it runs already or the thread could not be started.
 *
 * What is in the queue is written when the program returns from main() or calls
 * exit(). It is lost if the program crashes: call sc_log_flush() after messages
 * that must not get lost. */
static inline int sc_log_start_async(size_t max_messages, sc_log_full_t when_full) {
    int rc = -1;
    _sc_mutex_lock(&_sc_logger.queue_lock);
    if (!_sc_logger.running && max_messages > 0) {
        _sc_logger.limit     = max_messages;
        _sc_logger.when_full = when_full;
        if (!_sc_logger.at_exit) _sc_logger.at_exit = atexit(sc_log_stop_async) == 0;
        rc = _sc_thread_start(&_sc_logger.thread, _sc_log_worker, NULL);
        _sc_logger.running = rc == 0;
    }
    _sc_mutex_unlock(&_sc_logger.queue_lock);
    return rc;
}

/* Plain text or JSON. Not used for SC_LOG_SYSLOG, which has its own format. */
static inline void sc_log_set_format(sc_log_format_t format) {
    sc_log_flush();
    _sc_mutex_lock(&_sc_logger.lock);
    _sc_logger.format = format;
    _sc_mutex_unlock(&_sc_logger.lock);
}

/* Start a new file before one gets larger than max_bytes, and keep the last
 * `keep` files as app.log.1 (the newest) to app.log.<keep>. 0 bytes turns it
 * off. Only one program may write to the file. */
static inline void sc_log_set_rotation(uint64_t max_bytes, unsigned keep) {
    sc_log_flush();
    _sc_mutex_lock(&_sc_logger.lock);
    _sc_logger.rotate_bytes = max_bytes;
    _sc_logger.rotate_keep  = keep;
    _sc_mutex_unlock(&_sc_logger.lock);
}

/* The name of the program for SC_LOG_SYSLOG, up to 48 characters. Anything but
 * printable ASCII becomes a '_'. */
static inline void sc_log_set_name(const char *name) {
    size_t i = 0;
    _sc_mutex_lock(&_sc_logger.lock);
    for (; name && name[i] && i < sizeof _sc_logger.name - 1; i++)
        _sc_logger.name[i] = name[i] > ' ' && name[i] < 0x7f ? name[i] : '_';
    _sc_logger.name[i] = '\0';
    _sc_mutex_unlock(&_sc_logger.lock);
}

/* Choose the target and the lowest level to record. 0 on success. -1 if the
 * parameter is invalid or the file cannot be opened; the previous target then
 * stays in use. */
static inline int sc_log_init(sc_log_target_t target, sc_log_level_t min_level, const char *param) {
    _sc_log_sink_t fresh;
    if (_sc_log_sink_open(&fresh, target, param) != 0) return -1;
    sc_log_flush();                   /* older messages belong to the old target */
    _sc_mutex_lock(&_sc_logger.lock);
    _sc_log_sink_close(&_sc_logger.main);
    _sc_logger.main      = fresh;
    _sc_logger.min_level = min_level;
    _sc_mutex_unlock(&_sc_logger.lock);
    return 0;
}

/* Same as sc_log_init(), for switching while running. Keeps the fallback. */
static inline int sc_log_change(sc_log_target_t target, sc_log_level_t min_level, const char *param) {
    return sc_log_init(target, min_level, param);
}

/* Where messages go when the main target fails. Same rules as sc_log_init(). */
static inline int sc_log_set_fallback(sc_log_target_t target, const char *param) {
    _sc_log_sink_t fresh;
    if (_sc_log_sink_open(&fresh, target, param) != 0) return -1;
    sc_log_flush();                   /* older messages belong to the old target */
    _sc_mutex_lock(&_sc_logger.lock);
    _sc_log_sink_close(&_sc_logger.fallback);
    _sc_logger.fallback = fresh;
    _sc_mutex_unlock(&_sc_logger.lock);
    return 0;
}

static inline void sc_log_clear_fallback(void) {
    _sc_mutex_lock(&_sc_logger.lock);
    _sc_log_sink_close(&_sc_logger.fallback);
    _sc_mutex_unlock(&_sc_logger.lock);
}

/* Write what is waiting, close everything and return to the initial state:
 * console, SC_LOG_INFO, plain text, no fallback, no rotation, no background
 * thread. Safe to call without sc_log_init(). */
static inline void sc_log_close(void) {
    sc_log_stop_async();
    _sc_mutex_lock(&_sc_logger.lock);
    _sc_log_sink_close(&_sc_logger.main);
    _sc_log_sink_close(&_sc_logger.fallback);
    _sc_logger.min_level    = SC_LOG_INFO;
    _sc_logger.format       = SC_LOG_TEXT;
    _sc_logger.rotate_bytes = 0;
    _sc_logger.rotate_keep  = 0;
    _sc_logger.name[0]      = '\0';
#ifdef _WIN32
    if (_sc_logger.winsock_started) (void)WSACleanup();
#endif
    _sc_logger.winsock_started = 0;
    _sc_mutex_unlock(&_sc_logger.lock);
}

/* Write one message with a time stamp. Long messages are not cut, unless there
 * is no memory for them. */
SC_PRINTF_LIKE(2, 3)
static inline void sc_log_message(sc_log_level_t level, const char *format, ...) {
    enum { SMALL = 1024 };
    union { _sc_log_item_t item; char bytes[sizeof(_sc_log_item_t) + _SC_LOG_ROOM + SMALL + 2]; } u;
    const size_t around = sizeof(_sc_log_item_t) + _SC_LOG_ROOM + 2;   /* line break, terminator */
    _sc_log_item_t *item = (_sc_log_item_t*)(void*)u.bytes;    /* see _sc_log_text() */
    va_list args, again;

    _sc_mutex_lock(&_sc_logger.lock);
    int wanted = level >= _sc_logger.min_level;
    _sc_mutex_unlock(&_sc_logger.lock);
    if (!wanted || !format) return;

    va_start(args, format);
    va_copy(again, args);
    int body = vsnprintf(_sc_log_text(item), SMALL, format, args);
    va_end(args);
    if (body < 0) { va_end(again); return; }

    _sc_mutex_lock(&_sc_logger.queue_lock);
    int async = _sc_logger.running;
    _sc_mutex_unlock(&_sc_logger.queue_lock);

    size_t length = (size_t)body;
    if (async || length >= SMALL) {
        _sc_log_item_t *big = (_sc_log_item_t*)SC_RAW_MALLOC(around + length);
        if (big) {
            if (length < SMALL) memcpy(_sc_log_text(big), _sc_log_text(item), length);
            else (void)vsnprintf(_sc_log_text(big), length + 1, format, again);
            item = big;
        } else if (length >= SMALL) {
            length = SMALL - 1;
        }
    }
    va_end(again);
    item->time_ms = _sc_log_now();
    item->level   = level;
    item->length  = length;
    if (item != &u.item && async && _sc_log_enqueue(item)) return;
    if (async) sc_log_flush();                /* no memory: write it directly, in order */
    _sc_log_write(item);
    if (item != &u.item) SC_RAW_FREE(item);
}

/* ======================================================================
 * Old names, to be removed in 2.0
 * ====================================================================== */
#if !defined(SC_LOG_NO_LEGACY_NAMES) && !defined(LOG_DEBUG)
typedef sc_log_level_t  log_level_t;
typedef sc_log_target_t log_target_t;
#  define LOG_DEBUG   SC_LOG_DEBUG
#  define LOG_INFO    SC_LOG_INFO
#  define LOG_WARN    SC_LOG_WARN
#  define LOG_ERROR   SC_LOG_ERROR
#  define LOG_FILE    SC_LOG_FILE
#  define LOG_CONSOLE SC_LOG_CONSOLE
#  define LOG_NETWORK SC_LOG_NETWORK
#  define LOG_HTTP    SC_LOG_HTTP
#  define log_init           sc_log_init
#  define log_message        sc_log_message
#  define log_change         sc_log_change
#  define log_set_fallback   sc_log_set_fallback
#  define log_clear_fallback sc_log_clear_fallback
#  define log_close          sc_log_close
#endif

SC_HEADER_END

#define SC_LOG_VERSION_MAJOR 1
#define SC_LOG_VERSION_MINOR 2
#define SC_LOG_VERSION_PATCH 0

#endif /* SC_LOG_H */
