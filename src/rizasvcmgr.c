/* src/rizasvcmgr.c
 * ===========================================================================
 * RIZA OS – SERVICE MANAGER (The systemd-less babysitter)
 * A minimal but production-ready service supervisor. Reads INI-style config
 * from /etc/riza/services/*.conf. Spawns, monitors, and restarts services.
 * PID 1 remains the reaper; we are merely the shepherd.
 *
 * Config format (/etc/riza/services/myservice.conf):
 *   [service]
 *   exec = /usr/bin/myservice --arg1 --arg2
 *   user = riza
 *   restart = always    # always | never | on-failure
 *   delay = 2           # seconds before restart (optional, default 1)
 *
 * Control socket: /run/riza/svcmgr.sock
 * Protocol: "START:<name>\n", "STOP:<name>\n", "RESTART:<name>\n",
 *           "STATUS:<name>\n", "LIST\n"
 *
 * Compile: aarch64-linux-gnu-gcc -O2 -Wall -Wextra -o rizasvcmgr rizasvcmgr.c
 * ===========================================================================
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <glob.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>

/* ---------------------------------------------------------------------------
 * Constants
 * ------------------------------------------------------------------------- */
#define CONF_GLOB         "/etc/riza/services/" "*.conf"
#define CTRL_SOCKET       "/run/riza/svcmgr.sock"
#define MAX_SERVICES      32
#define MAX_EXEC_LEN      512
#define MAX_NAME_LEN      64
#define MAX_USER_LEN      64
#define MAX_ARGS          32
#define BACKLOG           8
#define RESP_SIZE         2048

/* ---------------------------------------------------------------------------
 * Service restart policy
 * ------------------------------------------------------------------------- */
typedef enum {
    RESTART_ALWAYS     = 0,
    RESTART_NEVER      = 1,
    RESTART_ON_FAILURE = 2,
} restart_policy_t;

/* ---------------------------------------------------------------------------
 * Service state
 * ------------------------------------------------------------------------- */
typedef enum {
    SVC_STOPPED  = 0,
    SVC_RUNNING  = 1,
    SVC_FAILED   = 2,
    SVC_DISABLED = 3,
} svc_state_t;

/* ---------------------------------------------------------------------------
 * Service descriptor
 * ------------------------------------------------------------------------- */
typedef struct {
    char            name[MAX_NAME_LEN];
    char            exec[MAX_EXEC_LEN];
    char            user[MAX_USER_LEN];
    restart_policy_t restart;
    int             delay_sec;       /* Seconds before restart */
    pid_t           pid;             /* 0 = not running */
    svc_state_t     state;
    int             exit_code;       /* Last exit code */
    int             restart_count;   /* Total restart count */
    time_t          last_start;      /* Timestamp of last start */
    int             enabled;         /* 1 = should be running */
} service_t;

/* ---------------------------------------------------------------------------
 * Global service table
 * ------------------------------------------------------------------------- */
static service_t g_svcs[MAX_SERVICES];
static int       g_nsvc = 0;
static volatile int g_running = 1;
static int       g_ctrl_fd = -1;

/* ---------------------------------------------------------------------------
 * str_trim – strip leading/trailing whitespace in-place
 * ------------------------------------------------------------------------- */
static char *str_trim(char *s)
{
    char *end;
    while (*s == ' ' || *s == '\t') s++;
    if (!*s) return s;
    end = s + strlen(s) - 1;
    while (end > s && (*end == ' ' || *end == '\t' || *end == '\n' || *end == '\r'))
        end--;
    *(end+1) = '\0';
    return s;
}

/* ---------------------------------------------------------------------------
 * parse_restart_policy
 * ------------------------------------------------------------------------- */
static restart_policy_t parse_restart(const char *val)
{
    if (strcasecmp(val, "always") == 0)      return RESTART_ALWAYS;
    if (strcasecmp(val, "never") == 0)       return RESTART_NEVER;
    if (strcasecmp(val, "on-failure") == 0)  return RESTART_ON_FAILURE;
    fprintf(stderr, "[SVCMGR] Unknown restart policy '%s' – defaulting to 'never'\n", val);
    return RESTART_NEVER;
}

