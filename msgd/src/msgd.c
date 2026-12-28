/* msgd: Miychat background helper for the Miyoo Mini.
 * Holds a wss:// connection to the Miychat server, stores messages in an inbox file, shows a RetroArch
 * pop-up (SHOW_MSG over UDP) and buzzes the motor. Usage:
 *   msgd                      run the daemon
 *   msgd login USER PASS      log in, save the token (also: signup)
 *   msgd vibetest | popuptest TEXT
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>

#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/error.h"
#include "mbedtls/sha1.h"
#include "mbedtls/base64.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"
#include "certs.h"

#define MAX_FRAME 65536
#define MBEDTLS_ERR_NET_SEND_FAILED  -0x004E
#define MBEDTLS_ERR_NET_RECV_FAILED  -0x004C
#define MBEDTLS_ERR_NET_CONN_RESET   -0x0050
#define MAX_TEXT 512

/* ---------- logging & config ---------- */
static char g_dir[256] = "/mnt/SDCARD/.miychat";
static volatile sig_atomic_t g_stop = 0;

static void logf_(const char *fmt, ...) {
    char ts[32]; time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
    strftime(ts, sizeof ts, "%m-%d %H:%M:%S", &tm);
    va_list ap; va_start(ap, fmt);
    fprintf(stderr, "%s ", ts); vfprintf(stderr, fmt, ap); fputc('\n', stderr);
    va_end(ap);
}

typedef struct {
    char user[64], token[128], host[128], path[64];
    char tz[64];                                              /* optional override ("tz=" in config); normally empty: the server says which timezone this device is in */
    int port, tls, popups, vibe, dnd, quiet_start, quiet_end;   /* minutes since midnight, -1 = off */
    int vibe_gpio, vibe_active_low, ra_port, force_ra, reply, reply_window, p2p, p2p_timeout, resume_slot;
    char app_cmd[200], app_cmd_file[100], quick_flag[100], ra_cfg[160];
    int icon, icon_x, icon_y, online_alerts, alert_gap, sound, idle_secs, play_delay;                           /* the unread-message icon on the OnionOS menu */
    char ra_host[64], activity[16];     /* what friends may see: everything / game / online / invisible */
} Cfg;

static void cfg_path(char *out, size_t n, const char *name) { snprintf(out, n, "%s/%s", g_dir, name); }

static int parse_hhmm(const char *v) {
    int h, m; if (sscanf(v, "%d:%d", &h, &m) != 2 || h < 0 || h > 23 || m < 0 || m > 59) return -1;
    return h * 60 + m;
}

static void cfg_load(Cfg *c) {
    memset(c, 0, sizeof *c);
    c->host[0] = 0; strcpy(c->path, "/miychat/ws"); strcpy(c->ra_host, "127.0.0.1"); strcpy(c->activity, "everything"); c->alert_gap = 60; c->sound = 1; c->idle_secs = 600; c->icon = 1; c->icon_x = 420; c->icon_y = 8;
    c->port = 443; c->tls = 1; c->popups = 1; c->vibe = 1; c->quiet_start = c->quiet_end = -1;
    c->vibe_gpio = 48; c->vibe_active_low = 1; c->ra_port = 55355; c->reply = 1; c->reply_window = 15; c->p2p = 1; c->p2p_timeout = 10; c->resume_slot = 0;
    snprintf(c->app_cmd, sizeof c->app_cmd, "sh /mnt/SDCARD/App/Miychat/launch.sh"); snprintf(c->app_cmd_file, sizeof c->app_cmd_file, "/mnt/SDCARD/.tmp_update/cmd_to_run.sh"); snprintf(c->quick_flag, sizeof c->quick_flag, "/tmp/quick_switch"); snprintf(c->ra_cfg, sizeof c->ra_cfg, "/mnt/SDCARD/RetroArch/.retroarch/retroarch.cfg");
    for (int pass = 0; pass < 3; pass++) {              /* the app's "server" file (which server to use), an optional override next to the helper, then "config" (the user's own settings) */
    char p[300], line[256];
    if (pass == 0) snprintf(p, sizeof p, "%s/../App/Miychat/server", g_dir); else cfg_path(p, sizeof p, pass == 1 ? "server" : "config");
    FILE *f = fopen(p, "r"); if (!f) continue;
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '='); if (!eq || line[0] == '#') continue;
        *eq = 0; char *k = line, *v = eq + 1; v[strcspn(v, "\r\n")] = 0;
        if (!strcmp(k, "user")) snprintf(c->user, sizeof c->user, "%s", v);
        else if (!strcmp(k, "token")) snprintf(c->token, sizeof c->token, "%s", v);
        else if (!strcmp(k, "host")) snprintf(c->host, sizeof c->host, "%s", v);
        else if (!strcmp(k, "path")) snprintf(c->path, sizeof c->path, "%s", v);
        else if (!strcmp(k, "ra_host")) snprintf(c->ra_host, sizeof c->ra_host, "%s", v);
        else if (!strcmp(k, "activity")) { if (!strcmp(v, "everything") || !strcmp(v, "game") || !strcmp(v, "online") || !strcmp(v, "invisible")) snprintf(c->activity, sizeof c->activity, "%s", v); }
        else if (!strcmp(k, "icon")) c->icon = atoi(v);
        else if (!strcmp(k, "sound")) c->sound = atoi(v);
        else if (!strcmp(k, "idle_secs")) c->idle_secs = atoi(v);
        else if (!strcmp(k, "online_alerts")) c->online_alerts = atoi(v);
        else if (!strcmp(k, "play_delay")) c->play_delay = atoi(v);      /* Play: frames of input delay; 0 = automatic by connection type */
        else if (!strcmp(k, "alert_gap")) c->alert_gap = atoi(v);
        else if (!strcmp(k, "icon_x")) c->icon_x = atoi(v);
        else if (!strcmp(k, "icon_y")) c->icon_y = atoi(v);
        else if (!strcmp(k, "port")) c->port = atoi(v);
        else if (!strcmp(k, "tls")) c->tls = atoi(v);
        else if (!strcmp(k, "popups")) c->popups = atoi(v);
        else if (!strcmp(k, "vibe")) c->vibe = atoi(v);
        else if (!strcmp(k, "dnd")) c->dnd = atoi(v);
        else if (!strcmp(k, "tz") && v[0] && strlen(v) < sizeof c->tz) strcpy(c->tz, v);
        else if (!strcmp(k, "quiet_start")) c->quiet_start = parse_hhmm(v);
        else if (!strcmp(k, "quiet_end")) c->quiet_end = parse_hhmm(v);
        else if (!strcmp(k, "vibe_gpio")) c->vibe_gpio = atoi(v);
        else if (!strcmp(k, "vibe_active_low")) c->vibe_active_low = atoi(v);
        else if (!strcmp(k, "ra_port")) c->ra_port = atoi(v);
        else if (!strcmp(k, "resume_slot")) c->resume_slot = atoi(v);
        else if (!strcmp(k, "ra_cfg")) snprintf(c->ra_cfg, sizeof c->ra_cfg, "%s", v);
        else if (!strcmp(k, "quick_flag")) snprintf(c->quick_flag, sizeof c->quick_flag, "%s", v);
        else if (!strcmp(k, "app_cmd_file")) snprintf(c->app_cmd_file, sizeof c->app_cmd_file, "%s", v);
        else if (!strcmp(k, "reply")) c->reply = atoi(v);
        else if (!strcmp(k, "p2p")) c->p2p = atoi(v);
        else if (!strcmp(k, "p2p_timeout")) { c->p2p_timeout = atoi(v); if (c->p2p_timeout < 1 || c->p2p_timeout > 120) c->p2p_timeout = 10; }
        else if (!strcmp(k, "reply_window")) { c->reply_window = atoi(v); if (c->reply_window < 3 || c->reply_window > 120) c->reply_window = 15; }
    }
    fclose(f);
    }
    c->force_ra = getenv("MIYCHAT_FORCE_RA") != NULL;               /* tests only: pretend RetroArch is running (not a config option) */
}

/* rewrite one key, keep the rest */
static void cfg_set(const char *key, const char *val) {
    char p[300], tmp[310], line[256]; cfg_path(p, sizeof p, "config"); snprintf(tmp, sizeof tmp, "%s.tmp", p);
    mkdir(g_dir, 0700);
    FILE *in = fopen(p, "r"), *out = fopen(tmp, "w"); if (!out) return;
    size_t kl = strlen(key); int done = 0;
    while (in && fgets(line, sizeof line, in)) {
        if (!strncmp(line, key, kl) && line[kl] == '=') { fprintf(out, "%s=%s\n", key, val); done = 1; }
        else fputs(line, out);
    }
    if (!done) fprintf(out, "%s=%s\n", key, val);
    if (in) fclose(in);
    fclose(out); chmod(tmp, 0600); rename(tmp, p);
}

/* ---------- tiny JSON helpers (server puts "t" first; messages are flat) ---------- */
static const char *jfind(const char *j, const char *key) {
    char pat[64]; snprintf(pat, sizeof pat, "\"%s\":", key);
    const char *p = strstr(j, pat); if (!p) return NULL;
    p += strlen(pat); while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;               /* tolerate "key": "value"; OnionOS writes a tab there in its apps' config.json */
    return p;
}

static int hexv(int c) { return isdigit(c) ? c - '0' : (tolower(c) >= 'a' && tolower(c) <= 'f') ? tolower(c) - 'a' + 10 : -1; }

static int jstr(const char *j, const char *key, char *out, size_t cap) {
    const char *p = jfind(j, key); if (!p || *p != '"') return 0;
    p++; size_t n = 0;
    while (*p && *p != '"' && n + 5 < cap) {
        if (*p == '\\') {
            p++;
            if (*p == 'n' || *p == 't' || *p == 'r') { out[n++] = ' '; p++; }
            else if (*p == 'u') {
                unsigned cp = 0; int i;
                for (i = 1; i <= 4; i++) { int h = hexv(p[i]); if (h < 0) break; cp = cp * 16 + h; }
                p += (i == 5) ? 5 : 1;
                if (cp >= 0xD800 && cp < 0xDC00 && p[0] == '\\' && p[1] == 'u') {   /* surrogate pair -> 4-byte UTF-8 */
                    unsigned lo = 0; int k;
                    for (k = 2; k <= 5; k++) { int h = hexv(p[k]); if (h < 0) break; lo = lo * 16 + h; }
                    if (k == 6 && lo >= 0xDC00 && lo < 0xE000) {
                        p += 6; cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        out[n++] = 0xF0 | (cp >> 18); out[n++] = 0x80 | ((cp >> 12) & 63);
                        out[n++] = 0x80 | ((cp >> 6) & 63); out[n++] = 0x80 | (cp & 63);
                    } else out[n++] = '?';
                } else if (cp >= 0xD800 && cp < 0xE000) out[n++] = '?';
                else if (cp < 0x80) out[n++] = (char)cp;
                else if (cp < 0x800) { out[n++] = 0xC0 | (cp >> 6); out[n++] = 0x80 | (cp & 63); }
                else { out[n++] = 0xE0 | (cp >> 12); out[n++] = 0x80 | ((cp >> 6) & 63); out[n++] = 0x80 | (cp & 63); }
            } else out[n++] = *p++;
        } else out[n++] = *p++;
    }
    out[n] = 0; return 1;
}

static int jint(const char *j, const char *key, long long *out) {
    const char *p = jfind(j, key); if (!p) return 0;
    char *e; long long v = strtoll(p, &e, 10); if (e == p) return 0; *out = v; return 1;
}

static int jtrue(const char *j, const char *key);
static void jescape(FILE *f, const char *s) {
    fputc('"', f);
    for (; *s; s++) {
        unsigned char c = *s;
        if (c == '"' || c == '\\') { fputc('\\', f); fputc(c, f); }
        else if (c < 32) fprintf(f, "\\u%04x", c);
        else fputc(c, f);
    }
    fputc('"', f);
}

static void jesc_buf(char *out, size_t cap, const char *s) {
    size_t n = 0;
    for (; *s && n + 8 < cap; s++) {
        unsigned char c = *s;
        if (c == '"' || c == '\\') { out[n++] = '\\'; out[n++] = c; }
        else if (c < 32) n += snprintf(out + n, 8, "\\u%04x", c);
        else out[n++] = c;
    }
    out[n] = 0;
}

/* ---------- connection: TCP (+TLS) + WebSocket ---------- */
typedef struct {
    int fd, tls;
    mbedtls_ssl_context ssl; mbedtls_ssl_config conf; mbedtls_x509_crt ca;
    mbedtls_ctr_drbg_context drbg; mbedtls_entropy_context entropy;
} Conn;

static int wait_fd(int fd, short ev, int ms) {
    struct pollfd p = { fd, ev, 0 };
    int r; do { r = poll(&p, 1, ms); } while (r < 0 && errno == EINTR && !g_stop);
    return r;
}

