#ifndef SC_TEST_NET_H
#define SC_TEST_NET_H

/* A one-shot TCP server on a free local port, for the logging tests. */

#include "sc_log.h"

typedef struct {
    _sc_socket_t    listener;
    _sc_os_thread_t thread;
    const char     *reply;        /* sent once something has arrived; may be NULL */
    int             port;
    size_t          length;
    char            received[4096];
} sc_test_server_t;

static inline void sc_test_server_main(void *arg) {
    sc_test_server_t *s = (sc_test_server_t*)arg;
    _sc_socket_t c = accept(s->listener, NULL, NULL);
    if (c == _SC_BAD_SOCKET) return;
    _sc_socket_configure(c);
    for (;;) {
        size_t room = sizeof s->received - 1 - s->length;
        int n = (int)recv(c, s->received + s->length,
#ifdef _WIN32
                          (int)
#endif
                          room, 0);
        if (n <= 0) break;
        s->length += (size_t)n;
        s->received[s->length] = '\0';
        /* log lines end in a newline that is not part of the HTTP header */
        size_t l = s->length;
        if (s->reply && s->received[l - 1] == '\n' && (l < 2 || s->received[l - 2] != '\r')) {
            (void)_sc_socket_send_all(c, s->reply, strlen(s->reply));
            break;
        }
    }
    _sc_socket_close(c);
}

/* 0 on success. The server handles one connection. */
static inline int sc_test_server_start(sc_test_server_t *s, const char *reply) {
    struct sockaddr_in addr;
    socklen_t len = sizeof addr;
    memset(s, 0, sizeof *s);
    s->reply = reply;
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return -1;
#endif
    s->listener = socket(AF_INET, SOCK_STREAM, 0);
    if (s->listener == _SC_BAD_SOCKET) return -1;
    memset(&addr, 0, sizeof addr);
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(s->listener, (struct sockaddr*)&addr, sizeof addr) != 0 ||
        listen(s->listener, 1) != 0 ||
        getsockname(s->listener, (struct sockaddr*)&addr, &len) != 0) return -1;
    s->port = ntohs(addr.sin_port);
    return _sc_thread_start(&s->thread, sc_test_server_main, s);
}

static inline void sc_test_server_finish(sc_test_server_t *s) {
    _sc_thread_join(s->thread);
    _sc_socket_close(s->listener);
#ifdef _WIN32
    (void)WSACleanup();
#endif
}

/* A local port that nothing listens on. */
static inline int sc_test_closed_port(void) {
    sc_test_server_t s;
    if (sc_test_server_start(&s, NULL) != 0) return 1;
    _sc_socket_t c;
    char address[32];
    int n = snprintf(address, sizeof address, "127.0.0.1:%d", s.port);
    if (_sc_log_connect(address, (size_t)n, SOCK_STREAM, &c) == 0) _sc_socket_close(c);
    sc_test_server_finish(&s);
    return s.port;
}

/* A UDP socket on a free local port. 0 on success. */
static inline int sc_test_udp_open(_sc_socket_t *s, int *port) {
    struct sockaddr_in addr;
    socklen_t len = sizeof addr;
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return -1;
#endif
    *s = socket(AF_INET, SOCK_DGRAM, 0);
    if (*s == _SC_BAD_SOCKET) return -1;
    _sc_socket_configure(*s);
    memset(&addr, 0, sizeof addr);
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(*s, (struct sockaddr*)&addr, sizeof addr) != 0 ||
        getsockname(*s, (struct sockaddr*)&addr, &len) != 0) return -1;
    *port = ntohs(addr.sin_port);
    return 0;
}
/* One packet as a string. Its length, or -1 if none came in time. */
static inline int sc_test_udp_receive(_sc_socket_t s, char *out, size_t size) {
    int n = (int)recv(s, out,
#ifdef _WIN32
                      (int)
#endif
                      (size - 1), 0);
    out[n > 0 ? n : 0] = '\0';
    return n;
}
static inline void sc_test_udp_close(_sc_socket_t s) {
    _sc_socket_close(s);
#ifdef _WIN32
    (void)WSACleanup();
#endif
}

#endif /* SC_TEST_NET_H */