/* ---------------------------------------------------------------------------
 * svc_state_str – human readable state
 * ------------------------------------------------------------------------- */
static const char *svc_state_str(svc_state_t s)
{
    switch (s) {
    case SVC_STOPPED:  return "stopped";
    case SVC_RUNNING:  return "running";
    case SVC_FAILED:   return "failed";
    case SVC_DISABLED: return "disabled";
    default:           return "unknown";
    }
}

/* ---------------------------------------------------------------------------
 * load_service_conf – parse a single INI-style .conf file
 * Only [service] section is supported. We are not writing systemd.
 * ------------------------------------------------------------------------- */
static int load_service_conf(const char *path)
{
    if (g_nsvc >= MAX_SERVICES) {
        fprintf(stderr, "[SVCMGR] Too many services (max %d)\n", MAX_SERVICES);
        return -1;
    }

    FILE *f = fopen(path, "r");
    if (!f) {
        perror(path);
        return -1;
    }

    service_t *svc = &g_svcs[g_nsvc];
    memset(svc, 0, sizeof(*svc));
    svc->restart   = RESTART_NEVER;
    svc->delay_sec = 1;
    svc->state     = SVC_STOPPED;
    svc->pid       = 0;
    svc->enabled   = 1;
    strncpy(svc->user, "root", sizeof(svc->user) - 1);

    /* Derive service name from filename (strip path and .conf) */
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    strncpy(svc->name, base, sizeof(svc->name) - 1);
    char *dot = strrchr(svc->name, '.');
    if (dot) *dot = '\0';

    char line[1024];
    int in_service_section = 0;

    while (fgets(line, sizeof(line), f)) {
        char *l = str_trim(line);

        /* Skip comments and blanks */
        if (*l == '#' || *l == ';' || *l == '\0') continue;

        /* Section header */
        if (*l == '[') {
            in_service_section = (strncasecmp(l, "[service]", 9) == 0);
            continue;
        }

        if (!in_service_section) continue;

        /* Key=Value parsing */
        char *eq = strchr(l, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = str_trim(l);
        char *val = str_trim(eq + 1);

        if (strcasecmp(key, "exec") == 0)
            strncpy(svc->exec, val, sizeof(svc->exec) - 1);
        else if (strcasecmp(key, "user") == 0)
            strncpy(svc->user, val, sizeof(svc->user) - 1);
        else if (strcasecmp(key, "restart") == 0)
            svc->restart = parse_restart(val);
        else if (strcasecmp(key, "delay") == 0)
            svc->delay_sec = atoi(val);
        else if (strcasecmp(key, "enabled") == 0)
            svc->enabled = (strcasecmp(val, "yes") == 0 ||
                            strcasecmp(val, "true") == 0 ||
                            strcmp(val, "1") == 0);
    }

    fclose(f);

    if (!svc->exec[0]) {
        fprintf(stderr, "[SVCMGR] Service '%s' has no exec= – skipping\n", svc->name);
        return -1;
    }

    printf("[SVCMGR] Loaded service: %s → %s (restart=%d, user=%s)\n",
           svc->name, svc->exec, svc->restart, svc->user);
    g_nsvc++;
    return 0;
}

/* ---------------------------------------------------------------------------
 * load_all_services – glob /etc/riza/services/*.conf
 * ------------------------------------------------------------------------- */
static void load_all_services(void)
{
    glob_t glb;
    if (glob(CONF_GLOB, GLOB_NOSORT, NULL, &glb) != 0) {
        fprintf(stderr, "[SVCMGR] No service configs found at %s\n", CONF_GLOB);
        return;
    }
    for (size_t i = 0; i < glb.gl_pathc; i++)
        load_service_conf(glb.gl_pathv[i]);
    globfree(&glb);
}

/* ---------------------------------------------------------------------------
 * svc_start – fork and exec a service, applying user/group from config
 * ------------------------------------------------------------------------- */
static int svc_start(service_t *svc)
{
    if (svc->pid > 0) {
        fprintf(stderr, "[SVCMGR] Service '%s' already running (pid %d)\n",
                svc->name, (int)svc->pid);
        return -1;
    }

    /* Tokenise exec string */
    char exec_copy[MAX_EXEC_LEN];
    strncpy(exec_copy, svc->exec, sizeof(exec_copy) - 1);
    char *args[MAX_ARGS + 1];
    int nargs = 0;
    char *tok = strtok(exec_copy, " \t");
    while (tok && nargs < MAX_ARGS) {
        args[nargs++] = tok;
        tok = strtok(NULL, " \t");
    }
    args[nargs] = NULL;

    if (nargs == 0) {
        fprintf(stderr, "[SVCMGR] Empty exec for service '%s'\n", svc->name);
        return -1;
    }

    pid_t pid = fork();
    if (pid < 0) {
        perror("[SVCMGR] fork");
        svc->state = SVC_FAILED;
        return -1;
    }

    if (pid == 0) {
        /* ===== CHILD ===== */

        /* Close the control socket – child doesn't need it */
        if (g_ctrl_fd >= 0) close(g_ctrl_fd);

        /* Apply user identity if not root and we have a name */
        if (strcmp(svc->user, "root") != 0) {
            struct passwd *pw = getpwnam(svc->user);
            if (pw) {
                if (setgid(pw->pw_gid) != 0 || setuid(pw->pw_uid) != 0) {
                    perror("[SVCMGR-CHILD] setuid/setgid");
                    _exit(1);
                }
            } else {
                fprintf(stderr, "[SVCMGR-CHILD] User '%s' not found\n", svc->user);
                /* Continue as current user rather than dying */
            }
        }

        execv(args[0], args);
        perror("[SVCMGR-CHILD] execv");
        _exit(127);
    }

    /* ===== PARENT ===== */
    svc->pid         = pid;
    svc->state       = SVC_RUNNING;
    svc->last_start  = time(NULL);
    svc->exit_code   = 0;
    printf("[SVCMGR] Started '%s' as PID %d\n", svc->name, (int)pid);
    return 0;
}

/* ---------------------------------------------------------------------------
 * svc_stop – send SIGTERM, wait up to 5 seconds, then SIGKILL
 * ------------------------------------------------------------------------- */
static int svc_stop(service_t *svc)
{
    if (svc->pid <= 0) {
        fprintf(stderr, "[SVCMGR] Service '%s' not running\n", svc->name);
        return -1;
    }

    svc->enabled = 0; /* Prevent restart after stop */

    kill(svc->pid, SIGTERM);

    /* Wait up to 5 seconds for graceful termination */
    for (int i = 0; i < 50; i++) {
        usleep(100000); /* 100ms */
        if (waitpid(svc->pid, NULL, WNOHANG) == svc->pid) {
            svc->pid   = 0;
            svc->state = SVC_STOPPED;
            printf("[SVCMGR] Service '%s' stopped gracefully\n", svc->name);
            return 0;
        }
    }

    /* Mercy is for the weak */
    kill(svc->pid, SIGKILL);
    waitpid(svc->pid, NULL, 0);
    svc->pid   = 0;
    svc->state = SVC_STOPPED;
    printf("[SVCMGR] Service '%s' killed with SIGKILL\n", svc->name);
    return 0;
}

/* ---------------------------------------------------------------------------
 * find_service – look up by name
 * ------------------------------------------------------------------------- */
static service_t *find_service(const char *name)
{
    for (int i = 0; i < g_nsvc; i++)
        if (strcmp(g_svcs[i].name, name) == 0)
            return &g_svcs[i];
    return NULL;
}

/* ---------------------------------------------------------------------------
 * reap_children – called from SIGCHLD handler / main loop.
 * Checks each service's PID and handles restart logic.
 * ------------------------------------------------------------------------- */
static void reap_children(void)
{
    int status;
    pid_t pid;

    while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
        /* Find which service this was */
        service_t *svc = NULL;
        for (int i = 0; i < g_nsvc; i++) {
            if (g_svcs[i].pid == pid) {
                svc = &g_svcs[i];
                break;
            }
        }

        if (!svc) {
            /* Unknown child – PID 1 reaping stray processes. Normal. */
            continue;
        }

        svc->exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        svc->pid       = 0;
        svc->state     = (svc->exit_code == 0) ? SVC_STOPPED : SVC_FAILED;

        printf("[SVCMGR] Service '%s' (PID %d) exited, code=%d\n",
               svc->name, (int)pid, svc->exit_code);

        if (!svc->enabled) continue; /* Was explicitly stopped – don't restart */

        /* Restart decision matrix */
        int should_restart = 0;
        switch (svc->restart) {
        case RESTART_ALWAYS:      should_restart = 1;                       break;
        case RESTART_ON_FAILURE:  should_restart = (svc->exit_code != 0);  break;
        case RESTART_NEVER:       should_restart = 0;                       break;
        }

        if (should_restart) {
            svc->restart_count++;
            printf("[SVCMGR] Restarting '%s' in %d seconds (restart #%d)\n",
                   svc->name, svc->delay_sec, svc->restart_count);
            /* Use alarm/sleep approach: sleep in a forked waiter.
             * For Phase 3: just sleep here directly (single-threaded). */
            if (svc->delay_sec > 0)
                sleep((unsigned int)svc->delay_sec);
            svc_start(svc);
        }
    }
}

