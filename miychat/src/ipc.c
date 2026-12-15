#include "ipc.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

static char g_path[200] = "/tmp/msgd.sock";
static int g_fd = -1;
static char g_buf[65536]; static int g_len = 0;
static time_t g_retry = 0;

void ipc_init(const char *path) { if (path) snprintf(g_path, sizeof g_path, "%s", path); }
int ipc_connected(void) { return g_fd >= 0; }

static void try_connect(void) {
    time_t now = time(NULL); if (now == g_retry) return; g_retry = now;                 /* at most once a second */
    int s = socket(AF_UNIX, SOCK_STREAM, 0); if (s < 0) return;
    struct sockaddr_un a; memset(&a, 0, sizeof a); a.sun_family = AF_UNIX;
    if (strlen(g_path) >= sizeof a.sun_path) { close(s); return; }                    /* too long for a socket address: never connect to a cut-off path */
    snprintf(a.sun_path, sizeof a.sun_path, "%s", g_path);
    if (connect(s, (struct sockaddr *)&a, sizeof a) < 0) { close(s); return; }
    fcntl(s, F_SETFL, O_NONBLOCK); g_fd = s; g_len = 0;
}

int ipc_send(const char *line) {
    if (g_fd < 0) return -1;
    size_t n = strlen(line); char *b = malloc(n + 1); if (!b) return -1; memcpy(b, line, n); b[n] = '\n';
    ssize_t r = send(g_fd, b, n + 1, MSG_NOSIGNAL); free(b);
    if (r != (ssize_t)(n + 1)) { close(g_fd); g_fd = -1; return -1; }
    return 0;
}

J *ipc_next(void) {
    if (g_fd < 0) { try_connect(); return NULL; }
    for (;;) {
        char *nl = memchr(g_buf, '\n', g_len);
        if (nl) {
            *nl = 0; J *j = j_parse(g_buf);
            int used = (int)(nl - g_buf) + 1; memmove(g_buf, g_buf + used, g_len - used); g_len -= used;
            if (j) return j;
            continue;
        }
        if (g_len >= (int)sizeof g_buf - 1) { g_len = 0; continue; }       /* garbage: drop */
        int r = recv(g_fd, g_buf + g_len, sizeof g_buf - 1 - g_len, 0);
        if (r > 0) { g_len += r; continue; }
        if (r < 0 && (errno == EAGAIN || errno == EINTR)) return NULL;
        close(g_fd); g_fd = -1; return NULL;                                 /* msgd went away */
    }
}
