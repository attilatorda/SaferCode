#ifndef SC_LOG_H
#define SC_LOG_H

/*
 * sc_log.h
 * Logging to the console, a file, a TCP socket or an HTTP endpoint.
 *
 * @sc_version 0.13.0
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
 * For IPv6 use "[::1]:port". Traffic is not encrypted.
 *
 * If the main target fails, the message goes to the fallback, if there is one.
 *
 * There is one logger per program. All functions are thread-safe, and a slow
 * network target makes its callers wait (see SC_LOG_TIMEOUT_MS).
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
#  include <unistd.h>
#endif

#include "sc_sync.h"

/* Limit for connecting, sending and waiting for an HTTP reply. */
#ifndef SC_LOG_TIMEOUT_MS
#  define SC_LOG_TIMEOUT_MS 1000
#endif
/* After a failed TCP connection, use the fallback this long before retrying. */
#ifndef SC_LOG_RETRY_SECONDS
#  define SC_LOG_RETRY_SECONDS 5
#endif

SC_HEADER_BEGIN

typedef enum {
    SC_LOG_DEBUG = 0, SC_LOG_INFO = 1, SC_LOG_WARN = 2, SC_LOG_ERROR = 3
} sc_log_level_t;

typedef enum {
    SC_LOG_FILE, SC_LOG_CONSOLE, SC_LOG_NETWORK, SC_LOG_HTTP
} sc_log_target_t;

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
    int             sock_open;
    _sc_socket_t    sock;
    int             has_failed;       /* TCP: last connection attempt failed... */
    time_t          failed_at;        /* ...at this time */
} _sc_log_sink_t;

typedef struct {
    _sc_mutex_t    lock;
    sc_log_level_t min_level;
    _sc_log_sink_t main;              /* not enabled means console */
    _sc_log_sink_t fallback;
    int            winsock_started;
} _sc_logger_t;

SC_SHARED _sc_logger_t _sc_logger = { .lock = _SC_MUTEX_INIT, .min_level = SC_LOG_INFO };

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