/* ---------------------------------------------------------------------------
 * Control socket command handler
 * ------------------------------------------------------------------------- */
static void handle_ctrl(int fd)
{
    char buf[512];
    char resp[RESP_SIZE];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    if (n <= 0) { close(fd); return; }
    buf[n] = '\0';

    /* Strip newline */
    size_t len = strlen(buf);
    while (len > 0 && (buf[len-1] == '\n' || buf[len-1] == '\r'))
        buf[--len] = '\0';

    printf("[SVCMGR] Control command: '%s'\n", buf);

    /* Parse verb:name */
    char *colon = strchr(buf, ':');
    char *verb  = buf;
    char *name  = NULL;
    if (colon) {
        *colon = '\0';
        name = colon + 1;
    }

    if (strcmp(verb, "LIST") == 0) {
        int off = 0;
        for (int i = 0; i < g_nsvc; i++) {
            off += snprintf(resp + off, RESP_SIZE - off - 1,
                            "%s %s pid=%d restarts=%d\n",
                            g_svcs[i].name,
                            svc_state_str(g_svcs[i].state),
                            (int)g_svcs[i].pid,
                            g_svcs[i].restart_count);
        }
        if (off == 0) snprintf(resp, RESP_SIZE, "(no services)\n");

    } else if (strcmp(verb, "STATUS") == 0 && name) {
        service_t *svc = find_service(name);
        if (!svc) {
            snprintf(resp, RESP_SIZE, "ERR:NOTFOUND:%s\n", name);
        } else {
            snprintf(resp, RESP_SIZE,
                     "%s state=%s pid=%d restarts=%d last_exit=%d\n",
                     svc->name, svc_state_str(svc->state),
                     (int)svc->pid, svc->restart_count, svc->exit_code);
        }

    } else if (strcmp(verb, "START") == 0 && name) {
        service_t *svc = find_service(name);
        if (!svc) {
            snprintf(resp, RESP_SIZE, "ERR:NOTFOUND:%s\n", name);
        } else {
            svc->enabled = 1;
            int rc = svc_start(svc);
            snprintf(resp, RESP_SIZE, rc == 0 ? "OK\n" : "ERR:START_FAILED\n");
        }

    } else if (strcmp(verb, "STOP") == 0 && name) {
        service_t *svc = find_service(name);
        if (!svc) {
            snprintf(resp, RESP_SIZE, "ERR:NOTFOUND:%s\n", name);
        } else {
            int rc = svc_stop(svc);
            snprintf(resp, RESP_SIZE, rc == 0 ? "OK\n" : "ERR:STOP_FAILED\n");
        }

    } else if (strcmp(verb, "RESTART") == 0 && name) {
        service_t *svc = find_service(name);
        if (!svc) {
            snprintf(resp, RESP_SIZE, "ERR:NOTFOUND:%s\n", name);
        } else {
            svc_stop(svc);
            svc->enabled = 1;
            int rc = svc_start(svc);
            snprintf(resp, RESP_SIZE, rc == 0 ? "OK\n" : "ERR:RESTART_FAILED\n");
        }

    } else {
        snprintf(resp, RESP_SIZE, "ERR:UNKNOWN_CMD:%s\n", verb);
    }

    write(fd, resp, strlen(resp));
    close(fd);
}

