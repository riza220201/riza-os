/* src/rizactl.c
 * ===========================================================================
 * RIZA OS – RIZACTL (Service Control CLI)
 * Sends commands to the Riza Service Manager over its control socket.
 * Think of it as a very small, very honest systemctl.
 *
 * Usage:
 *   rizactl list
 *   rizactl start   <service>
 *   rizactl stop    <service>
 *   rizactl restart <service>
 *   rizactl status  <service>
 *
 * Compile: aarch64-linux-gnu-gcc -O2 -Wall -o rizactl rizactl.c
 * ===========================================================================
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/un.h>

#define CTRL_SOCKET  "/run/riza/svcmgr.sock"
#define BUF_SIZE     4096

/* ---------------------------------------------------------------------------
 * transact – connect, send, receive, disconnect. Simple. Elegant. Done.
 * ------------------------------------------------------------------------- */
static int transact(const char *cmd, char *reply_out, size_t reply_size)
{
    int fd;
    struct sockaddr_un addr;

    fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return -1;
    }

    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, CTRL_SOCKET, sizeof(addr.sun_path) - 1);

    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        fprintf(stderr, "rizactl: cannot connect to svcmgr at %s\n"
                        "  Is rizasvcmgr running? Try: rizasvcmgr &\n",
                CTRL_SOCKET);
        close(fd);
        return -1;
    }

    char cmd_nl[512];
    snprintf(cmd_nl, sizeof(cmd_nl), "%s\n", cmd);
    if (write(fd, cmd_nl, strlen(cmd_nl)) < 0) {
        perror("write");
        close(fd);
        return -1;
    }

    if (reply_out && reply_size > 0) {
        memset(reply_out, 0, reply_size);
        ssize_t n = read(fd, reply_out, reply_size - 1);
        if (n > 0) reply_out[n] = '\0';
    }

    close(fd);
    return 0;
}

/* ---------------------------------------------------------------------------
 * usage – print help and die
 * ------------------------------------------------------------------------- */
static void usage(const char *prog)
{
    fprintf(stderr,
            "rizactl – Riza Service Manager Control\n"
            "Usage: %s <command> [service_name]\n"
            "\n"
            "Commands:\n"
            "  list              List all services and their status\n"
            "  start   <svc>     Start a stopped service\n"
            "  stop    <svc>     Stop a running service\n"
            "  restart <svc>     Restart a service\n"
            "  status  <svc>     Show status of a specific service\n"
            "\n"
            "Examples:\n"
            "  rizactl list\n"
            "  rizactl start riza-compositor\n"
            "  rizactl restart rizapackaged\n"
            "  rizactl status riza-compositor\n",
            prog);
    exit(1);
}

/* ---------------------------------------------------------------------------
 * main
 * ------------------------------------------------------------------------- */
int main(int argc, char **argv)
{
    if (argc < 2) usage(argv[0]);

    const char *cmd  = argv[1];
    const char *name = (argc >= 3) ? argv[2] : NULL;

    char broker_cmd[256];
    char reply[BUF_SIZE];

    /* Commands that require a service name */
    const char *needs_name[] = { "start", "stop", "restart", "status", NULL };
    for (int i = 0; needs_name[i]; i++) {
        if (strcmp(cmd, needs_name[i]) == 0 && !name) {
            fprintf(stderr, "rizactl: '%s' requires a service name\n", cmd);
            usage(argv[0]);
        }
    }

    if (strcmp(cmd, "list") == 0) {
        snprintf(broker_cmd, sizeof(broker_cmd), "LIST");
    } else if (strcmp(cmd, "start") == 0) {
        snprintf(broker_cmd, sizeof(broker_cmd), "START:%s", name);
    } else if (strcmp(cmd, "stop") == 0) {
        snprintf(broker_cmd, sizeof(broker_cmd), "STOP:%s", name);
    } else if (strcmp(cmd, "restart") == 0) {
        snprintf(broker_cmd, sizeof(broker_cmd), "RESTART:%s", name);
    } else if (strcmp(cmd, "status") == 0) {
        snprintf(broker_cmd, sizeof(broker_cmd), "STATUS:%s", name);
    } else {
        fprintf(stderr, "rizactl: unknown command '%s'\n", cmd);
        usage(argv[0]);
        return 1;
    }

    if (transact(broker_cmd, reply, sizeof(reply)) != 0)
        return 1;

    printf("%s", reply);

    /* Exit code based on reply */
    if (strncmp(reply, "ERR:", 4) == 0)
        return 1;

    return 0;
}
