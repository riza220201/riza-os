/*
 * ==============================================================================
 * RIZA OS - RIZA PACKAGE BROKER (RPB) – Phase 1
 * The great arbitrator. Keeping APT and Android from killing each other.
 * NOTE: Phase 1 uses mock conflict checking and a trivial wire protocol.
 *       Phase 3 replaces this with full SQL transactions and real protocol.
 *
 * Compile: aarch64-linux-gnu-gcc -O2 -Wall -o rizapackaged rizapackaged.c \
 *              -lsqlite3
 * ==============================================================================
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sqlite3.h>
#include <signal.h>

#define SOCKET_PATH "/run/riza/broker.sock"
#define DB_PATH     "/var/lib/riza/broker.db"

sqlite3 *db;

void setup_database(void)
{
    int rc = sqlite3_open(DB_PATH, &db);
    if (rc) {
        fprintf(stderr, "[RPB] Cannot open database: %s\n", sqlite3_errmsg(db));
        exit(1);
    }

    const char *sql =
        "CREATE TABLE IF NOT EXISTS packages ("
        "id INTEGER PRIMARY KEY,"
        "name TEXT NOT NULL,"
        "version TEXT NOT NULL,"
        "domain TEXT NOT NULL,"    /* 'linux' or 'android' */
        "state TEXT NOT NULL,"
        "install_path TEXT);"
        "CREATE TABLE IF NOT EXISTS conflicts ("
        "pkg_a TEXT, domain_a TEXT,"
        "pkg_b TEXT, domain_b TEXT,"
        "conflict_type TEXT);";

    char *err_msg = NULL;
    rc = sqlite3_exec(db, sql, 0, 0, &err_msg);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "[RPB] SQL error: %s\n", err_msg);
        sqlite3_free(err_msg);
    } else {
        printf("[RPB] Namespace registry initialized at %s\n", DB_PATH);
    }
}

int check_conflict(const char *pkg_name, const char *domain)
{
    /*
     * In the real world, we do intense SQL JOINs here to check file paths
     * and .so library collisions between dpkg and the APK installd daemon.
     * For now, we allow the chaos.
     * (Phase 3 implements this properly.)
     */
    printf("[RPB] Conflict check passed for '%s' in domain '%s'.\n",
           pkg_name, domain);
    return 0; /* 0 = no conflict */
}

void handle_client(int client_fd)
{
    char buffer[1024];
    int n = read(client_fd, buffer, sizeof(buffer) - 1);
    if (n > 0) {
        buffer[n] = '\0';
        printf("[RPB] Received request: %s\n", buffer);

        /* Mock parsing logic */
        /* Expected format from APT/RZPM: "INSTALL:android:com.example.app" */
        if (strncmp(buffer, "INSTALL", 7) == 0) {
            check_conflict("mock_pkg", "mock_domain");
            write(client_fd, "OK", 2);
        } else {
            write(client_fd, "ERR:UNKNOWN_CMD", 15);
        }
    }
    close(client_fd);
}

int main(void)
{
    printf("[RPB] Riza Package Broker starting up...\n");

    setup_database();

    int server_fd;
    struct sockaddr_un addr;

    server_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (server_fd == -1) {
        perror("[RPB] Socket creation failed");
        exit(1);
    }

    memset(&addr, 0, sizeof(struct sockaddr_un));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, SOCKET_PATH, sizeof(addr.sun_path) - 1);

    unlink(SOCKET_PATH); /* Ensure clean bind */

    if (bind(server_fd, (struct sockaddr*)&addr,
             sizeof(struct sockaddr_un)) == -1) {
        perror("[RPB] Bind failed");
        exit(1);
    }

    if (listen(server_fd, 5) == -1) {
        perror("[RPB] Listen failed");
        exit(1);
    }

    printf("[RPB] Listening on %s... Let the package wars begin.\n",
           SOCKET_PATH);

    while (1) {
        int client_fd = accept(server_fd, NULL, NULL);
        if (client_fd == -1) {
            perror("[RPB] Accept failed");
            continue;
        }
        handle_client(client_fd);
    }

    sqlite3_close(db);
    return 0;
}
