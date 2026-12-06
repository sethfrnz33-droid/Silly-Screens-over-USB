#ifndef BRICKCRT_CONNECT_STATE_H
#define BRICKCRT_CONNECT_STATE_H
#include <errno.h>
#include <poll.h>
#include <sys/socket.h>
/* libctru SO_ERROR can contain a stale negative EINPROGRESS even after
 * a successful handshake (devkitPro/libctru issue #412). Confirm with
 * connect() instead; success or EISCONN are the only success states. */
typedef enum { TCP_PENDING, TCP_READY, TCP_FAILED } TcpResult;
static inline TcpResult classify_connect(int rc, int error) {
    if (rc == 0 || (rc < 0 && error == EISCONN)) return TCP_READY;
    if (rc < 0 && (error == EINPROGRESS || error == EALREADY ||
                   error == EAGAIN || error == EWOULDBLOCK || error == EINTR))
        return TCP_PENDING;
    return TCP_FAILED;
}
/* Zero-timeout poll preserves the render loop. A writable socket still
 * requires confirmation; a pending result is retried on a later tick. */
static inline TcpResult confirm_connect(int fd, const struct sockaddr *addr,
                                        socklen_t len, int *error, short *events) {
    struct pollfd p = { .fd=fd, .events=POLLOUT, .revents=0 };
    int n = poll(&p, 1, 0);
    *events = p.revents;
    if (n < 0) { *error=errno; return errno==EINTR || errno==EAGAIN ? TCP_PENDING : TCP_FAILED; }
    if (!n) return TCP_PENDING;
    if (p.revents & POLLNVAL) { *error=EBADF; return TCP_FAILED; }
    if (!(p.revents & (POLLOUT|POLLERR|POLLHUP))) return TCP_PENDING;
    int rc = connect(fd, addr, len);
    *error = rc < 0 ? errno : 0;
    TcpResult result = classify_connect(rc, *error);
    if (result==TCP_READY && (p.revents & (POLLERR|POLLHUP))) {
        *error=ECONNRESET; return TCP_FAILED;
    }
    return result;
}
#endif