static int bio_send(void *ctx, const unsigned char *b, size_t n) {
    int r = send(*(int *)ctx, b, n, MSG_NOSIGNAL);
    if (r < 0) return (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_NET_SEND_FAILED;
    return r;
}
static int bio_recv(void *ctx, unsigned char *b, size_t n) {
    int r = recv(*(int *)ctx, b, n, 0);
    if (r < 0) return (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_NET_RECV_FAILED;
    if (r == 0) return MBEDTLS_ERR_NET_CONN_RESET;
    return r;
}

#ifndef BUILD_EPOCH
#define BUILD_EPOCH 1796860800LL                                    /* when this was built (release builds pass the real time): a clock earlier than this is wrong */
#endif
/* Why the last connection attempt failed, in words for the person at the Miyoo (shown in the app, also written to msgd.log). */
static char g_why[100] = "";
static void why_set(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vsnprintf(g_why, sizeof g_why, fmt, ap); va_end(ap);
    time_t t = time(NULL); struct tm tm; gmtime_r(&t, &tm); char ts[32]; strftime(ts, sizeof ts, "%Y-%m-%d %H:%M UTC", &tm);
    logf_("why: %s (Miyoo clock %s)", g_why, ts);
}
/* Cert dates can't be trusted while the clock is behind (a Miyoo without WiFi time can be months or years off): ignore date errors then. */
static int verify_cb(void *ctx, mbedtls_x509_crt *crt, int depth, uint32_t *flags) {
    (void)ctx; (void)crt; (void)depth;
    if (time(NULL) < BUILD_EPOCH) *flags &= ~(uint32_t)(MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE);
    return 0;
}

/* returns >0 bytes, 0 on timeout, -1 on error/closed */
static int io_read(Conn *c, uint8_t *buf, size_t n, int ms) {
    for (;;) {
        if (g_stop) return -1;
        if (c->tls) {
            int r = mbedtls_ssl_read(&c->ssl, buf, n);
            if (r > 0) return r;
            if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) return -1;
        } else {
            int r = recv(c->fd, buf, n, 0);
            if (r > 0) return r;
            if (r == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) return -1;
        }
        int w = wait_fd(c->fd, POLLIN, ms);
        if (w == 0) return 0;
        if (w < 0) return -1;
    }
}

static int io_write(Conn *c, const uint8_t *buf, size_t n) {
    size_t off = 0;
    while (off < n) {
        int r;
        if (c->tls) {
            r = mbedtls_ssl_write(&c->ssl, buf + off, n - off);
            if (r == MBEDTLS_ERR_SSL_WANT_WRITE || r == MBEDTLS_ERR_SSL_WANT_READ) { if (wait_fd(c->fd, POLLOUT | POLLIN, 10000) <= 0) return -1; continue; }
            if (r < 0) return -1;
        } else {
            r = send(c->fd, buf + off, n - off, MSG_NOSIGNAL);
            if (r < 0) { if (errno == EAGAIN || errno == EINTR) { if (wait_fd(c->fd, POLLOUT, 10000) <= 0) return -1; continue; } return -1; }
        }
        off += r;
    }
    return 0;
}

static int read_exact(Conn *c, uint8_t *buf, size_t n, int first_ms) {
    size_t got = 0;
    while (got < n) {
        int r = io_read(c, buf + got, n - got, got ? 10000 : first_ms);
        if (r < 0) return -1;
        if (r == 0) { if (got == 0) return 0; return -1; }
        got += r;
    }
    return 1;
}

static void conn_close(Conn *c) {
    if (c->tls) {
        mbedtls_ssl_free(&c->ssl); mbedtls_ssl_config_free(&c->conf); mbedtls_x509_crt_free(&c->ca);
        mbedtls_ctr_drbg_free(&c->drbg); mbedtls_entropy_free(&c->entropy);
    }
    if (c->fd >= 0) close(c->fd);
    c->fd = -1;
}

static int conn_open(Conn *c, const Cfg *cfg) {
    memset(c, 0, sizeof *c); c->fd = -1; c->tls = cfg->tls;
    struct addrinfo hints = { .ai_socktype = SOCK_STREAM }, *res = NULL; char port[8];
    snprintf(port, sizeof port, "%d", cfg->port);
    if (getaddrinfo(cfg->host, port, &hints, &res) || !res) { logf_("dns failed for %s", cfg->host); why_set("No internet: can't find the server"); return -1; }
    int fd = -1;
    for (struct addrinfo *a = res; a && fd < 0; a = a->ai_next) {
        int s = socket(a->ai_family, SOCK_STREAM, 0); if (s < 0) continue;
        fcntl(s, F_SETFL, O_NONBLOCK);
        int r = connect(s, a->ai_addr, a->ai_addrlen);
        if (r < 0 && errno == EINPROGRESS && wait_fd(s, POLLOUT, 10000) > 0) {
            int err = 0; socklen_t l = sizeof err; getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &l); r = err ? -1 : 0;
        }
        if (r == 0) fd = s; else close(s);
    }
    freeaddrinfo(res);
    if (fd < 0) { logf_("connect failed"); why_set("Can't connect: check WiFi and internet"); return -1; }
    int one = 1; setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof one);
    c->fd = fd;
    g_why[0] = 0;
    if (!c->tls) return 0;
    mbedtls_ssl_init(&c->ssl); mbedtls_ssl_config_init(&c->conf); mbedtls_x509_crt_init(&c->ca);
    mbedtls_ctr_drbg_init(&c->drbg); mbedtls_entropy_init(&c->entropy);
    int rc;
    if ((rc = mbedtls_ctr_drbg_seed(&c->drbg, mbedtls_entropy_func, &c->entropy, (const unsigned char *)"msgd", 4)) ||
        (rc = mbedtls_x509_crt_parse(&c->ca, (const unsigned char *)CA_PEM, sizeof CA_PEM)) ||
        (rc = mbedtls_ssl_config_defaults(&c->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT))) {
        logf_("tls init failed: -0x%04x", -rc); why_set("Secure connection setup failed (-0x%04x)", -rc); conn_close(c); return -1;
    }
    mbedtls_ssl_conf_min_tls_version(&c->conf, MBEDTLS_SSL_VERSION_TLS1_2);
    mbedtls_ssl_conf_authmode(&c->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&c->conf, &c->ca, NULL);
    mbedtls_ssl_conf_verify(&c->conf, verify_cb, NULL);
    mbedtls_ssl_conf_rng(&c->conf, mbedtls_ctr_drbg_random, &c->drbg);
    if ((rc = mbedtls_ssl_setup(&c->ssl, &c->conf)) || (rc = mbedtls_ssl_set_hostname(&c->ssl, cfg->host))) {
        logf_("tls setup failed: -0x%04x", -rc); why_set("Secure connection setup failed (-0x%04x)", -rc); conn_close(c); return -1;
    }
    mbedtls_ssl_set_bio(&c->ssl, &c->fd, bio_send, bio_recv, NULL);
    time_t deadline = time(NULL) + 20;
    for (;;) {
        rc = mbedtls_ssl_handshake(&c->ssl);
        if (rc == 0) break;
        if ((rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) && time(NULL) < deadline) {
            wait_fd(c->fd, rc == MBEDTLS_ERR_SSL_WANT_READ ? POLLIN : POLLOUT, 5000); continue;
        }
        char eb[100]; mbedtls_strerror(rc, eb, sizeof eb);
        logf_("tls handshake failed: %s", eb);
        if (rc == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED) {
            uint32_t fl = mbedtls_ssl_get_verify_result(&c->ssl); logf_("certificate flags 0x%x", fl);
            if (fl & (MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE)) { time_t t = time(NULL); struct tm tm; gmtime_r(&t, &tm); why_set("Certificate dates fail: Miyoo clock is %04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday); }
            else why_set("Server certificate not trusted (0x%x)", fl);
        } else if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) why_set("Timed out: the server did not answer");
        else why_set("Secure connection failed (-0x%04x)", -rc);
        conn_close(c); return -1;
    }
    return 0;
}

static int ws_handshake(Conn *c, const Cfg *cfg) {
    uint8_t rnd[16], b64[40]; size_t bl;
    FILE *u = fopen("/dev/urandom", "r"); if (!u || fread(rnd, 1, 16, u) != 16) { if (u) fclose(u); return -1; } fclose(u);
    mbedtls_base64_encode(b64, sizeof b64, &bl, rnd, 16); b64[bl] = 0;
    char req[512];
    int n = snprintf(req, sizeof req, "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                     "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n", cfg->path, cfg->host, b64);
    if (io_write(c, (uint8_t *)req, n) < 0) return -1;
    char resp[1024]; size_t len = 0;
    while (len < sizeof resp - 1) {
        uint8_t ch; int r = io_read(c, &ch, 1, 10000); if (r <= 0) return -1;
        resp[len++] = ch;
        if (len >= 4 && !memcmp(resp + len - 4, "\r\n\r\n", 4)) break;
    }
    resp[len] = 0;
    if (!strstr(resp, " 101 ")) { logf_("websocket upgrade refused: %.40s", resp); why_set("Server refused the connection: %.30s", resp); return -1; }
    /* verify Sec-WebSocket-Accept */
    uint8_t sha[20], want[40]; char in[80];
    snprintf(in, sizeof in, "%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", b64);
    mbedtls_sha1((uint8_t *)in, strlen(in), sha); mbedtls_base64_encode(want, sizeof want, &bl, sha, 20); want[bl] = 0;
    return strstr(resp, (char *)want) ? 0 : -1;
}

static int ws_send(Conn *c, int op, const char *data, size_t n) {
    uint8_t hdr[14]; size_t h = 0; uint8_t mask[4];
    FILE *u = fopen("/dev/urandom", "r"); if (!u || fread(mask, 1, 4, u) != 4) { if (u) fclose(u); return -1; } fclose(u);
    hdr[h++] = 0x80 | op;
    if (n < 126) hdr[h++] = 0x80 | n;
    else { hdr[h++] = 0x80 | 126; hdr[h++] = n >> 8; hdr[h++] = n & 255; }
    memcpy(hdr + h, mask, 4); h += 4;
    uint8_t *buf = malloc(h + n); if (!buf) return -1;
    memcpy(buf, hdr, h); for (size_t i = 0; i < n; i++) buf[h + i] = data[i] ^ mask[i & 3];
    int r = io_write(c, buf, h + n); free(buf); return r;
}

/* returns 1 frame, 0 timeout, -1 error. payload is NUL-terminated, caller frees. */
static int ws_recv(Conn *c, int ms, int *op, char **payload, size_t *plen) {
    uint8_t h[2]; int r = read_exact(c, h, 2, ms); if (r <= 0) return r;
    *op = h[0] & 15; size_t n = h[1] & 127;
    if ((h[0] & 0x70) || (h[1] & 0x80) || !(h[0] & 0x80) || *op == 0) return -1;   /* masked / fragmented / reserved */
    if (n == 126) { uint8_t e[2]; if (read_exact(c, e, 2, 10000) <= 0) return -1; n = (e[0] << 8) | e[1]; }
    else if (n == 127) return -1;
    if (n > MAX_FRAME) return -1;
    char *buf = malloc(n + 1); if (!buf) return -1;
    if (n && read_exact(c, (uint8_t *)buf, n, 10000) <= 0) { free(buf); return -1; }
    buf[n] = 0; *payload = buf; *plen = n; return 1;
}

/* ---------- notifications ---------- */
static int retroarch_running(const Cfg *cfg) {
    if (cfg->force_ra) return 1;
    const char *pr = getenv("MIYCHAT_PROC"); DIR *d = opendir(pr && *pr ? pr : "/proc"); if (!d) return 0;          /* MIYCHAT_PROC: tests give each device its own fake /proc */
    struct dirent *e; int found = 0;
    while (!found && (e = readdir(d))) {
        if (!isdigit((unsigned char)e->d_name[0])) continue;
        char p[64], comm[32] = ""; snprintf(p, sizeof p, "%s/%s/comm", pr && *pr ? pr : "/proc", e->d_name);
        FILE *f = fopen(p, "r"); if (!f) continue;
        if (fgets(comm, sizeof comm, f)) { if (strstr(comm, "retroarch") || !strncmp(comm, "ra32", 4)) found = 1; }
        fclose(f);
    }
    closedir(d); return found;
}

static long long g_clock_off;                                 /* server time minus this device's clock: Miyoos often have no battery clock, so "now" comes from the server */
static char g_tz[64];                                         /* this device's timezone as the server last said (POSIX TZ string); kept in the "tz" file so it is known before the next connect */
static void tz_remember(const char *tz) {
    if (!tz[0] || !strcmp(tz, g_tz) || strlen(tz) >= sizeof g_tz) return;
    for (const char *q = tz; *q; q++) if (!isalnum((unsigned char)*q) && !strchr("+-,.:/<>_", *q)) return;      /* only what a TZ string can hold: it ends up in a shell script */
    snprintf(g_tz, sizeof g_tz, "%s", tz);
    char p[300]; cfg_path(p, sizeof p, "tz"); FILE *f = fopen(p, "w"); if (f) { fprintf(f, "%s\n", g_tz); fclose(f); }
}
static void tz_apply(const Cfg *cfg) {                        /* override > the server's answer > the saved answer > OnionOS's own setting > UTC */
    static int loaded; if (!loaded) { loaded = 1; char p[300], ln[80] = ""; cfg_path(p, sizeof p, "tz"); FILE *f = fopen(p, "r");
        if (!f) f = fopen("/mnt/SDCARD/.tmp_update/config/.tz", "r");
        if (f) { if (fgets(ln, sizeof ln, f)) { ln[strcspn(ln, "\r\n")] = 0; if (!g_tz[0] && strlen(ln) < sizeof g_tz) snprintf(g_tz, sizeof g_tz, "%s", ln); } fclose(f); } }
    const char *z = cfg->tz[0] ? cfg->tz : g_tz; if (z[0]) setenv("TZ", z, 1); else unsetenv("TZ"); tzset();
}
static int in_quiet_hours(const Cfg *cfg) {
    if (cfg->quiet_start < 0 || cfg->quiet_end < 0 || cfg->quiet_start == cfg->quiet_end) return 0;
    tz_apply(cfg);
    time_t t = time(NULL) + (time_t)g_clock_off; struct tm tm; localtime_r(&t, &tm);      /* the true moment, shown in this device's own timezone */
    int m = tm.tm_hour * 60 + tm.tm_min;
    return cfg->quiet_start < cfg->quiet_end ? (m >= cfg->quiet_start && m < cfg->quiet_end)
                                             : (m >= cfg->quiet_start || m < cfg->quiet_end);
}

static void gpio_write(const char *path, const char *val) {
    int fd = open(path, O_WRONLY); if (fd < 0) return; if (write(fd, val, strlen(val)) < 0) {} close(fd);
}

static void vibrate(const Cfg *cfg) {
    char p[160], dir[96], num[16];
    snprintf(dir, sizeof dir, "/sys/class/gpio/gpio%d", cfg->vibe_gpio);
    struct stat st;
    if (stat(dir, &st)) { snprintf(num, sizeof num, "%d", cfg->vibe_gpio); gpio_write("/sys/class/gpio/export", num); usleep(50000); }
    snprintf(p, sizeof p, "%s/direction", dir); gpio_write(p, "out");
    snprintf(p, sizeof p, "%s/value", dir);
    const char *on = cfg->vibe_active_low ? "0" : "1", *off = cfg->vibe_active_low ? "1" : "0";
    gpio_write(p, on); usleep(90000); gpio_write(p, off); usleep(90000); gpio_write(p, on); usleep(90000); gpio_write(p, off);
}

/* sounds: ffplay (shipped with OnionOS) plays App/Miychat/message.wav (new message, a bubble pop) or online.wav (friend came online, a bell); started detached so nothing waits for it */
static void chime_at(const Cfg *cfg, const char *file, int start, int secs) {          /* secs 0: nothing is heard, it only gets the player off the SD card and into memory (see chime_warm) */
    if (!cfg->sound) return;
    const char *tl = getenv("MIYCHAT_BANNER_LOG");
    if (tl) { FILE *f = fopen(tl, "a"); if (f) { if (!secs) fprintf(f, "WARM\n"); else if (start) fprintf(f, "SOUND|%s@%d\n", file, start); else fprintf(f, "SOUND|%s\n", file); fclose(f); } return; }
    char wav[300]; snprintf(wav, sizeof wav, "%s/../App/Miychat/%s.wav", g_dir, file);
    struct stat st; if (stat(wav, &st)) return;
    pid_t p = fork(); if (p < 0) return;
    if (p == 0) {
        if (fork() != 0) _exit(0);                                  /* detach: the grandchild plays, init reaps it */
        int nul = open("/dev/null", O_RDWR); if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
        char tl_s[12], ss[12]; snprintf(tl_s, sizeof tl_s, "%d", secs); snprintf(ss, sizeof ss, "%d", start);
        setenv("LD_LIBRARY_PATH", "/lib:/config/lib:/mnt/SDCARD/miyoo/lib:/mnt/SDCARD/.tmp_update/lib:/mnt/SDCARD/.tmp_update/lib/parasyte", 1);
        if (nice(-10) == -1 && errno) {}                              /* msgd itself runs at a low priority: the sound must not stutter */
        setenv("LD_PRELOAD", "/mnt/SDCARD/miyoo/lib/libpadsp.so", 1);   /* sound goes through the OnionOS audio server, as for games */
        if (!secs) execl("/mnt/SDCARD/.tmp_update/bin/ffplay", "ffplay", "-nodisp", "-autoexit", "-t", "0.1", "-af", "volume=0", "-loglevel", "quiet", wav, (char *)NULL);
        else if (start) execl("/mnt/SDCARD/.tmp_update/bin/ffplay", "ffplay", "-nodisp", "-autoexit", "-ss", ss, "-t", tl_s, "-loglevel", "quiet", wav, (char *)NULL);
        else execl("/mnt/SDCARD/.tmp_update/bin/ffplay", "ffplay", "-nodisp", "-autoexit", "-t", tl_s, "-loglevel", "quiet", wav, (char *)NULL);
        _exit(0);
    }
    waitpid(p, NULL, 0);
}
static void chime_secs(const Cfg *cfg, const char *file, int secs) { chime_at(cfg, file, 0, secs); }
static void chime(const Cfg *cfg, const char *file) { chime_secs(cfg, file, 3); }
/* A scene's sound has to start with its animation. The first ffplay after a while loads for about a second from the SD card, a second one starts at once: so one runs silently just before a move. */
static void chime_warm(void) { static time_t at; time_t n = time(NULL); if (at && n >= at && n - at < 8) return; at = n; Cfg c; cfg_load(&c); chime_at(&c, "message", 0, 0); }

static void ra_send(const Cfg *cfg, const char *cmd) {          /* one RetroArch network command (UDP) */
    int s = socket(AF_INET, SOCK_DGRAM, 0); if (s < 0) return;
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(cfg->ra_port) };
    inet_pton(AF_INET, cfg->ra_host, &a.sin_addr);
    sendto(s, cmd, strlen(cmd), 0, (struct sockaddr *)&a, sizeof a); close(s);
}
static void popup_retroarch(const Cfg *cfg, const char *text) {
    char buf[MAX_TEXT + 16]; snprintf(buf, sizeof buf, "SHOW_MSG %s", text); ra_send(cfg, buf);
}
/* GET_STATUS -> 1 if RetroArch answers */
static int ra_alive(const Cfg *cfg) {
    int s = socket(AF_INET, SOCK_DGRAM, 0); if (s < 0) return 0;
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(cfg->ra_port) };
    inet_pton(AF_INET, cfg->ra_host, &a.sin_addr);
    struct timeval tv = { 0, 400000 }; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    sendto(s, "GET_STATUS", 10, 0, (struct sockaddr *)&a, sizeof a);
    char b[200]; int n = recv(s, b, sizeof b - 1, 0); close(s); return n > 0;
}