/* Connect to "host:port". 0 and *out on success. */
static inline int _sc_log_connect(const char *address, size_t address_len, _sc_socket_t *out) {
    char host[256], port[6];
    struct addrinfo hints, *list = NULL;
    if (_sc_log_split_address(address, address_len, host, sizeof host, port) != 0) return -1;
    if (_sc_log_net_start() != 0) return -1;
    memset(&hints, 0, sizeof hints);
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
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

/* Check the parameter and open what can be opened now. An unreachable host is
 * not an error here: messages use the fallback until it comes back. */
static inline int _sc_log_sink_open(_sc_log_sink_t *k, sc_log_target_t target, const char *param) {
    char host[256], port[6];
    memset(k, 0, sizeof *k);
    k->target = target;
    if (target != SC_LOG_CONSOLE) {
        size_t len = param ? strlen(param) : 0;
        if (len == 0 || len >= sizeof k->param) return -1;
        memcpy(k->param, param, len + 1);
    }
    switch (target) {
    case SC_LOG_CONSOLE:
        break;
    case SC_LOG_FILE:
        k->file = fopen(k->param, "a");
        if (!k->file) return -1;
        break;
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

static inline int _sc_log_send_tcp(_sc_log_sink_t *k, const char *text, size_t len) {
    if (!k->sock_open) {
        time_t now = time(NULL);
        if (k->has_failed && now >= k->failed_at && now - k->failed_at < SC_LOG_RETRY_SECONDS)
            return -1;
        if (_sc_log_connect(k->param, strlen(k->param), &k->sock) != 0) {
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
                              "Content-Type: text/plain; charset=utf-8\r\n"
                              "Content-Length: %zu\r\n"
                              "Connection: close\r\n\r\n",
                              path, (int)address_len, k->param, len);
    if (header_len <= 0 || (size_t)header_len >= sizeof header) return -1;

    _sc_socket_t s;
    if (_sc_log_connect(k->param, address_len, &s) != 0) return -1;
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

static inline int _sc_log_sink_write(_sc_log_sink_t *k, const char *text, size_t len) {
    FILE *stream = stdout;
    switch (k->target) {
    case SC_LOG_NETWORK: return _sc_log_send_tcp(k, text, len);
    case SC_LOG_HTTP:    return _sc_log_send_http(k, text, len);
    case SC_LOG_FILE:    stream = k->file; break;
    case SC_LOG_CONSOLE: break;
    }
    if (!stream) return -1;
    clearerr(stream);
    return fwrite(text, 1, len, stream) == len && fflush(stream) == 0 ? 0 : -1;
}

/* Lock held. */
static inline void _sc_log_emit(const char *text, size_t len) {
    int rc;
    if (_sc_logger.main.enabled) {
        rc = _sc_log_sink_write(&_sc_logger.main, text, len);
    } else {
        rc = fwrite(text, 1, len, stdout) == len && fflush(stdout) == 0 ? 0 : -1;
    }
    if (rc != 0 && _sc_logger.fallback.enabled)
        (void)_sc_log_sink_write(&_sc_logger.fallback, text, len);
}

/* ======================================================================
 * Public API
 * ====================================================================== */

/* Choose the target and the lowest level to record. 0 on success. -1 if the
 * parameter is invalid or the file cannot be opened; the previous target then
 * stays in use. */
static inline int sc_log_init(sc_log_target_t target, sc_log_level_t min_level, const char *param) {
    _sc_log_sink_t fresh;
    if (_sc_log_sink_open(&fresh, target, param) != 0) return -1;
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

/* Close everything and return to the initial state: console, SC_LOG_INFO, no
 * fallback. Safe to call without sc_log_init(). */
static inline void sc_log_close(void) {
    _sc_mutex_lock(&_sc_logger.lock);
    _sc_log_sink_close(&_sc_logger.main);
    _sc_log_sink_close(&_sc_logger.fallback);
    _sc_logger.min_level = SC_LOG_INFO;
#ifdef _WIN32
    if (_sc_logger.winsock_started) (void)WSACleanup();
#endif
    _sc_logger.winsock_started = 0;
    _sc_mutex_unlock(&_sc_logger.lock);
}

static inline const char *sc_log_level_name(sc_log_level_t level) {
    static const char *const names[] = { "DEBUG", "INFO", "WARN", "ERROR" };
    return (unsigned)level < 4u ? names[(unsigned)level] : "UNKNOWN";
}

static inline int _sc_log_prefix(char *out, size_t size, sc_log_level_t level) {
    time_t now = time(NULL);
    struct tm t;
    memset(&t, 0, sizeof t);
#ifdef _WIN32
    (void)localtime_s(&t, &now);
#else
    (void)localtime_r(&now, &t);
#endif
    return snprintf(out, size, "[%04d-%02d-%02d %02d:%02d:%02d] [%s] ",
                    t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
                    t.tm_hour, t.tm_min, t.tm_sec, sc_log_level_name(level));
}

/* Write one timestamped line. Long messages are not cut, unless there is no
 * memory for them. */
SC_PRINTF_LIKE(2, 3)
static inline void sc_log_message(sc_log_level_t level, const char *format, ...) {
    char    small[1024];
    char   *text = small;
    size_t  size = sizeof small;
    va_list args, again;

    _sc_mutex_lock(&_sc_logger.lock);
    int wanted = level >= _sc_logger.min_level;
    _sc_mutex_unlock(&_sc_logger.lock);
    if (!wanted || !format) return;

    size_t prefix = (size_t)_sc_log_prefix(small, sizeof small, level);
    va_start(args, format);
    va_copy(again, args);
    int body = vsnprintf(small + prefix, sizeof small - prefix, format, args);
    va_end(args);
    if (body < 0) { va_end(again); return; }

    size_t len = prefix + (size_t)body;
    if (len + 2 > sizeof small) {                       /* newline and terminator */
        char *big = (char*)SC_RAW_MALLOC(len + 2);
        if (big) {
            memcpy(big, small, prefix);
            (void)vsnprintf(big + prefix, (size_t)body + 1, format, again);
            text = big;
            size = len + 2;
        } else {
            len = sizeof small - 2;
        }
    }
    va_end(again);
    text[len++] = '\n';
    text[len < size ? len : size - 1] = '\0';

    _sc_mutex_lock(&_sc_logger.lock);
    _sc_log_emit(text, len);
    _sc_mutex_unlock(&_sc_logger.lock);
    if (text != small) SC_RAW_FREE(text);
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

#define SC_LOG_VERSION_MAJOR 0
#define SC_LOG_VERSION_MINOR 13
#define SC_LOG_VERSION_PATCH 0

#endif /* SC_LOG_H */