/* ---------------------------------------------------------------------------
 * Signal handlers
 * ------------------------------------------------------------------------- */
static void sig_chld(int sig)
{
    (void)sig;
    /* Actual reaping happens in main loop – just set a flag */
    /* NOTE: reap_children() is safe to call from the main loop;
     * we don't do it in the signal handler to avoid async-signal-safety issues */
}

static void sig_term(int sig)
{
    (void)sig;
    g_running = 0;
}

/* ---------------------------------------------------------------------------
 * Setup control socket
 * ------------------------------------------------------------------------- */
static int setup_ctrl_socket(void)
{
    struct sockaddr_un addr;

    g_ctrl_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (g_ctrl_fd < 0) { perror("[SVCMGR] socket"); return -1; }

    fcntl(g_ctrl_fd, F_SETFD,  FD_CLOEXEC);
    fcntl(g_ctrl_fd, F_SETFL,  O_NONBLOCK);

    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, CTRL_SOCKET, sizeof(addr.sun_path) - 1);
    unlink(CTRL_SOCKET);

    if (bind(g_ctrl_fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        perror("[SVCMGR] bind"); return -1;
    }
    chmod(CTRL_SOCKET, 0660);

    if (listen(g_ctrl_fd, BACKLOG) < 0) {
        perror("[SVCMGR] listen"); return -1;
    }

    return 0;
}