/* RetroArch's font is ASCII: map anything else to '?', drop control chars, shorten */
static void ra_text(char *out, size_t cap, const char *from, const char *text) {
    size_t n = 0; char tmp[MAX_TEXT];
    snprintf(tmp, sizeof tmp, "%s: %s", from, text);
    for (const unsigned char *p = (unsigned char *)tmp; *p && n + 4 < cap && n < 110; p++) {
        if (*p >= 32 && *p < 127) out[n++] = *p;
        else if (*p >= 0xC0) out[n++] = '?';            /* lead byte of a multibyte char */
    }
    if (n >= 110) { out[n++] = '.'; out[n++] = '.'; }
    out[n] = 0;
}


/* ---------- banner: a pop-up message drawn straight onto the screen (any app, not just RetroArch) ----------
 * /dev/fb0 on the Miyoo Mini is three 640x480 pages (BGRA) and the panel is mounted upside down.
 * A short-lived child process keeps drawing the banner on whichever page is showing, then puts back what was under it
 * (only pixels still showing our banner, so anything the foreground program drew meanwhile is left alone). */
#include <linux/fb.h>
#include <sys/wait.h>
#include <sched.h>
#include <sys/mman.h>
#include "banner_font.h"
static long long mono_ms(void);
#define BN_W 400
#define BN_H 68
#define BN_X 120                                                 /* the card, as the viewer sees it: x 120..520, y 10..78 */
#define BN_Y 10
static pid_t g_banner = 0;
static volatile sig_atomic_t g_bn_stop = 0;
static void bn_term(int sig) { (void)sig; g_bn_stop = 1; }
static int bn_inside(int x, int y, int inset) {                  /* inside the card (square corners, like the app's screens), shrunk by inset */
    return x >= inset && y >= inset && x < BN_W - inset && y < BN_H - inset;
}
static int bn_text_ex(unsigned int *img, int IMW, int IMH, const BGlyph *g, const unsigned char *pool, int asc, int x, int base, const char *t, unsigned int col, int maxx) {
    for (; *t; t++) {
        int c = (unsigned char)*t; if (c < 32 || c > 126) c = '?';
        const BGlyph *q = &g[c - 32]; if (x + q->adv > maxx) break;
        for (int yy = 0; yy < q->h; yy++) for (int xx = 0; xx < q->w; xx++) {
            int px = x + q->xo + xx, py = base + q->yo + yy; if (px < 0 || py < 0 || px >= IMW || py >= IMH) continue;
            unsigned a = pool[q->off + yy * q->w + xx]; if (!a) continue;
            unsigned int d = img[py * IMW + px], o = 0xFF000000;
            for (int sh = 0; sh < 24; sh += 8) { unsigned dc = (d >> sh) & 255, sc = (col >> sh) & 255; o |= ((dc * (255 - a) + sc * a) / 255) << sh; }
            img[py * IMW + px] = o;
        }
        x += q->adv;
    }
    (void)asc; return x;
}
static int bn_text(unsigned int *img, const BGlyph *g, const unsigned char *pool, int asc, int x, int base, const char *t, unsigned int col, int maxx) { return bn_text_ex(img, BN_W, BN_H, g, pool, asc, x, base, t, col, maxx); }
static int bn_width(const BGlyph *g, const char *t) { int w = 0; for (; *t; t++) { int c = (unsigned char)*t; if (c < 32 || c > 126) c = '?'; w += g[c - 32].adv; } return w; }
static int g_bn_colon = 1;                               /* "name:" before the text; alerts like "Finkleroy is online" have none */
static const char *g_bn_label = "NEW MESSAGE";           /* the small caption on the card: FILE OFFER for a friend sending a file */
/* the card in the app's style (0xAARRGGBB): dark-blue pixel border, blue header strip with the label, light panel, green sender + dark text */
static void bn_compose(unsigned int *img, unsigned char *inmask, const char *who, const char *msg, const char *hint) {
    const unsigned int INK = 0xFF10223A, BLUE = 0xFF1B6FC8, PANEL = 0xFFF2FAFF, GREEN = 0xFF1F8A2C, WHITE = 0xFFFFFFFF, LBLUE = 0xFFBFE6FF;
    for (int y = 0; y < BN_H; y++) for (int x = 0; x < BN_W; x++) {
        int o = bn_inside(x, y, 0), i = bn_inside(x, y, 3);
        inmask[y * BN_W + x] = (unsigned char)o;
        img[y * BN_W + x] = !o ? 0 : !i || (y >= 23 && y < 26) ? INK : y < 23 ? BLUE : PANEL;
    }
    char head[80]; const char *cap = g_bn_label; snprintf(head, sizeof head, hint && hint[0] ? "%s  -  %s" : "%s", cap, hint ? hint : "");
    bn_text(img, bf12_g, bf12_pool, BF12_ASC, 11, 19, head, INK, BN_W - 100); bn_text(img, bf12_g, bf12_pool, BF12_ASC, 10, 18, head, WHITE, BN_W - 100);   /* shadowed like the title bars */
    int mw = bn_width(bf12_g, "MIYCHAT"); bn_text(img, bf12_g, bf12_pool, BF12_ASC, BN_W - 10 - mw, 18, "MIYCHAT", LBLUE, BN_W);
    char lab[64]; snprintf(lab, sizeof lab, g_bn_colon ? "%.40s:" : "%.40s", who);
    int x = bn_text(img, bf20_g, bf20_pool, BF20_ASC, 12, 53, lab, GREEN, BN_W - 12) + bn_width(bf20_g, " ");
    char m[200]; snprintf(m, sizeof m, "%s", msg);
    if (x + bn_width(bf20_g, m) > BN_W - 12) {                     /* too long: cut it and add ... */
        size_t n = strlen(m); char t3[210];
        while (n > 0) { n--; snprintf(t3, sizeof t3, "%.*s...", (int)n, m); if (x + bn_width(bf20_g, t3) <= BN_W - 12) break; }
        snprintf(m, sizeof m, "%s", t3);
    }
    bn_text(img, bf20_g, bf20_pool, BF20_ASC, x, 53, m, INK, BN_W - 12);
}
static void banner_child(const char *who, const char *msg, const char *hint, int ms) {
    const char *dev = getenv("MIYCHAT_FB"); if (!dev) dev = "/dev/fb0";
    int fd = open(dev, O_RDWR); if (fd < 0) _exit(1);
    struct fb_var_screeninfo v; struct fb_fix_screeninfo fx;
    if (ioctl(fd, FBIOGET_VSCREENINFO, &v) || ioctl(fd, FBIOGET_FSCREENINFO, &fx)) _exit(2);
    int W = 640, H = 480, bpp = v.bits_per_pixel / 8; size_t stride = fx.line_length;
    if (bpp != 4 || (int)v.xres < W || (int)v.yres < H) _exit(3);
    int pages = (int)(v.yres_virtual / v.yres); if (pages < 1) pages = 1; if (pages > 4) pages = 4;
    size_t len = stride * v.yres_virtual;
    unsigned char *fb = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); if (fb == MAP_FAILED) _exit(4);
    /* the card as the viewer sees it, then turned 180 degrees into the panel's layout (the panel is mounted upside down) */
    static unsigned int img[BN_W * BN_H], rot[BN_W * BN_H];
    static unsigned char inmask[BN_W * BN_H]; static int xs[BN_H], xe[BN_H];
    bn_compose(img, inmask, who, msg, hint);
    for (int y = 0; y < BN_H; y++) for (int xx = 0; xx < BN_W; xx++) { rot[(BN_H - 1 - y) * BN_W + (BN_W - 1 - xx)] = img[y * BN_W + xx]; }
    for (int y = 0; y < BN_H; y++) { xs[y] = BN_W; xe[y] = 0; for (int xx = 0; xx < BN_W; xx++) if (inmask[(BN_H - 1 - y) * BN_W + (BN_W - 1 - xx)]) { if (xx < xs[y]) xs[y] = xx; xe[y] = xx + 1; } }
    int row0 = H - BN_Y - BN_H, col0 = W - BN_X - BN_W;
    unsigned char *save[4] = { 0 };
    for (int p = 0; p < pages; p++) save[p] = malloc((size_t)BN_W * 4 * BN_H);
    unsigned char *top[4];
    for (int p = 0; p < pages; p++) top[p] = fb + ((size_t)p * v.yres + row0) * stride + (size_t)col0 * 4;
    for (int p = 0; p < pages; p++) for (int y = 0; y < BN_H; y++) memcpy(save[p] + (size_t)y * BN_W * 4, top[p] + y * stride, (size_t)BN_W * 4);
    if (nice(19)) {}                                                /* only spend CPU the game leaves over */
    signal(SIGTERM, bn_term);                                      /* an interrupted banner must still put the screen back */
    long long end = mono_ms() + ms; int started = 0, redraws = 0;
    while (mono_ms() < end && !g_bn_stop) {
        /* a game draws top to bottom straight into the shown page: the first and last card rows are the ones it touches
         * first and last, so as soon as either is not ours any more, paint the card again - spin (yielding) and repair at once */
        int bad = !started;
        for (int p = 0; p < pages && !bad; p++)
            bad = memcmp(top[p] + xs[0] * 4, rot + xs[0], (size_t)(xe[0] - xs[0]) * 4) != 0 ||
                  memcmp(top[p] + (BN_H - 1) * stride + xs[BN_H - 1] * 4, rot + (BN_H - 1) * BN_W + xs[BN_H - 1], (size_t)(xe[BN_H - 1] - xs[BN_H - 1]) * 4) != 0 ||
                  memcmp(top[p] + (BN_H / 2) * stride + xs[BN_H / 2] * 4, rot + (BN_H / 2) * BN_W + xs[BN_H / 2], (size_t)(xe[BN_H / 2] - xs[BN_H / 2]) * 4) != 0;
        if (bad) {
            for (int p = 0; p < pages; p++)
                for (int y = 0; y < BN_H; y++) memcpy(top[p] + y * stride + xs[y] * 4, rot + y * BN_W + xs[y], (size_t)(xe[y] - xs[y]) * 4);
            if (started) redraws++;
            started = 1;
        }
        sched_yield();
    }
    /* a program that keeps redrawing the screen (a game) repaints what is under the card by itself within a frame; putting back the old
     * copy would only show a stale picture. Only a still screen (a menu) needs the saved pixels back. */
    if (redraws < 3)
    for (int p = 0; p < pages; p++)                                /* put back what was underneath (only where it still shows our card) */
        for (int y = 0; y < BN_H; y++) for (int xx = xs[y]; xx < xe[y]; xx++) {
            unsigned int cur; memcpy(&cur, top[p] + y * stride + xx * 4, 4);
            if (cur == rot[y * BN_W + xx]) memcpy(top[p] + y * stride + xx * 4, save[p] + ((size_t)y * BN_W + xx) * 4, 4);
        }
    _exit(0);
}
static void icon_stop(void);
static void icon_forget(void);
static void banner_show(const Cfg *cfg, const char *from, const char *text, const char *hint, int ms) {
    (void)cfg;
    const char *tl = getenv("MIYCHAT_BANNER_LOG");                  /* tests: record the banner instead of drawing it */
    if (tl) { FILE *f = fopen(tl, "a"); if (f) { fprintf(f, "%s|%s|%s%s%s\n", from, text, hint ? hint : "", strcmp(g_bn_label, "NEW MESSAGE") ? "|" : "", strcmp(g_bn_label, "NEW MESSAGE") ? g_bn_label : ""); fclose(f); } return; }
    if (g_banner > 0) { kill(g_banner, SIGTERM); waitpid(g_banner, NULL, 0); g_banner = 0; }
    icon_stop(); icon_forget();                                       /* the icon helpers would keep repainting over the card: stop them first */
    char w[48], t[200], h[60]; snprintf(w, sizeof w, "%s", from); snprintf(t, sizeof t, "%s", text); snprintf(h, sizeof h, "%s", hint ? hint : "");
    pid_t p = fork(); if (p < 0) return;
    if (p == 0) banner_child(w, t, h, ms);
    g_banner = p;
}
static void banner_reap(void) { if (g_banner > 0 && waitpid(g_banner, NULL, WNOHANG) == g_banner) g_banner = 0; }

/* ---------- from inside a game: press L+R twice after a pop-up to save the game and open that chat ---------- */
#define KEY_BTN_L 18
#define KEY_BTN_R 20
#define KEY_BTN_MENU 1
typedef enum { R_IDLE, R_ARMED } RState;
static long long mono_ms(void);
static Conn *g_conn; static int g_authed;                      /* defined with the IPC code below */
static RState g_rs = R_IDLE;
static int g_evfd = -1, g_kl = 0, g_kr = 0, g_both = 0;
static long long g_chord_at = 0;                                 /* when the first L+R press happened (it must be pressed twice) */
static long long g_rs_deadline = 0;
static char g_reply_to[40]; static int g_warned = 0;           /* hardcore mode: the "progress will be lost" warning was shown */
static Cfg g_rcfg;

