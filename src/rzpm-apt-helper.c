/* src/rzpm-apt-helper.c
 * ===========================================================================
 * RIZA OS – APT HELPER (C binary called by the bash hook)
 * Reads DPKG file lists, sends CHECK/REGISTER commands to the broker.
 * This is the "I speak both dpkg and Riza protocol" translator.
 *
 * Usage:
 *   rzpm-apt-helper --check <pkg_name>     → exits 0 if OK, 1 if CONFLICT
 *   rzpm-apt-helper --register <pkg_name>  → registers pkg + files
 *
 * Compile: aarch64-linux-gnu-gcc -O2 -Wall -o rzpm-apt-helper rzpm-apt-helper.c
 * ===========================================================================
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>

#define BROKER_SOCKET  "/run/riza/broker.sock"
#define DPKG_INFO_DIR  "/var/lib/dpkg/info"
#define BUF_SIZE       4096

/* ---------------------------------------------------------------------------
 * broker_transact – open connection, send command, read reply, close
 * Returns: 0 on OK reply, 1 on CONFLICT/ERR, -1 on connection failure
 * ------------------------------------------------------------------------- */
static int broker_transact(const char *cmd, char *reply_out, size_t reply_size)
{
    int fd;
    struct sockaddr_un addr;

    fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("[APT-HELPER] socket");
        return -1;
    }

    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, BROKER_SOCKET, sizeof(addr.sun_path) - 1);

    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        fprintf(stderr, "[APT-HELPER] Cannot connect to broker at %s: %s\n",
                BROKER_SOCKET, strerror(errno));
        close(fd);
        return -1;
    }

    /* Send command */
    size_t cmd_len = strlen(cmd);
    if (write(fd, cmd, cmd_len) != (ssize_t)cmd_len) {
        perror("[APT-HELPER] write");
        close(fd);
        return -1;
    }

    /* Read reply */
    if (reply_out && reply_size > 0) {
        memset(reply_out, 0, reply_size);
        ssize_t n = read(fd, reply_out, reply_size - 1);
        if (n > 0) reply_out[n] = '\0';
    }

    close(fd);

    if (!reply_out) return 0;

    if (strncmp(reply_out, "OK", 2) == 0) return 0;
    if (strncmp(reply_out, "CONFLICT", 8) == 0) return 1;
    return -1;
}

/* ---------------------------------------------------------------------------
 * cmd_check – CHECK:linux:<pkg> – verify no conflicts with Android packages
 *
 * Also sends ADD_FILE commands for each file in the dpkg list, so the broker
 * can do proper file-path collision detection.
 * ------------------------------------------------------------------------- */
static int cmd_check(const char *pkg_name)
{
    char cmd[512];
    char reply[BUF_SIZE];
    int rc;

    /* First: send all file paths to broker so it can cross-reference.
     * We do this BEFORE the CHECK so the conflict table is populated. */
    char list_path[512];
    snprintf(list_path, sizeof(list_path), "%s/%s.list", DPKG_INFO_DIR, pkg_name);

    FILE *f = fopen(list_path, "r");
    if (f) {
        char line[1024];
        while (fgets(line, sizeof(line), f)) {
            size_t len = strlen(line);
            if (len > 0 && line[len-1] == '\n') line[len-1] = '\0';
            if (strlen(line) == 0 || line[0] == '.') continue; /* Skip dirs */

            /* ADD_FILE:<pkg>:linux:<file_path> */
            snprintf(cmd, sizeof(cmd), "ADD_FILE:%s:linux:%s\n", pkg_name, line);
            broker_transact(cmd, reply, sizeof(reply)); /* Best effort */
        }
        fclose(f);
    }

    /* Now do the actual conflict check */
    snprintf(cmd, sizeof(cmd), "CHECK:linux:%s\n", pkg_name);
    rc = broker_transact(cmd, reply, sizeof(reply));

    if (rc == 0) {
        printf("[APT-HELPER] CHECK OK for %s\n", pkg_name);
        return 0;
    } else if (rc == 1) {
        fprintf(stderr, "[APT-HELPER] CONFLICT for %s: %s\n", pkg_name, reply);
        return 1;
    } else {
        fprintf(stderr, "[APT-HELPER] Broker unreachable – allowing install (fail-open)\n");
        return 0; /* Fail-open: package installation continues */
    }
}

/* ---------------------------------------------------------------------------
 * cmd_register – REGISTER:linux:<pkg>:/ then register all files
 * ------------------------------------------------------------------------- */
static int cmd_register(const char *pkg_name)
{
    char cmd[512];
    char reply[BUF_SIZE];
    int rc;

    /* Register the package itself */
    snprintf(cmd, sizeof(cmd), "REGISTER:linux:%s:/\n", pkg_name);
    rc = broker_transact(cmd, reply, sizeof(reply));
    if (rc < 0) {
        fprintf(stderr, "[APT-HELPER] Cannot reach broker to register %s\n", pkg_name);
        return 1; /* Non-fatal */
    }
    if (rc != 0) {
        fprintf(stderr, "[APT-HELPER] REGISTER failed for %s: %s\n", pkg_name, reply);
        return 1;
    }

    /* Register all files from dpkg's .list file */
    char list_path[512];
    snprintf(list_path, sizeof(list_path), "%s/%s.list", DPKG_INFO_DIR, pkg_name);

    FILE *f = fopen(list_path, "r");
    if (!f) {
        fprintf(stderr, "[APT-HELPER] No file list at %s (okay if package has no files)\n",
                list_path);
        return 0;
    }

    int file_count = 0;
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        if (len > 0 && line[len-1] == '\n') line[len-1] = '\0';
        if (strlen(line) == 0 || line[0] == '.') continue;

        snprintf(cmd, sizeof(cmd), "ADD_FILE:%s:linux:%s\n", pkg_name, line);
        broker_transact(cmd, reply, sizeof(reply)); /* Best-effort */
        file_count++;
    }
    fclose(f);

    printf("[APT-HELPER] Registered %s with %d files\n", pkg_name, file_count);
    return 0;
}

/* ---------------------------------------------------------------------------
 * main
 * ------------------------------------------------------------------------- */
int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "Usage:\n");
        fprintf(stderr, "  rzpm-apt-helper --check    <pkg_name>\n");
        fprintf(stderr, "  rzpm-apt-helper --register <pkg_name>\n");
        return 1;
    }

    const char *mode     = argv[1];
    const char *pkg_name = argv[2];

    /* Validate package name (paranoid: don't let weird names escape to shell) */
    for (const char *p = pkg_name; *p; p++) {
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
              (*p >= '0' && *p <= '9') || *p == '-' || *p == '.' ||
              *p == '+' || *p == ':')) {
            fprintf(stderr, "[APT-HELPER] Suspicious package name: %s\n", pkg_name);
            return 1;
        }
    }

    if (strcmp(mode, "--check") == 0)
        return cmd_check(pkg_name);
    else if (strcmp(mode, "--register") == 0)
        return cmd_register(pkg_name);
    else {
        fprintf(stderr, "[APT-HELPER] Unknown mode: %s\n", mode);
        return 1;
    }
}