/* ---------------------------------------------------------------------------
 * main
 * ------------------------------------------------------------------------- */
int main(void)
{
    printf("[SVCMGR] Riza Service Manager starting...\n");
    printf("[SVCMGR] No systemd. No mercy. Only services.\n");

    signal(SIGCHLD, sig_chld);
    signal(SIGTERM, sig_term);
    signal(SIGINT,  sig_term);
    signal(SIGPIPE, SIG_IGN);

    mkdir("/etc/riza",          0755);
    mkdir("/etc/riza/services", 0755);
    mkdir("/run/riza",          0755);

    load_all_services();

    if (setup_ctrl_socket() != 0) {
        fprintf(stderr, "[SVCMGR] Failed to create control socket – exiting\n");
        return 1;
    }

    /* Start all enabled services */
    for (int i = 0; i < g_nsvc; i++) {
        if (g_svcs[i].enabled)
            svc_start(&g_svcs[i]);
    }

    printf("[SVCMGR] Running. Control socket at %s\n", CTRL_SOCKET);

    while (g_running) {
        /* Accept control connections (non-blocking) */
        int cfd = accept(g_ctrl_fd, NULL, NULL);
        if (cfd >= 0) {
            handle_ctrl(cfd);
        } else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
            perror("[SVCMGR] accept");
        }

        /* Reap any dead children */
        reap_children();

        usleep(100000); /* 100ms poll interval – good enough for a service manager */
    }

    printf("[SVCMGR] Shutting down – stopping all services\n");
    for (int i = 0; i < g_nsvc; i++) {
        if (g_svcs[i].pid > 0) {
            g_svcs[i].enabled = 0;
            svc_stop(&g_svcs[i]);
        }
    }

    close(g_ctrl_fd);
    unlink(CTRL_SOCKET);
    printf("[SVCMGR] All services stopped. Goodbye.\n");
    return 0;
}