static void reply_end(void) {                                   /* leaves the buttons free again */
    if (g_evfd >= 0) close(g_evfd);
    g_evfd = -1; g_kl = g_kr = g_both = 0; g_chord_at = 0; g_warned = 0; g_rs = R_IDLE;
}
static void reply_arm(const Cfg *cfg, const char *from) {
    if (!cfg->reply) return;
    if (g_rs == R_IDLE) {
        const char *dev = getenv("MIYCHAT_EVDEV"); if (!dev) dev = "/dev/input/event0";
        g_evfd = open(dev, O_RDONLY | O_NONBLOCK); if (g_evfd < 0) { logf_("reply: cannot open %s", dev); return; }
        g_kl = g_kr = g_both = 0; g_chord_at = 0;
    }
    g_rcfg = *cfg; snprintf(g_reply_to, sizeof g_reply_to, "%s", from); g_warned = 0;
    g_rs = R_ARMED; g_rs_deadline = mono_ms() + (long long)cfg->reply_window * 1000;
}
/* the running RetroArch's command line, as a shell command that starts the same game again from its saved state */
static int resume_from_proc(const Cfg *cfg) {
    char p[300]; cfg_path(p, sizeof p, "resume.sh");
    FILE *o = fopen(p, "w"); if (!o) return -1;
    DIR *d = opendir("/proc"); struct dirent *e; int found = 0;
    while (d && !found && (e = readdir(d))) {
        if (!isdigit((unsigned char)e->d_name[0])) continue;
        char q[300], comm[32] = ""; snprintf(q, sizeof q, "/proc/%s/comm", e->d_name);
        FILE *f = fopen(q, "r"); if (!f) continue;
        if (fgets(comm, sizeof comm, f)) found = strstr(comm, "retroarch") || !strncmp(comm, "ra32", 4);
        fclose(f); if (!found) continue;
        snprintf(q, sizeof q, "/proc/%s/cwd", e->d_name); char cwd[300]; ssize_t n = readlink(q, cwd, sizeof cwd - 1);
        if (n > 0) { cwd[n] = 0; fprintf(o, "cd '%s'\n", cwd); }
        snprintf(q, sizeof q, "/proc/%s/cmdline", e->d_name); f = fopen(q, "r");
        static char cl[4096]; size_t m = f ? fread(cl, 1, sizeof cl - 1, f) : 0; if (f) fclose(f); cl[m] = 0;
        fputs("exec", o);
        for (size_t i = 0; i < m; i += strlen(cl + i) + 1) {
            fputs(" '", o); for (const char *c = cl + i; *c; c++) { if (*c == '\'') fputs("'\\''", o); else fputc(*c, o); } fputc('\'', o);
        }
        fprintf(o, " -e %d\n", cfg->resume_slot);                 /* load the state saved a moment ago */
    }
    if (d) closedir(d);
    fclose(o); if (!found && !cfg->force_ra) unlink(p);
    return found || cfg->force_ra ? 0 : -1;
}
/* RetroArch saves "<game>.state.auto" when it quits and loads it when it starts, when both are switched on: then no manual save/load is needed
 * (a manual LOAD_STATE would only load some older slot over the right one) */
static int auto_resume_on(const Cfg *cfg) {
    char ln[300]; int sv = 0, ld = 0; FILE *f = fopen(cfg->ra_cfg, "r");
    while (f && fgets(ln, sizeof ln, f)) {
        if (!strncmp(ln, "savestate_auto_save ", 20)) sv = strstr(ln, "\"true\"") != NULL;
        if (!strncmp(ln, "savestate_auto_load ", 20)) ld = strstr(ln, "\"true\"") != NULL;
    }
    if (f) fclose(f); return sv && ld;
}
/* RetroAchievements hardcore mode blocks loading states: the game cannot be resumed where it was left */
static int hardcore_on(const Cfg *cfg) {
    /* RetroArch's log says what is true for the game that is loaded: "Load started, hardcore active", "Identified game" (it has achievements) */
    char lp[300] = "", ln[500]; FILE *f = fopen(cfg->ra_cfg, "r");
    while (f && fgets(ln, sizeof ln, f)) if (!strncmp(ln, "log_dir", 7)) { char *q = strchr(ln, '"'); if (q) { snprintf(lp, sizeof lp, "%s", q + 1); lp[strcspn(lp, "\"\r\n")] = 0; } }
    if (f) fclose(f);
    if (lp[0]) {
        strncat(lp, "/retroarch.log", sizeof lp - strlen(lp) - 1);
        FILE *g = fopen(lp, "r");
        if (g) {
            int hc = 0, ident = 0, seen = 0;
            while (fgets(ln, sizeof ln, g)) {
                if (!strstr(ln, "RCHEEVOS")) continue;
                if (strstr(ln, "Load started")) { seen = 1; hc = strstr(ln, "hardcore active") != NULL; ident = 0; }
                else if (strstr(ln, "Identified game:")) ident = 1;
                else if (strstr(ln, "ardcore") && !strstr(ln, "Load started")) {         /* switched on or off while playing */
                    if (strstr(ln, "isabled") || strstr(ln, "paused") || strstr(ln, "off")) hc = 0; else if (strstr(ln, "nabled") || strstr(ln, "resumed")) hc = 1;
                }
            }
            fclose(g);
            if (seen) return hc && ident;
        }
    }
    char l2[300]; int ach = 0, hard = 0; f = fopen(cfg->ra_cfg, "r");
    while (f && fgets(l2, sizeof l2, f)) {
        if (!strncmp(l2, "cheevos_enable ", 15)) ach = strstr(l2, "\"true\"") != NULL;
        if (!strncmp(l2, "cheevos_hardcore_mode_enable ", 29)) hard = strstr(l2, "\"true\"") != NULL;
    }
    if (f) fclose(f); return ach && hard;
}
/* Did RetroArch really write a save state just now? (Not in RetroAchievements hardcore mode: states are blocked there.)
 * Looks for a *.state* file newer than `since` in RetroArch's savestate_directory (two levels). Unknown directory = assume yes. */
static int fresh_state_exists(const Cfg *cfg, time_t since) {
    char dir[300] = "", ln[400]; FILE *f = fopen(cfg->ra_cfg, "r");
    while (f && fgets(ln, sizeof ln, f)) if (!strncmp(ln, "savestate_directory", 19)) { char *q = strchr(ln, '"'); if (q) { snprintf(dir, sizeof dir, "%s", q + 1); dir[strcspn(dir, "\"\r\n")] = 0; } }
    if (f) fclose(f);
    if (!dir[0]) return 1;
    DIR *d = opendir(dir); if (!d) return 1;
    struct dirent *e; int found = 0;
    while (!found && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[600]; snprintf(p, sizeof p, "%s/%.250s", dir, e->d_name); struct stat st; if (stat(p, &st)) continue;
        if (S_ISDIR(st.st_mode)) {
            DIR *d2 = opendir(p); struct dirent *e2;
            while (d2 && !found && (e2 = readdir(d2))) { char p2[900]; snprintf(p2, sizeof p2, "%s/%.250s", p, e2->d_name); struct stat s2; if (strstr(e2->d_name, ".state") && !stat(p2, &s2) && s2.st_mtime >= since) found = 1; }
            if (d2) closedir(d2);
        } else if (strstr(e->d_name, ".state") && st.st_mtime >= since) found = 1;
    }
    closedir(d); return found;
}
/* OnionOS keeps the command that started the current game in cmd_to_run.sh: that is the best way to start it again */
static int resume_script(const Cfg *cfg) {
    char p[300], dir[120], buf[1500]; cfg_path(p, sizeof p, "resume.sh");
    FILE *f = fopen(cfg->app_cmd_file, "r"); size_t n = f ? fread(buf, 1, sizeof buf - 1, f) : 0; if (f) fclose(f); buf[n] = 0;
    if (n > 3 && strlen(cfg->app_cmd_file) < sizeof dir) {
        snprintf(dir, sizeof dir, "%s", cfg->app_cmd_file); char *sl = strrchr(dir, '/'); if (sl) *sl = 0;
        FILE *o = fopen(p, "w"); if (!o) return -1;
        fprintf(o, "cd '%s'\n%s\n", dir, buf); fclose(o); return 0;
    }
    return resume_from_proc(cfg);
}
/* L+R twice: save the game, close it, open Miychat in this chat; leaving the app starts the game again (launch.sh) */
static void reply_jump(void) {
    int hc = hardcore_on(&g_rcfg);
    if (hc && !g_warned) {                                        /* first time: warn, the game cannot come back where it was */
        g_warned = 1; g_rs_deadline = mono_ms() + (long long)g_rcfg.reply_window * 1000;
        banner_show(&g_rcfg, "Hardcore mode", "The game restarts from power on - progress is lost", "L+R twice again to leave the game", 8000);
        return;
    }
    char p[300]; cfg_path(p, sizeof p, "open_chat");
    FILE *f = fopen(p, "w"); if (f) { fputs(g_reply_to, f); fclose(f); }
    if (resume_script(&g_rcfg) < 0) { unlink(p); reply_end(); popup_retroarch(&g_rcfg, "Cannot reopen the game - not switching"); return; }
    logf_("reply: jumping to the chat with %s", g_reply_to);
    popup_retroarch(&g_rcfg, "Saving - opening chat...");
    time_t t0 = time(NULL) - 1;
    int au = auto_resume_on(&g_rcfg);
    if (!hc && !au) { ra_send(&g_rcfg, "SAVE_STATE"); for (int i = 0; i < 20; i++) { usleep(100000); if (fresh_state_exists(&g_rcfg, t0)) break; } }   /* normally done in well under a second */
    if (!hc && !au && !fresh_state_exists(&g_rcfg, t0)) {                       /* hardcore mode (or no room): closing the game now would lose where you are */
        logf_("reply: no save state was written, staying in the game");
        unlink(p); char rp[300]; cfg_path(rp, sizeof rp, "resume.sh"); unlink(rp);
        popup_retroarch(&g_rcfg, "Cannot save here (hardcore mode?) - not switching");
        reply_end(); return;
    }
    /* OnionOS "quick switch": whatever is in cmd_to_run.sh when the game ends is started next, if /tmp/quick_switch exists.
     * Replace the file atomically (the running game's script is still being read from the old one). */
    char nw[160]; snprintf(nw, sizeof nw, "%s.new", g_rcfg.app_cmd_file);
    FILE *c = fopen(nw, "w");
    if (c) { fprintf(c, "%s\n", g_rcfg.app_cmd); fclose(c); chmod(nw, 0755); if (rename(nw, g_rcfg.app_cmd_file)) logf_("reply: cannot replace %s", g_rcfg.app_cmd_file); }
    FILE *q = fopen(g_rcfg.quick_flag, "w"); if (q) fclose(q);
    ra_send(&g_rcfg, "QUIT");
    reply_end();
}
static void reply_events(void) {
    struct input_event ev[16]; ssize_t n;
    while (g_evfd >= 0 && (n = read(g_evfd, ev, sizeof ev)) > 0) {
        for (size_t k = 0; g_evfd >= 0 && k < (size_t)n / sizeof ev[0]; k++) {
            if (ev[k].type != EV_KEY) continue;
            int code = ev[k].code, down = ev[k].value == 1, up = ev[k].value == 0;
            if (code == KEY_BTN_L) g_kl = down ? 1 : up ? 0 : g_kl;
            if (code == KEY_BTN_R) g_kr = down ? 1 : up ? 0 : g_kr;
            int both = g_kl && g_kr;
            if (both && !g_both) {                                       /* a fresh L+R press */
                long long now = mono_ms();
                if (g_chord_at && now - g_chord_at <= 1500) { g_chord_at = 0; g_both = both; reply_jump(); continue; }
                g_chord_at = now;
            }
            g_both = both;
        }
    }
    if (n == 0 && g_evfd >= 0) reply_end();                       /* device closed under us */
}
static void reply_tick(void) {
    banner_reap();
    if (g_rs == R_ARMED && mono_ms() > g_rs_deadline) reply_end();
}

/* apps_n() is defined with the IPC code below */
static int apps_n(void);
static void notify_as(const Cfg *cfg, const char *label, const char *from, const char *text);
static char g_bn_title[80];                                  /* a group message: the pop-up says "alice in Crew" while a reply goes to the group ("#<gid>") */
static void notify(const Cfg *cfg, const char *from, const char *text) { notify_as(cfg, "NEW MESSAGE", from, text); }
static void notify_as(const Cfg *cfg, const char *label, const char *from, const char *text) {
    if (apps_n() > 0) return;                                  /* the app is open: no pop-up or buzz */
    if (cfg->dnd || in_quiet_hours(cfg)) return;
    if (!strcmp(label, "NEW MESSAGE")) chime(cfg, "message");        /* first of all: starting the player is the slow part, so nothing may delay it */
    if (cfg->popups) {                                         /* the same banner on every screen, RetroArch included */
        int ra = retroarch_running(cfg);
        char w[48], t[160]; ra_text(w, sizeof w, g_bn_title[0] ? g_bn_title : from, ""); w[strcspn(w, ":")] = 0; ra_text(t, sizeof t, "", text);
        g_bn_label = label;
        banner_show(cfg, w, t[0] == ':' ? t + (t[1] == ' ' ? 2 : 1) : t, ra && cfg->reply ? (strcmp(label, "NEW MESSAGE") ? "L+R twice to open" : "L+R twice to reply") : "", 5000);
        g_bn_label = "NEW MESSAGE";
        if (ra) reply_arm(cfg, from);
    }
    if (cfg->vibe) vibrate(cfg);
}

/* ---------- inbox ---------- */
static long long inbox_last_id(void) {
    char p[300], line[1024]; long long last = 0; cfg_path(p, sizeof p, "inbox.jsonl");
    FILE *f = fopen(p, "r"); if (!f) return 0;
    while (fgets(line, sizeof line, f)) { long long id; if (jint(line, "id", &id) && id > last) last = id; }
    fclose(f); return last;
}

/* Every inbox line has a local number "n" (older lines: their id). The "seen" mark and the unread count use n, so direct messages (ids from one counter) and group messages
 * (ids from another, written without "id") can share the file. "id" is only for telling direct messages apart. */
static long long inbox_last_n(void) {
    char p[300], line[1024]; long long last = 0; cfg_path(p, sizeof p, "inbox.jsonl");
    FILE *f = fopen(p, "r"); if (!f) return 0;
    while (fgets(line, sizeof line, f)) { long long n; if (!jint(line, "n", &n) && !jint(line, "id", &n)) continue; if (n > last) last = n; }
    fclose(f); return last;
}
static void inbox_append(long long id, const char *from, const char *text, long long ts) {
    long long n = inbox_last_n() + 1;
    char p[300]; cfg_path(p, sizeof p, "inbox.jsonl"); mkdir(g_dir, 0700);
    FILE *f = fopen(p, "a"); if (!f) return;
    if (id > 0) fprintf(f, "{\"id\":%lld,\"n\":%lld,\"from\":", id, n); else fprintf(f, "{\"n\":%lld,\"from\":", n);          /* id 0: a group message (the sender is the group, "#<gid>") */
    jescape(f, from); fputs(",\"text\":", f); jescape(f, text);
    fprintf(f, ",\"ts\":%lld}\n", ts); fflush(f); fsync(fileno(f)); fclose(f);
}

/* ---------- local IPC for the Miychat app (unix socket, one JSON object per line) ---------- */
#define MAX_APPS 2
typedef struct { int fd; int len; char buf[8192]; } App;
static App g_apps[MAX_APPS];
static int g_listen = -1;
static char g_sock[200] = "/tmp/msgd.sock";
static char g_state[16] = "offline", g_user[64] = "";
static Conn *g_conn = NULL;          /* the live server session, if any */
static int g_authed = 0, g_end_session = 0, g_logout = 0, g_creds_changed = 0;

static long long boot_ms(void) { struct timespec t; if (clock_gettime(CLOCK_BOOTTIME, &t)) return 0; return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000; }   /* keeps counting while the device sleeps */
static long long mono_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
static int apps_n(void) { int n = 0; for (int i = 0; i < MAX_APPS; i++) if (g_apps[i].fd >= 0) n++; return n; }
static void inbox_mark_seen(void);
static void app_close(App *a) { if (a->fd >= 0) { close(a->fd); inbox_mark_seen(); } a->fd = -1; a->len = 0; }

