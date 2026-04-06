/* src/riza-surfacebridge.c
 * Unix domain socket IPC with SCM_RIGHTS for passing dma-buf FDs.
 */
#define _GNU_SOURCE
#include <sys/socket.h>
#include <sys/un.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>
#include "riza-surfacebridge.h"

int riza_surface_send_fd(int sock, const struct surface_msg *msg, int fd) {
    struct msghdr msgh = {0};
    struct iovec iov = { (void*)msg, sizeof(*msg) };
    union {
        char buf[CMSG_SPACE(sizeof(int))];
        struct cmsghdr align;
    } control = {0};

    msgh.msg_iov = &iov;
    msgh.msg_iovlen = 1;

    if (fd >= 0) {
        msgh.msg_control = control.buf;
        msgh.msg_controllen = sizeof(control.buf);
        struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msgh);
        cmsg->cmsg_level = SOL_SOCKET;
        cmsg->cmsg_type = SCM_RIGHTS;
        cmsg->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(cmsg), &fd, sizeof(int));
    }
    return sendmsg(sock, &msgh, 0);
}

int riza_surface_recv_fd(int sock, struct surface_msg *msg, int *fd) {
    struct msghdr msgh = {0};
    struct iovec iov = { msg, sizeof(*msg) };
    union {
        char buf[CMSG_SPACE(sizeof(int))];
        struct cmsghdr align;
    } control = {0};

    msgh.msg_iov = &iov;
    msgh.msg_iovlen = 1;
    msgh.msg_control = control.buf;
    msgh.msg_controllen = sizeof(control.buf);

    int n = recvmsg(sock, &msgh, 0);
    if (n <= 0) return n;

    *fd = -1;
    struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msgh);
    if (cmsg && cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SCM_RIGHTS) {
        memcpy(fd, CMSG_DATA(cmsg), sizeof(int));
    }
    return n;
}
