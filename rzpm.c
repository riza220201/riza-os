/*
 * RIZA OS – RZPM CLI (rzpm.c)
 * Connects to Riza Package Broker to install/remove Android APKs.
 * Compile: aarch64-linux-gnu-gcc -O2 -Wall -o rzpm rzpm.c
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <fcntl.h>

#define BROKER_SOCKET "/run/riza/broker.sock"
#define APK_INSTALL_DIR "/android/data/app"
#define BROKER_PROTOCOL_VERSION "RZPM/1.0"

/* --------------------------------------------------------------------------
 *  Socket communication with Riza Package Broker
 * -------------------------------------------------------------------------- */
static int connect_broker(void)
{
    int fd;
    struct sockaddr_un addr;

    fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd == -1) {
        perror("socket");
        return -1;
    }

    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, BROKER_SOCKET, sizeof(addr.sun_path)-1);

    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) == -1) {
        perror("connect broker");
        close(fd);
        return -1;
    }
    return fd;
}

/* Send command to broker, read reply (stored in reply_buf, max size) */
static int broker_transact(const char *cmd, char *reply_buf, size_t buf_size)
{
    int fd;
    ssize_t n;

    fd = connect_broker();
    if (fd < 0)
        return -1;

    /* Send command */
    n = write(fd, cmd, strlen(cmd));
    if (n != (ssize_t)strlen(cmd)) {
        perror("write to broker");
        close(fd);
        return -1;
    }

    /* Read reply (blocking, assume newline or null termination) */
    memset(reply_buf, 0, buf_size);
    n = read(fd, reply_buf, buf_size-1);
    if (n <= 0) {
        if (n == 0)
            fprintf(stderr, "Broker closed connection\n");
        else
            perror("read from broker");
        close(fd);
        return -1;
    }

    close(fd);
    return 0;
}

/* --------------------------------------------------------------------------
 *  Simulate APK installation (copy to /android/data/app/)
 * -------------------------------------------------------------------------- */
static int install_apk_file(const char *apk_path, const char *pkg_name)
{
    char dest_path[512];
    char cmd[1024];
    int ret;

    /* Ensure destination directory exists */
    mkdir(APK_INSTALL_DIR, 0755);
    snprintf(dest_path, sizeof(dest_path), "%s/%s.apk", APK_INSTALL_DIR, pkg_name);

    /* Simulate copy (real impl would extract manifest, verify signature, etc.) */
    ret = copy_file(apk_path, dest_path);
    if (ret != 0) {
        fprintf(stderr, "Failed to copy APK to %s\n", dest_path);
        return -1;
    }

    /* Set permissions (Android apps often run as a dedicated uid, but mock) */
    chmod(dest_path, 0644);
    printf("Installed APK to %s\n", dest_path);
    return 0;
}

static int copy_file(const char *src, const char *dst)
{
    char buf[8192];
    int fdin, fdout;
    ssize_t n;

    fdin = open(src, O_RDONLY);
    if (fdin < 0) return -1;
    fdout = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fdout < 0) {
        close(fdin);
        return -1;
    }

    while ((n = read(fdin, buf, sizeof(buf))) > 0) {
        if (write(fdout, buf, n) != n) {
            close(fdin);
            close(fdout);
            return -1;
        }
    }
    close(fdin);
    close(fdout);
    return 0;
}

/* --------------------------------------------------------------------------
 *  Command handlers
 * -------------------------------------------------------------------------- */
static int cmd_install(int argc, char **argv)
{
    char reply[256];
    char cmd[512];
    const char *apk_path = argv[2];
    const char *pkg_name = argv[3];  /* e.g. com.example.app */

    if (argc != 4) {
        fprintf(stderr, "Usage: rzpm install <apk_file> <package_name>\n");
        return 1;
    }

    /* Ask broker for permission */
    snprintf(cmd, sizeof(cmd), "CHECK:android:%s", pkg_name);
    if (broker_transact(cmd, reply, sizeof(reply)) != 0) {
        fprintf(stderr, "Broker communication failed\n");
        return 1;
    }

    if (strncmp(reply, "OK", 2) != 0) {
        fprintf(stderr, "Broker denied installation: %s\n", reply);
        return 1;
    }

    /* Perform the actual install */
    if (install_apk_file(apk_path, pkg_name) != 0)
        return 1;

    /* Register with broker */
    snprintf(cmd, sizeof(cmd), "REGISTER:android:%s:%s", pkg_name, apk_path);
    if (broker_transact(cmd, reply, sizeof(reply)) != 0) {
        fprintf(stderr, "Failed to register package with broker\n");
        return 1;
    }

    printf("Package %s installed successfully.\n", pkg_name);
    return 0;
}

static int cmd_remove(int argc, char **argv)
{
    char reply[256];
    char cmd[512];
    char path[512];
    const char *pkg_name = argv[2];

    if (argc != 3) {
        fprintf(stderr, "Usage: rzpm remove <package_name>\n");
        return 1;
    }

    /* Ask broker to unregister */
    snprintf(cmd, sizeof(cmd), "UNREGISTER:android:%s", pkg_name);
    if (broker_transact(cmd, reply, sizeof(reply)) != 0) {
        fprintf(stderr, "Broker communication failed\n");
        return 1;
    }

    if (strncmp(reply, "OK", 2) != 0) {
        fprintf(stderr, "Broker cannot remove: %s\n", reply);
        return 1;
    }

    /* Delete the APK file */
    snprintf(path, sizeof(path), "%s/%s.apk", APK_INSTALL_DIR, pkg_name);
    if (unlink(path) == -1 && errno != ENOENT) {
        perror("unlink APK");
        /* Not fatal, continue */
    }

    printf("Package %s removed.\n", pkg_name);
    return 0;
}

static int cmd_list(int argc, char **argv)
{
    char reply[4096];
    char cmd[] = "LIST:android";

    (void)argc; (void)argv;

    if (broker_transact(cmd, reply, sizeof(reply)) != 0) {
        fprintf(stderr, "Failed to get package list\n");
        return 1;
    }

    printf("Installed Android packages:\n%s\n", reply);
    return 0;
}

/* --------------------------------------------------------------------------
 *  Main
 * -------------------------------------------------------------------------- */
int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "RZPM – Riza Package Manager\n"
                        "Usage: rzpm <command> [args]\n"
                        "  install <apk_file> <package_name>\n"
                        "  remove <package_name>\n"
                        "  list\n");
        return 1;
    }

    if (strcmp(argv[1], "install") == 0)
        return cmd_install(argc, argv);
    else if (strcmp(argv[1], "remove") == 0)
        return cmd_remove(argc, argv);
    else if (strcmp(argv[1], "list") == 0)
        return cmd_list(argc, argv);
    else {
        fprintf(stderr, "Unknown command: %s\n", argv[1]);
        return 1;
    }
}