static void app_send(App *a, const char *line) {
    if (a->fd < 0) return;
    size_t n = strlen(line); char *b = malloc(n + 1); if (!b) return;
    memcpy(b, line, n); b[n] = '\n';
    ssize_t r = send(a->fd, b, n + 1, MSG_DONTWAIT | MSG_NOSIGNAL); free(b);
    if (r != (ssize_t)(n + 1)) app_close(a);                      /* dead or too slow: drop it */
}
static void apps_broadcast(const char *line) { for (int i = 0; i < MAX_APPS; i++) app_send(&g_apps[i], line); }

static void status_line(char *out, size_t cap) {
    char eu[160]; jesc_buf(eu, sizeof eu, g_user);
    snprintf(out, cap, "{\"t\":\"status\",\"state\":\"%s\",\"user\":\"%s\"}", g_state, eu);
}
static void set_state(const char *s) {
    if (!strcmp(g_state, s)) return;
    snprintf(g_state, sizeof g_state, "%s", s);
    char l[300]; status_line(l, sizeof l); apps_broadcast(l);
}

#include "xfer.h"
#include "gen1.h"
#include "gen12.h"
#include "play.h"
#include "trade.h"
#include "bank.h"
#include "safe.h"

static int ipc_open(void) {
    const char *e = getenv("MIYCHAT_SOCK"); if (e) snprintf(g_sock, sizeof g_sock, "%s", e);
    for (int i = 0; i < MAX_APPS; i++) g_apps[i].fd = -1;
    struct sockaddr_un a; memset(&a, 0, sizeof a); a.sun_family = AF_UNIX;
    if (strlen(g_sock) >= sizeof a.sun_path) { logf_("socket path too long (max %d): %s", (int)sizeof a.sun_path - 1, g_sock); return -2; }     /* never cut it short: that would bind somewhere else */
    snprintf(a.sun_path, sizeof a.sun_path, "%s", g_sock);
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s >= 0) { int r = connect(s, (struct sockaddr *)&a, sizeof a); close(s); if (r == 0) return -1; }   /* another msgd is alive */
    unlink(g_sock);
    g_listen = socket(AF_UNIX, SOCK_STREAM, 0);
    if (g_listen < 0 || bind(g_listen, (struct sockaddr *)&a, sizeof a) < 0 || listen(g_listen, 4) < 0) { logf_("cannot open %s", g_sock); return -2; }
    chmod(g_sock, 0600);       /* only the user the helper runs as (the app runs as the same user) */ fcntl(g_listen, F_SETFL, O_NONBLOCK);
    return 0;
}

static void request_roster(void) { if (g_conn && g_authed) ws_send(g_conn, 1, "{\"t\":\"roster\"}", 14); }

static void inbox_mark_seen(void); static void icon_stop(void);
static void ipc_accept(void) {
    int fd = accept(g_listen, NULL, NULL); if (fd < 0) return;
    fcntl(fd, F_SETFL, O_NONBLOCK);
    for (int i = 0; i < MAX_APPS; i++) if (g_apps[i].fd < 0) {
        g_apps[i].fd = fd; g_apps[i].len = 0;
        char l[300]; status_line(l, sizeof l); app_send(&g_apps[i], l);
        xfer_app_attached(&g_apps[i]);
        play_app_attached(&g_apps[i]); trade_app_attached(&g_apps[i]);
        inbox_mark_seen(); icon_stop();
        request_roster();                                           /* fresh friends/presence for the new app */
        return;
    }
    close(fd);
}

static int auth_exchange(const char *kind, const char *user, const char *pass, const char *email, char *tok, size_t toksz, char *err, size_t errsz) {
    Cfg cfg; cfg_load(&cfg); Conn c;
    snprintf(err, errsz, "{\"t\":\"error\",\"code\":\"unreachable\",\"msg\":\"could not reach server\"}");
    g_why[0] = 0;
    if (conn_open(&c, &cfg) < 0 || ws_handshake(&c, &cfg) < 0) {
        if (c.fd >= 0) conn_close(&c);
        char ew[220]; jesc_buf(ew, sizeof ew, g_why[0] ? g_why : "could not reach server");
        snprintf(err, errsz, "{\"t\":\"error\",\"code\":\"unreachable\",\"msg\":\"%s\"}", ew); return 1;
    }
    char eu[160], ep[300], out[600]; jesc_buf(eu, sizeof eu, user); jesc_buf(ep, sizeof ep, pass);
    snprintf(out, sizeof out, "{\"t\":\"%s\",\"user\":\"%s\",\"pass\":\"%s\"", kind, eu, ep);
    if (email && email[0]) { char ee[200]; jesc_buf(ee, sizeof ee, email); size_t n = strlen(out); snprintf(out + n, sizeof out - n, ",\"email\":\"%s\"", ee); }
    { size_t n = strlen(out); snprintf(out + n, sizeof out - n, "}"); }
    ws_send(&c, 1, out, strlen(out));
    int op; char *pl = NULL; size_t pn; int rc = 1;
    if (ws_recv(&c, 15000, &op, &pl, &pn) == 1) {
        char t[24] = "", code[32] = "", msg[100] = "", ec[80], em[220];
        jstr(pl, "t", t, sizeof t);
        if (!strcmp(t, "auth_ok") && jstr(pl, "token", tok, toksz)) rc = 0;
        else {
            jstr(pl, "code", code, sizeof code); jstr(pl, "msg", msg, sizeof msg);
            jesc_buf(ec, sizeof ec, code); jesc_buf(em, sizeof em, msg);
            snprintf(err, errsz, "{\"t\":\"error\",\"code\":\"%s\",\"msg\":\"%s\"}", ec, em);
        }
        free(pl);
    } else snprintf(err, errsz, "{\"t\":\"error\",\"code\":\"no_reply\",\"msg\":\"no reply from server\"}");
    conn_close(&c); return rc;
}

/* one-shot, not-logged-in exchange (password recovery): send the app's line, hand the server's answer back unchanged */
static void anon_exchange(App *a, const char *line) {
    Cfg cfg; cfg_load(&cfg); Conn c;
    char fail[300]; g_why[0] = 0;
    if (conn_open(&c, &cfg) < 0 || ws_handshake(&c, &cfg) < 0) {
        if (c.fd >= 0) conn_close(&c);
        char ew[220]; jesc_buf(ew, sizeof ew, g_why[0] ? g_why : "could not reach server");
        snprintf(fail, sizeof fail, "{\"t\":\"error\",\"code\":\"unreachable\",\"msg\":\"%s\"}", ew); app_send(a, fail); return;
    }
    ws_send(&c, 1, line, strlen(line));
    int op; char *pl = NULL; size_t pn;
    if (ws_recv(&c, 20000, &op, &pl, &pn) == 1 && pl && pl[0] == '{' && pn < 600) app_send(a, pl);
    else app_send(a, "{\"t\":\"error\",\"code\":\"no_reply\",\"msg\":\"no reply from server\"}");
    free(pl); conn_close(&c);
}

static const char *const FORWARD[] = { "set_email", "confirm_email", "set_profile", "send", "history", "friend_req", "friend_ok", "friend_rm", "block", "read", "presence_set", "roster", "set_ra", "ra_get", "ra_badge", "game_icon", "group_create", "group_add", "group_leave", "group_kick", "group_rename", "group_send", "group_history", "group_read", "chat_mute", NULL };

static void handle_app_line(App *a, char *line) {
    if (line[0] != '{') return;
    char t[24] = ""; jstr(line, "t", t, sizeof t);
    if (!strncmp(t, "file_", 5)) { on_app(a, line); return; }
    if (!strncmp(t, "play_", 5)) { play_app(a, line); return; }
    if (!strncmp(t, "trade_", 6)) { trade_app(a, line); return; }
    if (!strncmp(t, "bank_", 5)) { bank_app(a, line); return; }
    if (!strcmp(t, "quit")) { logf_("quit requested by the app"); g_stop = 1; return; }
    if (!strcmp(t, "status")) { char l[300]; status_line(l, sizeof l); app_send(a, l); request_roster(); return; }
    if (!strcmp(t, "reset_request") || !strcmp(t, "reset_confirm")) { anon_exchange(a, line); return; }
    if (!strcmp(t, "login") || !strcmp(t, "signup")) {
        if (g_conn) { app_send(a, "{\"t\":\"error\",\"code\":\"already_logged_in\",\"msg\":\"log out first\"}"); return; }
        char user[64] = "", pass[100] = "", email[160] = "", tok[128] = "", err[400];
        jstr(line, "user", user, sizeof user); jstr(line, "pass", pass, sizeof pass); jstr(line, "email", email, sizeof email);
        if (auth_exchange(t, user, pass, email, tok, sizeof tok, err, sizeof err) == 0) {
            cfg_set("user", user); cfg_set("token", tok); cfg_set("receive", "1");
            snprintf(g_user, sizeof g_user, "%s", user); g_creds_changed = 1;
            char ok[200], eu[160]; jesc_buf(eu, sizeof eu, user);
            snprintf(ok, sizeof ok, "{\"t\":\"auth_ok\",\"user\":\"%s\"}", eu); app_send(a, ok);
            logf_("login saved for %s (via app)", user);
        } else app_send(a, err);
        memset(pass, 0, sizeof pass);
        return;
    }
    if (!strcmp(t, "logout")) {
        if (g_conn) ws_send(g_conn, 1, "{\"t\":\"logout\"}", 14);
        cfg_set("token", ""); cfg_set("user", ""); g_user[0] = 0; g_logout = 1; g_end_session = 1; g_creds_changed = 1;
        logf_("logged out by the app"); return;
    }
    for (int i = 0; FORWARD[i]; i++) if (!strcmp(t, FORWARD[i])) {
        if (!g_conn || !g_authed) { app_send(a, "{\"t\":\"error\",\"code\":\"offline\",\"msg\":\"not connected\"}"); return; }
        ws_send(g_conn, 1, line, strlen(line)); return;
    }
    app_send(a, "{\"t\":\"error\",\"code\":\"unknown_command\",\"msg\":\"unknown command\"}");
}

static void app_read(App *a) {
    int r = recv(a->fd, a->buf + a->len, sizeof a->buf - 1 - a->len, 0);
    if (r == 0 || (r < 0 && errno != EAGAIN && errno != EINTR)) { app_close(a); return; }
    if (r < 0) return;
    a->len += r;
    char *nl;
    while (a->fd >= 0 && (nl = memchr(a->buf, '\n', a->len))) {
        *nl = 0; handle_app_line(a, a->buf);
        if (a->fd < 0) return;
        int used = (int)(nl - a->buf) + 1; memmove(a->buf, a->buf + used, a->len - used); a->len -= used;
    }
    if (a->len >= (int)sizeof a->buf - 1) app_close(a);               /* overlong line */
}

