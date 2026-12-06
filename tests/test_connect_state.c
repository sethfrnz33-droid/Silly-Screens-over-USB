#include <assert.h>
#include <stdio.h>
#include <errno.h>
#include <poll.h>
#include <sys/socket.h>
static int poll_return, poll_error, connect_return, connect_error, calls;
static short poll_events;
static int fake_poll(struct pollfd *p, nfds_t n, int timeout) {
    assert(n==1 && timeout==0 && p->events==POLLOUT);
    p->revents=poll_events; errno=poll_error; return poll_return;
}
static int fake_connect(int fd,const struct sockaddr *a,socklen_t n) {
    (void)fd;(void)a;(void)n; ++calls;errno=connect_error;return connect_return;
}
#define poll fake_poll
#define connect fake_connect
#include "../BrickCRT-3DS/source/connect_state.h"
#undef poll
#undef connect
int main(void){
    int err=0;short events=0;struct sockaddr addr={0};
    assert(classify_connect(0,0)==TCP_READY);
    assert(classify_connect(-1,EISCONN)==TCP_READY);
    assert(classify_connect(-1,EINPROGRESS)==TCP_PENDING);
    assert(classify_connect(-1,EALREADY)==TCP_PENDING);
    assert(classify_connect(-1,EAGAIN)==TCP_PENDING);
    assert(classify_connect(-1,EINTR)==TCP_PENDING);
    assert(classify_connect(-1,ECONNREFUSED)==TCP_FAILED);
    poll_return=0;assert(confirm_connect(1,&addr,sizeof(addr),&err,&events)==TCP_PENDING&&calls==0);
    poll_return=1;poll_events=POLLOUT;connect_return=-1;connect_error=EALREADY;
    assert(confirm_connect(1,&addr,sizeof(addr),&err,&events)==TCP_PENDING&&err==EALREADY);
    /* libctru returns EISCONN on a completed nonblocking connection, even
       when SO_ERROR would return stale -26. No SO_ERROR query is made. */
    connect_error=EISCONN;assert(confirm_connect(1,&addr,sizeof(addr),&err,&events)==TCP_READY);
    connect_return=0;assert(confirm_connect(1,&addr,sizeof(addr),&err,&events)==TCP_READY&&err==0);
    connect_return=-1;connect_error=ECONNREFUSED;poll_events=POLLERR;
    assert(confirm_connect(1,&addr,sizeof(addr),&err,&events)==TCP_FAILED&&err==ECONNREFUSED);
    poll_events=POLLHUP;connect_error=EISCONN;
    assert(confirm_connect(1,&addr,sizeof(addr),&err,&events)==TCP_FAILED&&err==ECONNRESET);
    poll_events=POLLNVAL;assert(confirm_connect(1,&addr,sizeof(addr),&err,&events)==TCP_FAILED&&err==EBADF);
    poll_return=-1;poll_error=EINTR;poll_events=0;assert(confirm_connect(1,&addr,sizeof(addr),&err,&events)==TCP_PENDING);
    poll_error=EBADF;assert(confirm_connect(1,&addr,sizeof(addr),&err,&events)==TCP_FAILED);
    puts("PASS 3DS nonblocking connect confirmation, stale SO_ERROR avoidance, pending, refusal, hangup, invalid fd and poll errors");
}