/* wait up to ms for the server socket (wsfd, may be -1) or any app activity */
/* ---------- unread icon: a small envelope with a count next to the battery while the OnionOS menu shows ---------- */
#define IC_W 60
#define IC_H 34
static pid_t g_icon = 0; static int g_icon_n = 0, g_icon_mui = 0; static long long g_icon_at = 0;
static int main_ui_pid(void) {                                   /* pid of the OnionOS menu (MainUI), 0 if it is not running (a game or an app is) */
    DIR *d = opendir("/proc"); if (!d) return 0; struct dirent *e; int found = 0;
    while (!found && (e = readdir(d))) {
        if (!isdigit((unsigned char)e->d_name[0])) continue;
        char p[64], comm[32] = ""; snprintf(p, sizeof p, "/proc/%s/comm", e->d_name);
        FILE *f = fopen(p, "r"); if (!f) continue;
        if (fgets(comm, sizeof comm, f) && !strncmp(comm, "MainUI", 6)) found = atoi(e->d_name);
        fclose(f);
    }
    closedir(d); return found;
}
static void inbox_seen_path(char *o, size_t n) { cfg_path(o, n, "seen"); }
static void inbox_mark_seen(void) {                              /* the app was opened: everything so far counts as seen */
    char p[300]; inbox_seen_path(p, sizeof p); FILE *f = fopen(p, "w"); if (f) { fprintf(f, "%lld\n", inbox_last_n()); fclose(f); }
}
static int inbox_unread(void) {
    char p[300], line[1024]; long long seen = 0; inbox_seen_path(p, sizeof p);
    FILE *f = fopen(p, "r"); if (f) { if (fscanf(f, "%lld", &seen) != 1) seen = 0; fclose(f); } else { inbox_mark_seen(); return 0; }       /* first run: whatever is already there counts as seen */
    cfg_path(p, sizeof p, "inbox.jsonl"); int n = 0; f = fopen(p, "r"); if (!f) return 0;
    while (fgets(line, sizeof line, f)) { long long id; if ((jint(line, "n", &id) || jint(line, "id", &id)) && id > seen) n++; }
    fclose(f); return n;
}
static void icon_child(int count, int mui, int vx, int vy) {
    const char *dev = getenv("MIYCHAT_FB"); if (!dev) dev = "/dev/fb0";
    int fd = open(dev, O_RDWR); if (fd < 0) _exit(1);
    struct fb_var_screeninfo v; struct fb_fix_screeninfo fx;
    if (ioctl(fd, FBIOGET_VSCREENINFO, &v) || ioctl(fd, FBIOGET_FSCREENINFO, &fx)) _exit(2);
    int W = 640, H = 480, bpp = v.bits_per_pixel / 8; size_t stride = fx.line_length;
    if (bpp != 4 || (int)v.xres < W || (int)v.yres < H) _exit(3);
    int pages = (int)(v.yres_virtual / v.yres); if (pages < 1) pages = 1; if (pages > 4) pages = 4;
    unsigned char *fb = mmap(NULL, stride * v.yres_virtual, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); if (fb == MAP_FAILED) _exit(4);
    static const char *const ENV[11] = { "################", "#wwwwwwwwwwwwww#", "#ww#wwwwwwww#ww#", "#www#wwwwww#www#", "#wwww#wwww#wwww#", "#wwwww#ww#wwwww#", "#wwwwww##wwwwww#",
        "#wwwwwwwwwwwwww#", "#wwwwwwwwwwwwww#", "#wwwwwwwwwwwwww#", "################" };
    static unsigned int img[IC_W * IC_H], rot[IC_W * IC_H]; static unsigned char op[IC_W * IC_H]; static int xs[IC_H], xe[IC_H];
    const unsigned int INK = 0xFF1E1E1E, CREAM = 0xFFF4F4FA & 0, ORANGE = 0xFFFF9628; (void)CREAM;
    const unsigned int PAPER = 0xFFFAF4E4;                          /* cream paper colour */
    for (int j = 0; j < 11; j++) for (int i = 0; i < 16; i++) for (int dy = 0; dy < 2; dy++) for (int dx = 0; dx < 2; dx++) {
        int x = i * 2 + dx, y = 10 + j * 2 + dy; img[y * IC_W + x] = ENV[j][i] == '#' ? INK : PAPER; op[y * IC_W + x] = 1;
    }
    char t[8]; snprintf(t, sizeof t, "%s", count > 9 ? "9+" : "0"); if (count <= 9) snprintf(t, sizeof t, "%d", count);
    int tw = bn_width(bf12_g, t), bw = tw + 12, bx0 = 24, bx1 = bx0 + bw, by0 = 0, by1 = 19; if (bx1 >= IC_W) bx1 = IC_W - 1;
    for (int y = by0; y <= by1; y++) for (int x = bx0; x <= bx1; x++) {
        int rx = x - bx0, ry = y - by0, w = bx1 - bx0 + 1, h = by1 - by0 + 1, r = 6;
        int cx = rx < r ? r - rx - 1 : rx >= w - r ? rx - (w - r) : -1, cy = ry < r ? r - ry - 1 : ry >= h - r ? ry - (h - r) : -1;
        if (cx >= 0 && cy >= 0 && cx * cx + cy * cy > r * r) continue;
        int edge = rx < 2 || ry < 2 || rx >= w - 2 || ry >= h - 2;
        img[y * IC_W + x] = edge ? INK : ORANGE; op[y * IC_W + x] = 1;
    }
    bn_text_ex(img, IC_W, IC_H, bf12_g, bf12_pool, BF12_ASC, bx0 + 6, 14, t, INK, IC_W);
    for (int y = 0; y < IC_H; y++) for (int x = 0; x < IC_W; x++) { int o = (IC_H - 1 - y) * IC_W + (IC_W - 1 - x); rot[o] = img[y * IC_W + x]; }
    static unsigned char ropq[IC_W * IC_H];
    for (int y = 0; y < IC_H; y++) for (int x = 0; x < IC_W; x++) ropq[(IC_H - 1 - y) * IC_W + (IC_W - 1 - x)] = op[y * IC_W + x];
    for (int y = 0; y < IC_H; y++) { xs[y] = IC_W; xe[y] = 0; for (int x = 0; x < IC_W; x++) if (ropq[y * IC_W + x]) { if (x < xs[y]) xs[y] = x; xe[y] = x + 1; } }
    int row0 = H - vy - IC_H, col0 = W - vx - IC_W;
    unsigned char *save[4] = { 0 }, *top[4];
    for (int p = 0; p < pages; p++) { save[p] = malloc((size_t)IC_W * 4 * IC_H); top[p] = fb + ((size_t)p * v.yres + row0) * stride + (size_t)col0 * 4; }
    for (int p = 0; p < pages; p++) for (int y = 0; y < IC_H; y++) memcpy(save[p] + (size_t)y * IC_W * 4, top[p] + y * stride, (size_t)IC_W * 4);
    signal(SIGTERM, bn_term);
    int rows[3] = { 0, IC_H / 2, IC_H - 1 }; unsigned spins = 0; long long last_fix = mono_ms();
    /* two helpers keep the icon on screen: one wakes at every vsync with a higher priority than the menu (puts it back before a new frame is shown),
     * one spins at the lowest priority (puts it back as soon as the menu stops drawing, e.g. while it waits for the flip) */
    setpgid(0, 0);
    /* One low-priority repaint loop, nothing else: a second helper waiting for every frame (FBIO_WAITFORVSYNC) slowed the menu on the Miyoos
     * that support it, and could hang in the kernel and survive a restart. That helper no longer exists. */
    setpgid(0, 0);
    if (nice(19)) {}
    while (!g_bn_stop) {
        int did = 0;
        for (int rep = 0; rep < 2; rep++) {                          /* check, repair, and once more right away (the menu may still be drawing) */
            int bad = 0;
            for (int p = 0; p < pages && !bad; p++) for (int k = 0; k < 3 && !bad; k++) {
                int y = rows[k]; if (xe[y] <= xs[y]) continue;
                bad = memcmp(top[p] + y * stride + xs[y] * 4, rot + y * IC_W + xs[y], (size_t)(xe[y] - xs[y]) * 4) != 0;
            }
            if (!bad) break;
            did = 1;
            for (int p = 0; p < pages; p++) for (int y = 0; y < IC_H; y++) if (xe[y] > xs[y]) memcpy(top[p] + y * stride + xs[y] * 4, rot + y * IC_W + xs[y], (size_t)(xe[y] - xs[y]) * 4);
        }
        if ((++spins & 63) == 0 && mui > 0 && kill(mui, 0)) break;  /* the menu is gone (a game starts): stop drawing at once */
        if (did) last_fix = mono_ms();
        /* never a hot loop: re-reading the screen memory flat out slows the menu. Active: ~3000 checks/s (a frame is 16 ms); quiet: rest longer. */
        if (mono_ms() - last_fix > 250) usleep(2000); else usleep(300);
    }
    for (int p = 0; p < pages; p++)                                  /* put back what was underneath (only where it still shows our icon) */
        for (int y = 0; y < IC_H; y++) for (int x = xs[y]; x < xe[y]; x++) {
            unsigned int cur; memcpy(&cur, top[p] + y * stride + x * 4, 4);
            if (cur == rot[y * IC_W + x] && ropq[y * IC_W + x]) memcpy(top[p] + y * stride + x * 4, save[p] + ((size_t)y * IC_W + x) * 4, 4);
        }
    _exit(0);
}
static void icon_forget(void) { g_icon_n = 0; }
static void icon_stop(void) { if (g_icon > 0) { kill(-g_icon, SIGTERM); waitpid(g_icon, NULL, 0); g_icon = 0; } }
static void presence_flush(int force);
static void icon_tick(void) {                                    /* about every 1.5 s: show, update or remove the icon */
    presence_flush(0);
    long long now = mono_ms(); if (now < g_icon_at) return; g_icon_at = now + 500;
    if (g_icon > 0 && waitpid(g_icon, NULL, WNOHANG) == g_icon) g_icon = 0;
    Cfg c; cfg_load(&c); int n = 0, mui = 0;
    if (apps_n() > 0) inbox_mark_seen();                              /* the app is open: whatever arrives now is seen */
    if (c.icon && apps_n() == 0 && g_banner == 0) { n = inbox_unread(); if (n > 0) { mui = main_ui_pid(); if (!mui && !c.force_ra) n = 0; if (retroarch_running(&c) && !c.force_ra) n = 0; } }
    if (n <= 0) { icon_stop(); g_icon_n = 0; return; }
    if (g_icon > 0 && g_icon_n == n && g_icon_mui == mui) return;
    const char *tl = getenv("MIYCHAT_BANNER_LOG");                  /* tests: record instead of drawing */
    icon_stop(); g_icon_n = n; g_icon_mui = mui;
    if (tl) { FILE *f = fopen(tl, "a"); if (f) { fprintf(f, "ICON|%d\n", n); fclose(f); } return; }
    pid_t p = fork(); if (p < 0) return;
    if (p == 0) icon_child(n, mui, c.icon_x, c.icon_y);
    setpgid(p, p); g_icon = p;
}

static void ipc_poll(int ms, int wsfd, int *ws_ready) {
    struct pollfd p[3 + MAX_APPS]; int map[3 + MAX_APPS], n = 0;
    if (g_rs != R_IDLE && ms > 100) ms = 100;
    if ((xfer_busy() || play_busy()) && ms > 200) ms = 200;
    if (xfer_busy() && ms > 10) ms = 10;                            /* keep file transfers moving */                       /* stay responsive while a reply is possible */
    if (g_evfd >= 0) { p[n].fd = g_evfd; p[n].events = POLLIN; p[n].revents = 0; map[n++] = -3; }
    if (wsfd >= 0) { p[n].fd = wsfd; p[n].events = POLLIN; p[n].revents = 0; map[n++] = -2; }
    if (g_listen >= 0) { p[n].fd = g_listen; p[n].events = POLLIN; p[n].revents = 0; map[n++] = -1; }
    for (int i = 0; i < MAX_APPS; i++) if (g_apps[i].fd >= 0) { p[n].fd = g_apps[i].fd; p[n].events = POLLIN; p[n].revents = 0; map[n++] = i; }
    if (ws_ready) *ws_ready = 0;
    if (n == 0) { usleep(ms * 1000); xfer_tick(); play_tick(); trade_tick(); bank_tick(); safe_tick(); icon_tick(); return; }
    if (poll(p, n, ms) <= 0) { reply_tick(); xfer_tick(); play_tick(); trade_tick(); bank_tick(); safe_tick(); icon_tick(); return; }
    for (int k = 0; k < n; k++) {
        if (!p[k].revents) continue;
        if (map[k] == -3) reply_events();
        else if (map[k] == -2) { if (ws_ready) *ws_ready = 1; }
        else if (map[k] == -1) ipc_accept();
        else app_read(&g_apps[map[k]]);
    }
    reply_tick();
    xfer_tick();
    play_tick();
    trade_tick(); bank_tick(); safe_tick();
    icon_tick();
}

/* serve the app for up to ms (no server session); returns 1 early if the login changed */
static int ipc_idle(int ms) {
    long long end = mono_ms() + ms; g_creds_changed = 0;
    while (!g_stop && !g_creds_changed) {
        long long left = end - mono_ms(); if (left <= 0) break;
        ipc_poll(left > 500 ? (int)500 : (int)left, -1, NULL);
    }
    return g_creds_changed;
}

/* ---------- session ---------- */
typedef enum { S_RETRY, S_BADAUTH, S_BANNED, S_LOGOUT } SessEnd;


/* ---------- what friends see: the game that is running ---------- */
/* GET_STATUS answers "GET_STATUS PLAYING nes,Blades of Steel (USA),crc32=2e7b26cc" (or PAUSED); anything else = no game */
static int ra_game(const Cfg *cfg, char *game, size_t gn, char *sys, size_t sn) {
    game[0] = sys[0] = 0;
    int s = socket(AF_INET, SOCK_DGRAM, 0); if (s < 0) return 0;
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(cfg->ra_port) };
    inet_pton(AF_INET, cfg->ra_host, &a.sin_addr);
    struct timeval tv = { 0, 400000 }; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    sendto(s, "GET_STATUS", 10, 0, (struct sockaddr *)&a, sizeof a);
    char b[400]; int n = recv(s, b, sizeof b - 1, 0); close(s);
    if (n <= 0) return 0;
    b[n] = 0;
    char *p = b + 10; while (*p == ' ') p++;
    if (!strncmp(p, "PLAYING ", 8)) p += 8; else if (!strncmp(p, "PAUSED ", 7)) p += 7; else return 0;
    char *c1 = strchr(p, ','); if (!c1) return 0;
    *c1 = 0; char *name = c1 + 1, *crc = strstr(name, ",crc32="); if (crc) *crc = 0;
    name[strcspn(name, "\r\n")] = 0;
    static const struct { const char *id, *show; } M[] = { { "nes", "NES" }, { "fds", "FDS" }, { "snes", "SNES" }, { "gb", "GB" }, { "gbc", "GBC" }, { "gba", "GBA" },
        { "md", "Genesis" }, { "genesis", "Genesis" }, { "megadrive", "Genesis" }, { "sms", "SMS" }, { "gg", "Game Gear" }, { "pce", "PC Engine" }, { "pcengine", "PC Engine" },
        { "game_boy", "GB" }, { "game_boy_color", "GBC" }, { "game_boy_advance", "GBA" }, { "super_nes", "SNES" }, { "nintendo_64", "N64" }, { "playstation", "PS1" }, { "psx", "PS1" }, { "n64", "N64" }, { "ngp", "NGP" }, { "ngpc", "NGPC" }, { "ws", "WonderSwan" }, { "wsc", "WonderSwan" }, { "vb", "Virtual Boy" }, { "arcade", "Arcade" }, { "mame", "Arcade" }, { "fbneo", "Arcade" } };
    snprintf(sys, sn, "%s", p);
    for (size_t i = 0; i < sizeof M / sizeof M[0]; i++) if (!strcasecmp(p, M[i].id)) { snprintf(sys, sn, "%s", M[i].show); break; }
    if (!strcmp(sys, p)) {                                          /* unknown id such as "game_boy_advance": "Game Boy Advance"; short ids ("fds") in capitals */
        if (strchr(p, '_')) { int up = 1; for (char *q = sys; *q; q++) { if (*q == '_') { *q = ' '; up = 1; } else { *q = up ? toupper((unsigned char)*q) : tolower((unsigned char)*q); up = 0; } } }
        else for (char *q = sys; *q; q++) *q = toupper((unsigned char)*q);
    }
    /* "Mario Tennis (U) [C][!]" -> "Mario Tennis": drop every (...) and [...] group */
    char clean[96]; size_t o = 0; int depth = 0;
    for (const char *q = name; *q && o < sizeof clean - 1; q++) {
        if (*q == '(' || *q == '[') { depth++; continue; }
        if ((*q == ')' || *q == ']') && depth > 0) { depth--; continue; }
        if (!depth) clean[o++] = *q;
    }
    while (o > 0 && clean[o - 1] == ' ') o--; clean[o] = 0;
    snprintf(game, gn, "%s", o ? clean : name);
    return game[0] != 0;
}

/* tell the server what we are doing; only when it changed (or after a new login: force) */
/* An app launched from Apps runs with its folder as the working directory (/mnt/SDCARD/App/<Name>): that is how we tell what is open besides RetroArch. */
static int running_app(char *label, size_t n) {
    const char *proc = getenv("MIYCHAT_PROC"); if (!proc) proc = "/proc";
    const char *root = getenv("MIYCHAT_APPS_ROOT"); if (!root) root = "/mnt/SDCARD/App";
    DIR *d = opendir(proc); if (!d) return 0;
    struct dirent *e; char folder[64] = ""; size_t rl = strlen(root);
    while ((e = readdir(d))) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char p[320], t[300]; snprintf(p, sizeof p, "%s/%s/cwd", proc, e->d_name);
        ssize_t k = readlink(p, t, sizeof t - 1); if (k <= 0) continue; t[k] = 0;
        if (strncmp(t, root, rl) || t[rl] != '/') continue;
        const char *name = t + rl + 1; size_t nl = strcspn(name, "/");
        if (!nl || nl >= sizeof folder || (nl == 7 && !strncmp(name, "Miychat", 7))) continue;
        memcpy(folder, name, nl); folder[nl] = 0; break;
    }
    closedir(d);
    if (!folder[0]) return 0;
    snprintf(label, n, "%s", folder);                                 /* nicer name: "label" from the app's config.json */
    char cj[400]; snprintf(cj, sizeof cj, "%s/%s/config.json", root, folder);
    FILE *f = fopen(cj, "r"); if (f) { char b[1024]; size_t r = fread(b, 1, sizeof b - 1, f); fclose(f); b[r] = 0; char l[64]; if (jstr(b, "label", l, sizeof l) && l[0]) snprintf(label, n, "%s", l); }
    return 1;
}

/* idle = no button pressed for idle_secs (10 min) or the screen is off. The input device is only read here, so reply_arm's own reader is unaffected. */
static int g_idlefd = -2; static long long g_last_input = 0;
static int screen_off(void) {
    const char *dir = getenv("MIYCHAT_BACKLIGHT"); if (!dir) dir = "/sys/class/pwm/pwmchip0/pwm0";
    char p[200], b[32]; FILE *f; int en = 1, duty = 1;
    snprintf(p, sizeof p, "%s/enable", dir); if ((f = fopen(p, "r"))) { if (fgets(b, sizeof b, f)) en = atoi(b); fclose(f); } else return 0;
    snprintf(p, sizeof p, "%s/duty_cycle", dir); if ((f = fopen(p, "r"))) { if (fgets(b, sizeof b, f)) duty = atoi(b); fclose(f); }
    return en == 0 || duty == 0;
}
static int user_idle(const Cfg *f, int game_changed) {
    long long now = mono_ms();
    if (g_idlefd == -2) { const char *dev = getenv("MIYCHAT_IDLE_EVDEV"); if (!dev) dev = "/dev/input/event0"; g_idlefd = open(dev, O_RDONLY | O_NONBLOCK); g_last_input = now; }
    if (g_idlefd >= 0) { struct input_event ev[32]; ssize_t n; while ((n = read(g_idlefd, ev, sizeof ev)) > 0) for (size_t k = 0; k < (size_t)n / sizeof ev[0]; k++) if (ev[k].type == EV_KEY) g_last_input = now; }
    if (game_changed) g_last_input = now;
    if (screen_off()) return 1;
    return f->idle_secs > 0 && now - g_last_input > 1000LL * f->idle_secs;
}
static void presence_tick(Conn *c, int force) {
    static char last[300] = "", lastgame[100] = "";
    if (force) last[0] = 0;
    Cfg f; cfg_load(&f);
    char game[96] = "", sys[16] = "", eg[200] = "", es[40] = "", out[500];
    if (strcmp(f.activity, "invisible") && strcmp(f.activity, "online") && (f.force_ra || retroarch_running(&f))) ra_game(&f, game, sizeof game, sys, sizeof sys);
    if (!game[0] && strcmp(f.activity, "invisible") && strcmp(f.activity, "online") && running_app(game, sizeof game)) snprintf(sys, sizeof sys, "APP");
    int changed = strcmp(game, lastgame) != 0; snprintf(lastgame, sizeof lastgame, "%s", game);
    int idle = user_idle(&f, changed && game[0]);
    char key[300]; snprintf(key, sizeof key, "%s|%s|%s|%d", f.activity, game, sys, idle);
    if (!strcmp(key, last)) return;
    jesc_buf(eg, sizeof eg, game); jesc_buf(es, sizeof es, sys);
    snprintf(out, sizeof out, "{\"t\":\"presence_set\",\"level\":\"%s\",\"playing\":\"%s\",\"system\":\"%s\",\"idle\":%s}", f.activity, eg, es, idle ? "true" : "false");
    if (ws_send(c, 1, out, strlen(out)) >= 0) snprintf(last, sizeof last, "%s", key);
}

/* ---------- friend online alerts: "Finkleroy is online" (off unless Settings > Friend online alerts) ---------- */
#define MAX_PF 64
static struct { char name[24]; int online; long long off_ms; } g_pf[MAX_PF]; static int g_npf = 0, g_pf_known = 0;
static int pf_slot(const char *name) {
    for (int i = 0; i < g_npf; i++) if (!strcmp(g_pf[i].name, name)) return i;
    if (g_npf >= MAX_PF) return -1;
    snprintf(g_pf[g_npf].name, sizeof g_pf[g_npf].name, "%s", name); g_pf[g_npf].online = 0; g_pf[g_npf].off_ms = 0; return g_npf++;
}
static int jtrue(const char *obj, const char *key) { const char *p = jfind(obj, key); return p && !strncmp(p, "true", 4); }
static void alert_online(const char *user, const char *display, const char *game) {
    Cfg c; cfg_load(&c);
    if (!c.online_alerts || !c.popups || apps_n() > 0 || c.dnd || in_quiet_hours(&c)) return;
    if (pl_in_session_with(user)) return;                          /* we are playing with them right now */
    banner_reap(); if (g_banner > 0) return;                       /* never push a message card away */
    char w[48], t[160], m[140]; ra_text(w, sizeof w, display[0] ? display : user, ""); w[strcspn(w, ":")] = 0;
    if (game[0]) { char gt[100]; ra_text(gt, sizeof gt, "", game); snprintf(m, sizeof m, "is playing %s", gt[0] == ':' ? gt + (gt[1] == ' ' ? 2 : 1) : gt); } else snprintf(m, sizeof m, "is online");
    snprintf(t, sizeof t, "%s", m);
    g_bn_label = "FRIEND ONLINE"; g_bn_colon = 0;
    banner_show(&c, w, t, "", 3000);
    chime(&c, "online");
    g_bn_label = "NEW MESSAGE"; g_bn_colon = 1;
}
static struct { char user[24], disp[40]; long long due; } g_pend = { "", "", 0 };   /* an alert waits ~2 s so a game that is announced right after "online" is named in it */
static void presence_flush(int force) {
    if (!g_pend.user[0]) return;
    if (!force && mono_ms() < g_pend.due) return;
    char u[24], d[40]; snprintf(u, sizeof u, "%s", g_pend.user); snprintf(d, sizeof d, "%s", g_pend.disp); g_pend.user[0] = 0;
    alert_online(u, d, "");
}
static void presence_update(const char *obj, int is_event) {      /* one friend: from the roster or a presence event */
    char user[24] = "", disp[40] = "", game[100] = ""; jstr(obj, "user", user, sizeof user); if (!user[0]) return;
    jstr(obj, "display", disp, sizeof disp); jstr(obj, "playing", game, sizeof game);
    int on = jtrue(obj, "online") && !jtrue(obj, "idle"), i = pf_slot(user); if (i < 0) return;      /* asleep or idle counts as away: waking up is "coming online" (the server keeps a sleeping helper listed as online) */
    long long now = mono_ms(); Cfg gc; cfg_load(&gc); int gap = gc.alert_gap;      /* a friend who drops and returns within this many seconds does not alert again */
    if (is_event && g_pf_known && on && !g_pf[i].online && (g_pf[i].off_ms == 0 || now - g_pf[i].off_ms > 1000LL * gap)) {
        presence_flush(1);
        snprintf(g_pend.user, sizeof g_pend.user, "%s", user); snprintf(g_pend.disp, sizeof g_pend.disp, "%s", disp); g_pend.due = now + 2000;
        if (game[0]) { g_pend.user[0] = 0; alert_online(user, disp, game); }
    } else if (is_event && on && game[0] && !strcmp(g_pend.user, user)) {       /* the game came right after "online" */
        g_pend.user[0] = 0; alert_online(user, disp, game);
    }
    if (!on && g_pf[i].online) { g_pf[i].off_ms = now; if (!strcmp(g_pend.user, user)) g_pend.user[0] = 0; }
    g_pf[i].online = on;
}
static void presence_roster(const char *pl) {                      /* hello / friends: remember who is online now (no alerts for them) */
    const char *p = strstr(pl, "\"friends\":"); if (!p) return;
    p = strchr(p, '['); if (!p) return; p++;
    int depth = 0, instr = 0; const char *start = NULL;
    for (; *p; p++) {
        if (instr) { if (*p == '\\' && p[1]) p++; else if (*p == '"') instr = 0; continue; }
        if (*p == '"') { instr = 1; continue; }
        if (*p == '{') { if (depth++ == 0) start = p; }
        else if (*p == '}') { if (--depth == 0 && start) { size_t n = (size_t)(p - start + 1); char *o = malloc(n + 1); if (!o) return; memcpy(o, start, n); o[n] = 0; presence_update(o, 0); free(o); start = NULL; } }
        else if (*p == ']' && depth == 0) break;
    }
    g_pf_known = 1;
}

static SessEnd session(const Cfg *cfg, long long *last_id) {
    Conn c;
    set_state("connecting");
    if (conn_open(&c, cfg) < 0) return S_RETRY;
    if (ws_handshake(&c, cfg) < 0) { logf_("websocket handshake failed"); conn_close(&c); return S_RETRY; }
    char eu[160], et[300], out[600];
    jesc_buf(eu, sizeof eu, cfg->user); jesc_buf(et, sizeof et, cfg->token);
    snprintf(out, sizeof out, "{\"t\":\"auth\",\"user\":\"%s\",\"token\":\"%s\"}", eu, et);
    if (ws_send(&c, 1, out, strlen(out)) < 0) { conn_close(&c); return S_RETRY; }
    g_conn = &c; g_authed = 0; g_end_session = 0; g_logout = 0; g_pf_known = 0;
    long long last_rx = mono_ms(), ping_at = 0, pres_at = 0, ping_limit = 20000, drift = boot_ms() - mono_ms(); int ping_out = 0; SessEnd end = S_RETRY;
    for (;;) {
        if (g_stop || g_end_session) break;
        int pending = c.tls && mbedtls_ssl_get_bytes_avail(&c.ssl) > 0, ready = 0;
        ipc_poll(pending ? 0 : 1000, c.fd, &ready);
        if (g_stop || g_end_session) break;
        long long now = mono_ms();
        { long long d = boot_ms() - now; char wp[300]; cfg_path(wp, sizeof wp, "wake_now");      /* the device slept: the monotonic clock stood still, the boot clock did not */
          int woke = d - drift > 3000; if (!woke && !access(wp, F_OK)) { unlink(wp); woke = 1; } drift = d;     /* (a file named wake_now does the same, for tests) */
          if (woke && g_authed) { logf_("woke from sleep: checking the connection"); ping_out = 0; last_rx = now - 30000; ping_limit = 6000; } }
        if (ready || pending) {
            int op; char *pl = NULL; size_t pn = 0;
            int r = ws_recv(&c, 2000, &op, &pl, &pn);
            if (r < 0) { logf_("connection lost"); break; }
            if (r == 1) {
                last_rx = now; ping_out = 0; ping_limit = 20000;
                if (op == 8) { free(pl); break; }
                if (op == 9) { ws_send(&c, 10, pl, pn); free(pl); continue; }
                if (op != 1) { free(pl); continue; }
                char t[24] = ""; jstr(pl, "t", t, sizeof t);
                if (strcmp(t, "pong") && strcmp(t, "auth_ok") && strncmp(t, "file_", 5)) apps_broadcast(pl);   /* the app sees everything else */
                if (!strncmp(t, "file_", 5) || !strcmp(t, "error")) on_server(t, pl);
                if (!strncmp(t, "play_", 5)) play_server_msg(t, pl);
                if (!strncmp(t, "trade_", 6)) trade_server_msg(t, pl);
                if (!strncmp(t, "bank_", 5)) bank_server_msg(t, pl);
                if (!strcmp(t, "hello") || !strcmp(t, "friends")) { long long sn = 0; jint(pl, "now", &sn); if (sn > 1700000000) g_clock_off = sn - (long long)time(NULL); char tzs[64] = ""; jstr(pl, "tz", tzs, sizeof tzs); tz_remember(tzs); presence_roster(pl); } else if (!strcmp(t, "presence")) presence_update(pl, 1);
                if (!strcmp(t, "auth_ok")) { g_authed = 1; trade_on_auth(); bank_on_auth(cfg->user); safe_on_auth(); xfer_on_auth(); set_state("connected"); logf_("authenticated as %s", cfg->user); pres_at = 0; presence_tick(&c, 1); pres_at = mono_ms() + 10000; }
                else if (!strcmp(t, "error")) {
                    char code[32] = ""; jstr(pl, "code", code, sizeof code); logf_("server error: %s", code);
                    if (!strcmp(code, "bad_token") || !strcmp(code, "bad_credentials")) { end = S_BADAUTH; free(pl); break; }
                    if (!strcmp(code, "banned")) { end = S_BANNED; free(pl); break; }
                } else if (!strcmp(t, "gmsg")) {                  /* a group message: no ack; the server counts it as delivered when it sends it */
                    long long gid = 0, ts = 0; char from[40] = "", text[MAX_TEXT] = "", gname[40] = "", fdisp[40] = "", sys[8] = "";
                    jint(pl, "gid", &gid); jint(pl, "ts", &ts); jstr(pl, "from", from, sizeof from); jstr(pl, "text", text, sizeof text);
                    jstr(pl, "gname", gname, sizeof gname); jstr(pl, "fdisp", fdisp, sizeof fdisp);
                    if (gid > 0 && strcmp(from, "*") && strcasecmp(from, cfg->user) && !jtrue(pl, "muted")) {          /* a muted group: no pop-up, sound, buzz or unread icon */
                        char key[24]; snprintf(key, sizeof key, "#%lld", gid);
                        inbox_append(0, key, text, ts);
                        Cfg fresh; cfg_load(&fresh);
                        snprintf(g_bn_title, sizeof g_bn_title, "%s in %s", fdisp[0] ? fdisp : from, gname[0] ? gname : "a group");
                        notify(&fresh, key, text); g_bn_title[0] = 0;
                        logf_("group message in %lld from %s", gid, from);
                    }
                } else if (!strcmp(t, "msg")) {
                    long long id = 0, ts = 0; char from[40] = "", text[MAX_TEXT] = "";
                    jint(pl, "id", &id); jint(pl, "ts", &ts); jstr(pl, "from", from, sizeof from); jstr(pl, "text", text, sizeof text);
                    if (id > *last_id) {
                        int muted = jtrue(pl, "muted");                       /* a muted chat: counted as received, but nothing pops up and the unread icon stays off */
                        if (!muted) inbox_append(id, from, text, ts);
                        *last_id = id;
                        if (!muted) { Cfg fresh; cfg_load(&fresh); notify(&fresh, from, text); }
                        logf_("message %lld from %s%s", id, from, muted ? " (muted)" : "");
                    }
                    snprintf(out, sizeof out, "{\"t\":\"ack\",\"id\":%lld}", id);
                    if (ws_send(&c, 1, out, strlen(out)) < 0) { free(pl); break; }
                }
                free(pl);
            }
        }
        if (g_authed && now >= pres_at) { presence_tick(&c, 0); pres_at = now + 10000; }
        if (ping_out) { if (now - ping_at > ping_limit) { logf_("no reply to ping, reconnecting"); break; } }
        else if (now - last_rx >= 30000) { if (ws_send(&c, 1, "{\"t\":\"ping\"}", 12) < 0) break; ping_out = 1; ping_at = now; }
    }
    g_conn = NULL; g_authed = 0;
    conn_close(&c);
    set_state("offline");
    return g_logout ? S_LOGOUT : end;
}

static int cmd_auth(const char *kind, const char *user, const char *pass) {
    char tok[128] = "", err[400];
    if (auth_exchange(kind, user, pass, NULL, tok, sizeof tok, err, sizeof err) == 0) {
        cfg_set("user", user); cfg_set("token", tok); printf("ok: saved login for %s\n", user); return 0;
    }
    char code[32] = "", msg[100] = ""; jstr(err, "code", code, sizeof code); jstr(err, "msg", msg, sizeof msg);
    fprintf(stderr, "failed: %s (%s)\n", code, msg); return 1;
}

static void on_sig(int s) { (void)s; g_stop = 1; }

/* Helpers left over from older versions (an icon helper waiting for the screen, orphaned when msgd was restarted) must not survive an update:
 * once we are the one running msgd, kill every other msgd process that has no parent left (not ours, not the supervisor's). */
static void sweep_stale_helpers(void) {
    DIR *d = opendir("/proc"); if (!d) return;
    struct dirent *e; pid_t me = getpid();
    while ((e = readdir(d))) {
        if (!isdigit((unsigned char)e->d_name[0])) continue;
        pid_t pid = (pid_t)atoi(e->d_name); if (pid == me) continue;
        char p[64], b[300]; snprintf(p, sizeof p, "/proc/%s/stat", e->d_name);
        FILE *f = fopen(p, "r"); if (!f) continue;
        size_t n = fread(b, 1, sizeof b - 1, f); fclose(f); b[n] = 0;
        char *lp = strchr(b, '('), *rp = strrchr(b, ')'); if (!lp || !rp || rp < lp) continue;
        if (strncmp(lp + 1, "msgd", (size_t)(rp - lp - 1)) || rp - lp - 1 != 4) continue;
        int ppid = 0; char st; if (sscanf(rp + 2, "%c %d", &st, &ppid) != 2) continue;
        if (ppid == 1) { kill(pid, SIGKILL); logf_("stopped a leftover helper (pid %d) from an older version", (int)pid); }
    }
    closedir(d);
}

/* a cheap fingerprint of the routing table: it changes when Wi-Fi drops or comes back */
static unsigned long net_sig(void) {
    FILE *f = fopen("/proc/net/route", "r"); if (!f) return 0;
    unsigned long h = 5381; int c; while ((c = fgetc(f)) != EOF) h = h * 33 + (unsigned long)c;
    fclose(f); return h;
}

int main(int argc, char **argv) {
    const char *d = getenv("MIYCHAT_DIR"); if (d) snprintf(g_dir, sizeof g_dir, "%s", d);
    signal(SIGPIPE, SIG_IGN); signal(SIGTERM, on_sig); signal(SIGINT, on_sig);
    setvbuf(stderr, NULL, _IOLBF, 0);
    if (psa_crypto_init() != PSA_SUCCESS) { fprintf(stderr, "psa init failed\n"); return 1; }
    if (argc >= 4 && (!strcmp(argv[1], "login") || !strcmp(argv[1], "signup"))) return cmd_auth(argv[1], argv[2], argv[3]);
    if (argc >= 2 && !strcmp(argv[1], "vibetest")) { Cfg c; cfg_load(&c); vibrate(&c); return 0; }
    if (argc >= 3 && !strcmp(argv[1], "racmd")) {                     /* wait until RetroArch is up (max 40 s), then send it one command, e.g. LOAD_STATE */
        Cfg c; cfg_load(&c); if (hardcore_on(&c) || auto_resume_on(&c)) return 0;          /* loading states is blocked in hardcore mode */
        for (int i = 0; i < 100 && !ra_alive(&c); i++) usleep(200000);
        sleep(1); ra_send(&c, argv[2]); return 0;
    }
    if (argc >= 4 && !strcmp(argv[1], "bannerppm")) {              /* bannerppm FILE.ppm who msg [hint]: the card as a picture (design check) */
        static unsigned int img[BN_W * BN_H]; static unsigned char mk[BN_W * BN_H]; bn_compose(img, mk, argv[3], argc > 4 ? argv[4] : "", argc > 5 ? argv[5] : "");
        FILE *f = fopen(argv[2], "wb"); if (!f) return 1; fprintf(f, "P6\n%d %d\n255\n", BN_W, BN_H);
        for (int i = 0; i < BN_W * BN_H; i++) { unsigned c = img[i]; fputc((c >> 16) & 255, f); fputc((c >> 8) & 255, f); fputc(c & 255, f); } fclose(f); return 0; }
    if (argc >= 4 && !strcmp(argv[1], "g1") && (!strcmp(argv[2], "find") || !strcmp(argv[2], "games"))) {   /* g1 find SAVESROOT GAME | g1 games SAVESROOT ROMSROOT */
        char out[1100];
        if (!strcmp(argv[2], "find") && argc >= 5) { if (g1_find(argv[3], argv[4], out, sizeof out)) printf("{\"ok\":true,\"path\":\"%s\"}\n", out); else printf("{\"ok\":false}\n"); return 0; }
        if (!strcmp(argv[2], "games") && argc >= 5) {
            printf("["); int first = 1; static const char *sys[] = {"GB", "GBC"};
            for (int k = 0; k < 2; k++) {
                char dir[600]; snprintf(dir, sizeof dir, "%s/%s", argv[4], sys[k]); DIR *dd = opendir(dir); struct dirent *e; if (!dd) continue;
                while ((e = readdir(dd))) {
                    if (!g1_is_trade_rom(e->d_name)) continue;
                    char game[300]; g1_game_of(e->d_name, game, sizeof game); int has = g1_find(argv[3], game, out, sizeof out);
                    printf("%s{\"rom\":\"%s\",\"system\":\"%s\",\"game\":\"%s\",\"save\":%s%s%s%s}", first ? "" : ",", e->d_name, sys[k], game, has ? "\"" : "null", has ? out : "", has ? "\"" : "", "");
                    first = 0;
                }
                closedir(dd);
            }
            printf("]\n"); return 0;
        }
    }
    if (argc >= 4 && !strcmp(argv[1], "g1")) {                        /* g1 list SRM | g1 take SRM BACKUPDIR party|boxN IDX | g1 put SRM BACKUPDIR HEX: Gen 1 save tools (tests, support) */
        static uint8_t sv[G1_SIZE + 1]; const char *cmd = argv[2], *path = argv[3];
        if (!g1_load(path, sv)) { printf("{\"ok\":false,\"err\":\"not a Gen 1 save\"}\n"); return 2; }
        if (!strcmp(cmd, "list")) {
            static g1_ent en[300]; int n = g1_list(sv, en, 300); printf("[");
            for (int i = 0; i < n; i++) printf("%s{\"where\":\"%s\",\"box\":%d,\"idx\":%d,\"species\":%d,\"name\":\"%s\",\"level\":%d,\"nick\":\"%s\"}", i ? "," : "", en[i].ref.party ? "party" : "box", en[i].ref.box, en[i].ref.idx, en[i].species, g1_names[en[i].species], en[i].level, en[i].nick);
            printf("]\n"); return 0;
        }
        if (!strcmp(cmd, "take") && argc >= 7) {
            int isp = !strcmp(argv[5], "party"); if (!isp && strncmp(argv[5], "box", 3)) return 2; g1_ref r = {isp, isp ? 0 : atoi(argv[5] + 3), atoi(argv[6])};
            g1_mon m; uint8_t keep[G1_SIZE]; memcpy(keep, sv, G1_SIZE);
            if (!g1_backup(path, argv[4])) { printf("{\"ok\":false,\"err\":\"backup failed\"}\n"); return 3; }
            if (!g1_take(sv, &r, &m)) { printf("{\"ok\":false,\"err\":\"cannot take\"}\n"); return 4; }
            if (!g1_store(path, sv)) { printf("{\"ok\":false,\"err\":\"write failed\"}\n"); return 5; }
            char hx[111]; g1_mon_hex(&m, hx); printf("{\"ok\":true,\"mon\":\"%s\"}\n", hx); return 0;
        }
        if (!strcmp(cmd, "stats")) {                                       /* g1 stats SRM: each party Pokemon's stored stats next to the ones worked out from base stats (checks the table) */
            int c = sv[G1_PARTY], bad = 0; printf("["); for (int i = 0; i < c && i < 6; i++) {
                const uint8_t *p = sv + G1_PARTY + 8 + i * 44; int st[5], sp = sv[G1_PARTY + 1 + i]; g1_calc_stats(p, p[33], sp, st);
                int got[5]; for (int k = 0; k < 5; k++) got[k] = (p[34 + k * 2] << 8) | p[35 + k * 2];
                int ok = !memcmp(st, got, sizeof st); if (!ok) bad++;
                printf("%s{\"species\":\"%s\",\"level\":%d,\"ok\":%s,\"stored\":[%d,%d,%d,%d,%d],\"worked\":[%d,%d,%d,%d,%d]}", i ? "," : "", g1_names[sp], p[33], ok ? "true" : "false", got[0], got[1], got[2], got[3], got[4], st[0], st[1], st[2], st[3], st[4]);
            } printf("]\n"); return bad ? 4 : 0;
        }
        if (!strcmp(cmd, "put") && argc >= 6) {
            g1_mon m; if (!g1_mon_unhex(argv[5], &m) || !g1_mon_ok(&m)) { printf("{\"ok\":false,\"err\":\"bad pokemon\"}\n"); return 4; }
            if (!g1_backup(path, argv[4])) { printf("{\"ok\":false,\"err\":\"backup failed\"}\n"); return 3; }
            int ev = g1_evolve(&m); int bx = -1, inparty = argc >= 7 && !strcmp(argv[6], "party") && g1_put_party(sv, &m);
            if (!inparty) bx = g1_put(sv, &m);
            if (!inparty && bx < 0) { printf("{\"ok\":false,\"err\":\"boxes full\"}\n"); return 4; }
            if (!g1_store(path, sv)) { printf("{\"ok\":false,\"err\":\"write failed\"}\n"); return 5; }
            printf("{\"ok\":true,\"where\":\"%s\",\"box\":%d,\"species\":%d,\"evolved\":%d}\n", inparty ? "party" : "box", bx, m.raw[0], ev ? 1 : 0); return 0;
        }
        return 2;
    }
    if (argc >= 4 && !strcmp(argv[1], "g2")) {                        /* g2 list SRM | g2 take SRM BACKUPDIR party|boxN IDX | g2 put SRM BACKUPDIR HEX: Gen 2 (Crystal) save tools (tests, support) */
        static uint8_t sv[G1_SIZE + 1]; const char *cmd = argv[2], *path = argv[3];
        if (!g2_load(path, sv)) { printf("{\"ok\":false,\"err\":\"not a Crystal save\"}\n"); return 2; }
        if (!strcmp(cmd, "list")) {
            static g2_ent en[300]; int n = g2_list(sv, en, 300); printf("[");
            for (int i = 0; i < n; i++) printf("%s{\"where\":\"%s\",\"box\":%d,\"idx\":%d,\"species\":%d,\"name\":\"%s\",\"level\":%d,\"item\":%d,\"nick\":\"%s\"}", i ? "," : "", en[i].ref.party ? "party" : "box", en[i].ref.box, en[i].ref.idx, en[i].species, g2_name(en[i].species), en[i].level, en[i].item, en[i].nick);
            printf("]\n"); return 0;
        }
        if (!strcmp(cmd, "conv1") && argc >= 6) {                           /* g2 conv1 SRM party|boxN IDX: that Pokemon as Gen 1 data (hex for g1 put); nothing is changed */
            int isp = !strcmp(argv[4], "party"); if (!isp && strncmp(argv[4], "box", 3)) return 2; g1_ref r = {isp, isp ? 0 : atoi(argv[4] + 3), atoi(argv[5])};
            static uint8_t tmp[G1_SIZE + 1]; memcpy(tmp, sv, G1_SIZE); g2_mon m; g1_mon o; char hx[112];
            if (!g2_take(tmp, &r, &m) || !g12_to_gen1(&m, &o)) { printf("{\"ok\":false,\"err\":\"cannot convert\"}\n"); return 4; }
            g1_mon_hex(&o, hx); printf("{\"ok\":true,\"mon\":\"%s\"}\n", hx); return 0;
        }
        if (!strcmp(cmd, "take") && argc >= 7) {
            int isp = !strcmp(argv[5], "party"); if (!isp && strncmp(argv[5], "box", 3)) return 2; g1_ref r = {isp, isp ? 0 : atoi(argv[5] + 3), atoi(argv[6])};
            g2_mon m;
            if (!g1_backup(path, argv[4])) { printf("{\"ok\":false,\"err\":\"backup failed\"}\n"); return 3; }
            if (!g2_take(sv, &r, &m)) { printf("{\"ok\":false,\"err\":\"cannot take\"}\n"); return 4; }
            if (!g1_store(path, sv)) { printf("{\"ok\":false,\"err\":\"write failed\"}\n"); return 5; }
            char hx[109]; g2_mon_hex(&m, hx); printf("{\"ok\":true,\"mon\":\"%s\"}\n", hx); return 0;
        }
        if (!strcmp(cmd, "put") && argc >= 6) {
            g2_mon m; if (!g2_mon_unhex(argv[5], &m) || !g2_mon_ok(&m)) { printf("{\"ok\":false,\"err\":\"bad pokemon\"}\n"); return 4; }
            if (!g1_backup(path, argv[4])) { printf("{\"ok\":false,\"err\":\"backup failed\"}\n"); return 3; }
            int ev = 0; int toparty = 0; for (int k = 6; k < argc; k++) { if (!strcmp(argv[k], "party")) toparty = 1; }
            int noevo = 0; for (int k = 6; k < argc; k++) if (!strcmp(argv[k], "noevo")) noevo = 1;
            ev = noevo ? 0 : g2_evolve(&m); int bx = toparty && g2_put_party(sv, &m) ? -2 : g2_put(sv, &m);        /* party: into the party when there is room, else a box; noevo: set a save up without a trade evolution (tests) */        /* noevo: set a save up without a trade evolution (tests) */
            if (bx < 0 && bx != -2) { printf("{\"ok\":false,\"err\":\"boxes full\"}\n"); return 4; }
            if (!g1_store(path, sv)) { printf("{\"ok\":false,\"err\":\"write failed\"}\n"); return 5; }
            printf("{\"ok\":true,\"box\":%d,\"party\":%d,\"species\":%d,\"evolved\":%d}\n", bx == -2 ? -1 : bx, bx == -2, m.raw[0], ev ? 1 : 0); return 0;
        }
        return 2;
    }
    if (argc >= 3 && !strcmp(argv[1], "bannertest")) { Cfg c; cfg_load(&c); banner_child(argv[2], argc > 3 ? argv[3] : "", argc > 5 ? argv[5] : "", argc > 4 ? atoi(argv[4]) : 4000); return 0; }
    if (argc >= 3 && !strcmp(argv[1], "popuptest")) { Cfg c; cfg_load(&c); c.force_ra = 1; char t[160]; ra_text(t, sizeof t, "test", argv[2]); popup_retroarch(&c, t); return 0; }
    mkdir(g_dir, 0700);
    int io = ipc_open();
    if (io == -1) { fprintf(stderr, "msgd is already running\n"); return 0; }
    if (io < 0) return 1;
    sweep_stale_helpers(); pl_core_cleanup(); xfer_sweep_incoming();                          /* a borrowed core never outlives its session, not even a crash */
    long long last_id = inbox_last_id(); int backoff = 2; long long started = mono_ms();
    logf_("msgd started (dir %s)", g_dir);
    trade_start();                                                   /* the same for a trade */
    bank_start();                                                    /* a bank move that was cut off: look at the save before a game can start */
    while (!g_stop) {
        Cfg cfg; cfg_load(&cfg); snprintf(g_user, sizeof g_user, "%s", cfg.user);
        if (!cfg.user[0] || !cfg.token[0]) { set_state("not_logged_in"); ipc_idle(2000); continue; }   /* wait for the app to log in */
        long long t0 = mono_ms();
        SessEnd e = session(&cfg, &last_id);
        if (g_stop) break;
        if (e == S_LOGOUT) continue;
        if (e == S_BANNED) { logf_("account disabled"); set_state("banned"); ipc_idle(3600 * 1000); continue; }
        if (e == S_BADAUTH) { logf_("login invalid; waiting for a new login"); cfg_set("token", ""); continue; }
        if (mono_ms() - t0 > 60000) backoff = 2;                       /* it was a healthy session: retry quickly */
        logf_("reconnecting in %ds", backoff);
        { unsigned long sig0 = net_sig(); long long until = mono_ms() + backoff * 1000LL;          /* wait it out, but go again the moment the network changes (Wi-Fi came back) */
          while (!g_stop && mono_ms() < until) { ipc_idle(1000); if (net_sig() != sig0) { logf_("network changed: retrying now"); break; } } }
        int cap = mono_ms() - started < 180000 ? 5 : 30;              /* just after boot Wi-Fi may still be coming up: keep trying every few seconds */
        backoff = backoff * 2 > cap ? cap : backoff * 2;
    }
    if (g_banner > 0) { kill(g_banner, SIGTERM); waitpid(g_banner, NULL, 0); }
    xfer_shutdown();
    reply_end();
    unlink(g_sock);
    logf_("msgd stopping");
    return 0;
}
