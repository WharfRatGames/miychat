/* Miychat Play engine for msgd (included into msgd.c after xfer.h; single translation unit).
 *
 * Internet multiplayer through RetroArch's own Netplay. msgd only starts RetroArch and finds out how a friend can reach it:
 *   host:  RetroArch -H runs in DIRECT mode (UPnP, announced to the public lobby under a one-off nickname). msgd reads its own
 *          lobby entry (found by that nickname, nothing else of the list is kept): connectable -> the friend connects straight
 *          to it; not connectable -> RetroArch is restarted in RELAY mode (libretro's tunnel) and the session id from the lobby
 *          entry is what the friend needs. This all happens before the friend hears anything.
 *   join:  RetroArch -C <ip> --port=<p>  (direct)   or   -C <relay> --port=<p> --mitm-session=<id>  (relay).
 * Game start/restart goes the OnionOS way: the command is written to cmd_to_run.sh, /tmp/quick_switch is created and the
 * running RetroArch (if any) is closed; the app is told with play_launch so it can exit (OnionOS then runs the command).
 * Lobby reads happen in a short-lived forked child, so the poll loop never blocks. Nothing here takes a shell string from the
 * app: the ROM path, core name, address, port and session id are validated and only then written into generated files. */
#include <netdb.h>
#include <strings.h>
#include <sys/wait.h>
#include <signal.h>

typedef enum { PL_IDLE = 0, PL_WAIT_DIRECT, PL_WAIT_RELAY, PL_READY, PL_JOINING } PlState;
typedef struct {
    PlState st; int relay_forced, lan;
    char nick[24], rom[420], core[100], to[40], game[128], system[40], iid[40], peer[40];   /* peer: who we play with (the friend we invited / the host who invited us) */
    int seen_unconn;                                  /* polls that saw our entry as not connectable */
    long long t0, next_poll; pid_t fpid; char fout[320];
} Play;
static Play g_pl;
static int pl_hosting(void) { return g_pl.st == PL_WAIT_DIRECT || g_pl.st == PL_WAIT_RELAY || g_pl.st == PL_READY; }
static Cfg g_plcfg;                                   /* config as it was when the session started */
/* A core received for ONE session: lives in <dir>/play/cores/<session>/, is used with -L and is deleted afterwards. */
static char g_corepath[460];                          /* set while this session plays with a received core */
static struct { int on; char iid[40], from[40], core[100], sha[80], rom[420], mode[12], addr[96], session[48], dir[400]; long long port, t0; } g_cw;   /* we asked the host for its core */
static struct { int on; char iid[40], from[40], game[140], system[60], dir[400]; long long t0; } g_rw;   /* we asked the host for the game */
static void pl_rmtree(const char *dir, int depth) {
    DIR *d = opendir(dir); if (!d) return; struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[600]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name); struct stat st;
        if (lstat(p, &st)) continue;
        if (S_ISDIR(st.st_mode) && depth > 0) pl_rmtree(p, depth - 1); else unlink(p);
    }
    closedir(d); rmdir(dir);
}
static void pl_core_cleanup(void) { char p[360]; snprintf(p, sizeof p, "%s/play/cores", g_dir); pl_rmtree(p, 2); g_corepath[0] = 0; }

#define PL_DIRECT_WAIT_MS 30000                       /* no connectable entry in this long: use the relay */
#define PL_RELAY_WAIT_MS 45000
#define PL_POLL_MS 3000

static int play_busy(void) { return g_pl.st == PL_WAIT_DIRECT || g_pl.st == PL_WAIT_RELAY; }

/* ---------- validation ---------- */
static int pl_text_ok(const char *s, size_t max) {                         /* no control characters, bounded */
    size_t n = strlen(s); if (!n || n >= max) return 0;
    for (; *s; s++) if ((unsigned char)*s < 32 || *s == 127) return 0;
    return 1;
}
static int pl_rom_ok(const char *rom) {                                    /* an existing file under <root>/Roms, no ".." */
    char pre[200]; snprintf(pre, sizeof pre, "%s/Roms/", xroot());
    if (!pl_text_ok(rom, 420) || strncmp(rom, pre, strlen(pre)) || strstr(rom, "..") || strpbrk(rom, "\"$`\\")) return 0;      /* OnionOS wants "script" "rom" in double quotes: no characters that are special there */
    struct stat st; return !stat(rom, &st) && S_ISREG(st.st_mode);
}
static int pl_core_ok(const char *core) {                                  /* name_libretro.so that is installed */
    size_t n = strlen(core); if (n < 14 || n >= 100 || strcmp(core + n - 12, "_libretro.so")) return 0;
    for (const char *p = core; *p; p++) if (!isalnum((unsigned char)*p) && *p != '_' && *p != '.') return 0;
    char p[320]; snprintf(p, sizeof p, "%s/RetroArch/.retroarch/cores/%s", xroot(), core);
    struct stat st; return !stat(p, &st);
}
static int pl_addr_ok(const char *a) { size_t n = strlen(a); if (!n || n >= 80) return 0; for (; *a; a++) if (!isalnum((unsigned char)*a) && *a != '.' && *a != '-' && *a != ':') return 0; return 1; }
static int pl_port_ok(long long p) { return p > 0 && p < 65536; }
/* This device's Wi-Fi address and netmask (tests: MIYCHAT_LAN_IP=a.b.c.d[/bits]). 0 if there is none. */
static int pl_lan_ip(struct in_addr *ip, struct in_addr *mask) {
    const char *t = getenv("MIYCHAT_LAN_IP");
    if (t) { char b[40]; snprintf(b, sizeof b, "%s", t); char *sl = strchr(b, '/'); int bits = 24; if (sl) { *sl = 0; bits = atoi(sl + 1); }
        if (!inet_aton(b, ip)) return 0; mask->s_addr = bits <= 0 ? 0 : htonl(0xffffffffu << (32 - (bits > 32 ? 32 : bits))); return 1; }
    struct ifaddrs *ifa, *i; if (getifaddrs(&ifa)) return 0; int found = 0;
    for (i = ifa; i; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_UP) || (i->ifa_flags & IFF_LOOPBACK) || strncmp(i->ifa_name, "wlan", 4)) continue;
        *ip = ((struct sockaddr_in *)i->ifa_addr)->sin_addr; *mask = ((struct sockaddr_in *)i->ifa_netmask)->sin_addr; found = 1; break;
    }
    freeifaddrs(ifa); return found;
}
static int pl_same_net(const char *addr) {                                  /* is addr inside our own Wi-Fi subnet? */
    struct in_addr me, mask, other; if (!pl_lan_ip(&me, &mask) || !inet_aton(addr, &other)) return 0;
    return (me.s_addr & mask.s_addr) == (other.s_addr & mask.s_addr);
}
static int pl_sess_ok(const char *s) { size_t n = strlen(s); if (!n || n >= 40) return 0; for (; *s; s++) if (!isalnum((unsigned char)*s) && !strchr("+/=_-", *s)) return 0; return 1; }   /* the relay's ids are base64-ish: 'k3dqZ+i/Wzw0rbox' (none of these is special to the shell) */

/* ---------- generated files ---------- */
static void pl_shq(FILE *f, const char *s) {                               /* POSIX single-quoted word */
    fputc('\'', f); for (; *s; s++) { if (*s == '\'') fputs("'\\''", f); else fputc(*s, f); } fputc('\'', f);
}
static void pl_pipath(char *out, size_t n, const char *name) { cfg_path(out, n, name); }


/* ---------- a line per Play session in play_stats.log: connection type, delay, and the round trip to the relay / host ---------- */
static void pl_stat(const char *fmt, ...) {
    char p[300]; cfg_path(p, sizeof p, "play_stats.log"); struct stat st; if (!stat(p, &st) && st.st_size > 65536) unlink(p);
    FILE *f = fopen(p, "a"); if (!f) return;
    time_t t = time(NULL) + g_clock_off; struct tm tm; gmtime_r(&t, &tm); fprintf(f, "%04d-%02d-%02d %02d:%02d:%02dZ ", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap); fputc('\n', f); fclose(f);
}
/* Measures the TCP connect time to host:port three times, in a detached child (never stalls msgd), and logs it. */
static void pl_rtt_probe(const char *label, const char *host, long long port) {
    if (getenv("MIYCHAT_PLAY_TEST") || !host[0]) return;
    char h[100]; snprintf(h, sizeof h, "%s", host); char lb[16]; snprintf(lb, sizeof lb, "%s", label);
    pid_t c = fork(); if (c < 0) return;
    if (c > 0) { waitpid(c, NULL, 0); return; }
    if (fork() > 0) _exit(0);
    char ps[8]; snprintf(ps, sizeof ps, "%lld", port); struct addrinfo hint, *ai = NULL; memset(&hint, 0, sizeof hint); hint.ai_socktype = SOCK_STREAM; hint.ai_family = AF_INET;
    if (getaddrinfo(h, ps, &hint, &ai) || !ai) { pl_stat("rtt %s: no address", lb); _exit(0); }
    long best = -1, sum = 0; int n = 0;
    for (int i = 0; i < 3; i++) {
        int fd = socket(AF_INET, SOCK_STREAM, 0); if (fd < 0) break; fcntl(fd, F_SETFL, O_NONBLOCK);
        long long t0 = mono_ms(); int r = connect(fd, ai->ai_addr, ai->ai_addrlen);
        if (r < 0 && errno == EINPROGRESS) { fd_set w; FD_ZERO(&w); FD_SET(fd, &w); struct timeval tv = { 2, 0 }; if (select(fd + 1, NULL, &w, NULL, &tv) > 0) { int e = 0; socklen_t el = sizeof e; getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &el); r = e ? -1 : 0; } }
        long ms = (long)(mono_ms() - t0); close(fd);
        if (!r) { sum += ms; n++; if (best < 0 || ms < best) best = ms; }
        usleep(200000);
    }
    if (n) pl_stat("rtt %s: min %ld ms, avg %ld ms (%d probes)", lb, best, sum / n, n); else pl_stat("rtt %s: no answer", lb);
    freeaddrinfo(ai); _exit(0);
}

/* Writes run script + extra config for one RetroArch start. args = RetroArch netplay flags (already validated). */
static int pl_write_run(const char *args, int relay_host) {
    char cfgp[300], runp[300]; pl_pipath(cfgp, sizeof cfgp, "play.cfg"); pl_pipath(runp, sizeof runp, "play_run.sh");
    mkdir(g_dir, 0700);
    FILE *c = fopen(cfgp, "w"); if (!c) return -1;
    int relay_mode = relay_host || (args && strstr(args, "--mitm-session")), delay = g_pl.lan ? 2 : relay_mode ? 6 : 4;     /* the relay adds a leg: more delay hides it; a LAN needs hardly any */
    if (g_plcfg.play_delay >= 1 && g_plcfg.play_delay <= 12) delay = g_plcfg.play_delay;
    pl_stat("start mode=%s delay=%d", g_pl.lan ? "lan" : relay_mode ? "relay" : "direct", delay);
    fprintf(c, "netplay_use_mitm_server = \"%s\"\nnetplay_mitm_server = \"nyc\"\nnetplay_nat_traversal = \"%s\"\nnetplay_public_announce = \"%s\"\n"
               "savestate_auto_save = \"false\"\nsavestate_auto_load = \"false\"\ncheevos_enable = \"false\"\nnetplay_delay_frames = \"%d\"\nnetplay_check_frames = \"600\"\nnetplay_nickname = \"%s\"\n",
            relay_host ? "true" : "false", g_pl.lan ? "false" : "true", g_pl.lan ? "false" : "true", delay, g_pl.nick);
    fclose(c);
    FILE *r = fopen(runp, "w"); if (!r) return -1;
    fprintf(r, "#!/bin/sh\ncd "); pl_shq(r, xroot()); fputs("/RetroArch || exit 1\n", r);
    fputs("[ -x ", r); pl_shq(r, xroot()); fputs("/.tmp_update/script/network/wifi_power_save.sh ] && ", r);
    pl_shq(r, xroot()); fputs("/.tmp_update/script/network/wifi_power_save.sh off 2>/dev/null\n", r);
    fputs("HOME=", r); pl_shq(r, xroot()); fputs("/RetroArch ./retroarch -v ", r);
    fprintf(r, "%s --nick=%s --appendconfig=", args, g_pl.nick); pl_shq(r, cfgp);
    if (g_corepath[0]) { fputs(" -L ", r); pl_shq(r, g_corepath); } else { fputs(" -L ./.retroarch/cores/", r); fputs(g_pl.core, r); }
    fputs(" \"$1\" >", r); { char lp[300]; cfg_path(lp, sizeof lp, "play_ra.log"); pl_shq(r, lp); } fputs(" 2>&1\n", r);
    fclose(r); chmod(runp, 0755);
    return 0;
}

static int pl_kill_ra(void) {                                              /* SIGKILL every RetroArch (a netplay host ignores SIGTERM / QUIT); returns how many */
    if (getenv("MIYCHAT_PLAY_TEST")) {                                       /* tests: only the fake RetroArch that wrote its pid */
        char pp[300]; cfg_path(pp, sizeof pp, "play_ra.pid"); FILE *f = fopen(pp, "r"); int pid = 0;
        if (f) { if (fscanf(f, "%d", &pid) != 1) pid = 0; fclose(f); unlink(pp); }
        if (pid > 1 && !kill((pid_t)pid, SIGKILL)) return 1;
        return 0;
    }
    DIR *d = opendir("/proc"); if (!d) return 0;
    struct dirent *e; int n = 0;
    while ((e = readdir(d))) {
        if (!isdigit((unsigned char)e->d_name[0])) continue;
        char p[320], comm[32] = ""; snprintf(p, sizeof p, "/proc/%s/comm", e->d_name);
        FILE *f = fopen(p, "r"); if (!f) continue;
        if (fgets(comm, sizeof comm, f) && (strstr(comm, "retroarch") || !strncmp(comm, "ra32", 4))) { kill((pid_t)atoi(e->d_name), SIGKILL); n++; }
        fclose(f);
    }
    closedir(d); return n;
}

/* Starts (or restarts) RetroArch with the generated run script. First start: the app is told to exit; restart: RetroArch is killed. */
static int pl_start(const Cfg *cfg) {
    char runp[300]; pl_pipath(runp, sizeof runp, "play_run.sh");
    char line[1100]; FILE *m = NULL; (void)m;
    const char *tcmd = getenv("MIYCHAT_PLAY_CMDFILE");                      /* tests: write the OnionOS command file here instead of the real one */
    if (getenv("MIYCHAT_PLAY_TEST") && !tcmd) {                            /* tests: run it right here */
        pl_kill_ra();
        pid_t p = fork();
        if (p == 0) { setsid(); execl("/bin/sh", "sh", runp, g_pl.rom, (char *)NULL); _exit(127); }
        if (p > 0) apps_broadcast("{\"t\":\"play_launch\"}");
        return p > 0 ? 0 : -1;
    }
    const char *cmdf = tcmd ? tcmd : cfg->app_cmd_file, *flagf = tcmd ? "/dev/null" : cfg->quick_flag;
    char nw[160]; snprintf(nw, sizeof nw, "%s.new", cmdf);
    FILE *c = fopen(nw, "w"); if (!c) return -1;
    char pre[200]; snprintf(pre, sizeof pre, "%s/miyoo/lib/libpadsp.so", xroot());
    fprintf(c, "LD_PRELOAD=%s \"%s\" \"%s\"\n", pre, runp, g_pl.rom); fclose(c);                 /* OnionOS parses exactly this shape: script and rom in double quotes */
    chmod(nw, 0755); (void)line;
    if (rename(nw, cmdf)) { logf_("play: cannot write %s", cmdf); return -1; }
    FILE *q = fopen(flagf, "w"); if (q) fclose(q);
    if (pl_kill_ra() == 0) apps_broadcast("{\"t\":\"play_launch\"}");       /* not in a game: the app leaves and OnionOS runs the command */
    return 0;
}

/* ---------- lobby read in a child process ---------- */
static void pl_lobby_addr(char *host, size_t hn, char *port, size_t pn) {
    const char *e = getenv("MIYCHAT_LOBBY"); char tmp[160]; snprintf(tmp, sizeof tmp, "%s", e && *e ? e : "lobby.libretro.com:80");
    char *c = strrchr(tmp, ':'); snprintf(port, pn, "%s", c ? c + 1 : "80"); if (c) *c = 0; snprintf(host, hn, "%s", tmp);
}
static void pl_fetch_child(const char *path, const char *out) {            /* runs in the child: GET path, write the body to out */
    alarm(12);
    char host[128], port[8]; pl_lobby_addr(host, sizeof host, port, sizeof port);
    struct addrinfo hints = { 0 }, *ai = NULL; hints.ai_socktype = SOCK_STREAM; hints.ai_family = AF_INET;
    if (getaddrinfo(host, port, &hints, &ai) || !ai) _exit(2);
    int s = socket(ai->ai_family, SOCK_STREAM, 0); if (s < 0 || connect(s, ai->ai_addr, ai->ai_addrlen)) _exit(3);
    char rq[300]; int n = snprintf(rq, sizeof rq, "GET %s HTTP/1.0\r\nHost: %s\r\nConnection: close\r\n\r\n", path, host);
    if (send(s, rq, n, 0) != n) _exit(4);
    size_t cap = 1 << 20, len = 0; char *b = malloc(cap); if (!b) _exit(5);
    ssize_t r; while (len + 1 < cap && (r = recv(s, b + len, cap - 1 - len, 0)) > 0) len += r;
    b[len] = 0; char *body = strstr(b, "\r\n\r\n"); if (!body || strncmp(b, "HTTP/1.", 7) || !strstr(b, " 200")) _exit(6);
    body += 4;
    char tmp[340]; snprintf(tmp, sizeof tmp, "%s.tmp", out);
    FILE *f = fopen(tmp, "w"); if (!f) _exit(7);
    fwrite(body, 1, strlen(body), f); fclose(f); chmod(tmp, 0600);
    if (rename(tmp, out)) _exit(8);
    _exit(0);
}
static void pl_fetch_start(void) {
    if (g_pl.fpid > 0) return;
    pl_pipath(g_pl.fout, sizeof g_pl.fout, "play_lobby.json"); unlink(g_pl.fout);
    pid_t p = fork();
    if (p == 0) { pl_fetch_child("/list/", g_pl.fout); _exit(1); }
    if (p > 0) g_pl.fpid = p;
}

/* The entry with our nickname, copied out of the list; everything else in the list is ignored and never stored. */
typedef struct { int found, connectable; char ip[64], session[40], mitm_ip[96]; long long port, mitm_port; } PlEntry;
static void pl_find_entry(const char *json, const char *nick, PlEntry *e) {
    memset(e, 0, sizeof *e);
    char pat[40]; snprintf(pat, sizeof pat, "\"%s\"", nick);
    const char *q = strstr(json, pat); if (!q) return;
    const char *a = q; while (a > json && *a != '{') a--;
    const char *b = strchr(q, '}'); if (!b || b - a > 4000) return;
    char obj[4100]; size_t n = (size_t)(b - a) + 1; memcpy(obj, a, n); obj[n] = 0;
    e->found = 1;
    const char *cv = jfind(obj, "connectable"); e->connectable = cv && !strncmp(cv, "true", 4);
    jstr(obj, "ip", e->ip, sizeof e->ip); jstr(obj, "mitm_session", e->session, sizeof e->session); jstr(obj, "mitm_ip", e->mitm_ip, sizeof e->mitm_ip);
    jint(obj, "port", &e->port); jint(obj, "mitm_port", &e->mitm_port);
}


/* ---------- RetroArch version (shown as a note on the invitation when host and friend differ) ---------- */
static const char *pl_ra_version(void) {                                   /* e.g. "1.22.2"; "" if unknown; asked once, then kept */
    static char v[24]; static int done;
    if (done) return v; done = 1; v[0] = 0;
    const char *t = getenv("MIYCHAT_RA_VERSION");
    if (t) { snprintf(v, sizeof v, "%.15s", t); return v; }
    if (getenv("MIYCHAT_PLAY_TEST")) return v;                              /* tests: the fake RetroArch must not be run just to ask its version */
    char cmd[400]; snprintf(cmd, sizeof cmd, "cd '%s/RetroArch' 2>/dev/null && HOME='%s/RetroArch' ./retroarch --version 2>&1 </dev/null", xroot(), xroot());
    FILE *f = popen(cmd, "r"); if (!f) return v;
    char ln[300]; int n = 0;
    while (!v[0] && n++ < 10 && fgets(ln, sizeof ln, f)) {
        for (char *q = ln; *q && !v[0]; q++) {                             /* the first "v1.22.2" (or "1.22.2") after a space */
            if ((q == ln || q[-1] == ' ') && (q[0] == 'v' ? isdigit((unsigned char)q[1]) : isdigit((unsigned char)q[0]))) {
                char *b = q[0] == 'v' ? q + 1 : q, *e = b; while (isdigit((unsigned char)*e) || *e == '.') e++;
                if (e > b && memchr(b, '.', (size_t)(e - b))) { size_t k = (size_t)(e - b); if (k > sizeof v - 1) k = sizeof v - 1; memcpy(v, b, k); v[k] = 0; }
            }
        }
    }
    pclose(f); return v;
}

/* ---------- invitations ---------- */
static int pl_sha_file(const char *path, char *hex) {                      /* SHA-256 of a file as 64 hex characters; 0 if unreadable */
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    mbedtls_sha256_context c; mbedtls_sha256_init(&c); mbedtls_sha256_starts(&c, 0);
    unsigned char buf[4096], d[32]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) mbedtls_sha256_update(&c, buf, n);
    fclose(f); mbedtls_sha256_finish(&c, d); mbedtls_sha256_free(&c); hexs(d, 32, hex); return 1;
}
static void pl_fail(const char *why);
#define PL_MAXINV 4
typedef struct { char iid[40]; char line[900]; time_t at; } PlInv;
static PlInv g_inv[PL_MAXINV];
static void pl_inv_drop(const char *iid) { for (int i = 0; i < PL_MAXINV; i++) if (g_inv[i].iid[0] && !strcmp(g_inv[i].iid, iid)) g_inv[i].iid[0] = 0; }
static void pl_inv_expire(void) { time_t n = time(NULL); for (int i = 0; i < PL_MAXINV; i++) if (g_inv[i].iid[0] && n - g_inv[i].at > 900) g_inv[i].iid[0] = 0; }
/* true while we are in a game with this friend: their "coming online" alert would only be noise */
static int pl_in_session_with(const char *user) {
    if (g_pl.st == PL_IDLE || !g_pl.peer[0] || strcasecmp(g_pl.peer, user)) return 0;
    if (mono_ms() - g_pl.t0 > 3 * 3600 * 1000LL) return 0;
    return getenv("MIYCHAT_PLAY_TEST") || retroarch_running(&g_plcfg);
}
/* the server forwarded an invitation: keep it for the app (shown when it opens) and tell the player with a banner */
static void play_server_msg(const char *t, const char *line) {
    char iid[40] = ""; jstr(line, "iid", iid, sizeof iid);
    if (!strcmp(t, "play_cancelled")) { pl_inv_drop(iid); return; }
    if (!strcmp(t, "play_invited")) { char to[40] = ""; jstr(line, "to", to, sizeof to); if (g_pl.to[0] && !strcasecmp(to, g_pl.to) && (g_pl.st == PL_WAIT_DIRECT || g_pl.st == PL_WAIT_RELAY || g_pl.st == PL_READY)) { snprintf(g_pl.iid, sizeof g_pl.iid, "%s", iid); } return; }
    if (!strcmp(t, "play_answer")) {                                          /* host: the friend answered */
        cfg_load(&g_plcfg);
        char by[40] = "", ans[24] = "", m[100]; jstr(line, "by", by, sizeof by); jstr(line, "answer", ans, sizeof ans);
        if (!strcmp(ans, "need_core")) { logf_("play: %s asks for the core", by);                                     /* only the friend we invited, only while we host, only the core of this session */
            if (pl_hosting() && g_pl.to[0] && !strcmp(by, g_pl.to) && g_pl.core[0] && !core_send_start(by, g_pl.core)) { snprintf(m, sizeof m, "Sending the core to %s", by); popup_retroarch(&g_plcfg, m); }
            else popup_retroarch(&g_plcfg, "Could not send the core");
            return;
        }
        if (!strcmp(ans, "need_rom")) { logf_("play: %s asks for the game", by);                                      /* same rules: our invited friend, our live session, the game of this session */
            if (pl_hosting() && g_pl.to[0] && !strcmp(by, g_pl.to) && g_pl.rom[0] && !rom_send_start(by, g_pl.rom)) { snprintf(m, sizeof m, "Sending the game to %s", by); popup_retroarch(&g_plcfg, m); }
            else popup_retroarch(&g_plcfg, "Could not send the game");
            return;
        }
        snprintf(m, sizeof m, !strcmp(ans, "accept") ? "%s is joining" : "%s said no", by); popup_retroarch(&g_plcfg, m); return;
    }
    if (strcmp(t, "play_invite") || !iid[0] || strlen(line) >= sizeof g_inv[0].line) return;
    pl_inv_expire(); int known = 0; for (int i = 0; i < PL_MAXINV; i++) if (g_inv[i].iid[0] && !strcmp(g_inv[i].iid, iid)) known = 1;      /* the same invitation again: the host's details arrived */
    pl_inv_drop(iid);
    int slot = -1; for (int i = 0; i < PL_MAXINV; i++) if (!g_inv[i].iid[0]) { slot = i; break; }
    if (slot < 0) slot = 0;                                                  /* full: the oldest slot is replaced */
    snprintf(g_inv[slot].iid, sizeof g_inv[slot].iid, "%s", iid); snprintf(g_inv[slot].line, sizeof g_inv[slot].line, "%s", line); g_inv[slot].at = time(NULL);
    char from[40] = "", game[128] = ""; jstr(line, "from", from, sizeof from); jstr(line, "game", game, sizeof game);
    if (known) return;
    Cfg c; cfg_load(&c); notify_as(&c, "GAME INVITE", from, game);
}
static void play_app_attached(App *a) { pl_inv_expire(); for (int i = 0; i < PL_MAXINV; i++) if (g_inv[i].iid[0]) app_send(a, g_inv[i].line); }
static void pl_send_invite(const PlEntry *e, int relay) {                  /* relay: 0 direct, 1 relay, 2 LAN (the entry then carries our own Wi-Fi address), 3: no way in yet ("wait") */
    int kind = relay; relay = kind == 1;                  /* host: ask the server to pass the invitation on */
    if (!g_pl.to[0]) return;
    if (!g_conn || !g_authed) { pl_fail("not connected to the server"); return; }
    if (kind != 3 && g_pl.iid[0]) {                       /* the friend already has the invitation (sent at once): now give them the way in */
        char ei[40], ea[100], l[400]; jesc_buf(ei, sizeof ei, g_pl.iid); jesc_buf(ea, sizeof ea, relay ? e->mitm_ip : e->ip);
        snprintf(l, sizeof l, "{\"t\":\"play_details\",\"iid\":\"%s\",\"mode\":\"%s\",\"addr\":\"%s\",\"port\":%lld,\"session\":\"%s\"}", ei, kind == 2 ? "lan" : relay ? "relay" : "direct", ea,
            relay ? (e->mitm_port ? e->mitm_port : 55435) : (e->port ? e->port : 55435), relay ? e->session : "");
        ws_send(g_conn, 1, l, strlen(l)); return;
    }
    char sha[65] = "", cp[320]; snprintf(cp, sizeof cp, "%s/RetroArch/.retroarch/cores/%s", xroot(), g_pl.core); pl_sha_file(cp, sha);
    char eg[200], es[60], ec[140], en[40], ea[100], et[60], er[28]; jesc_buf(er, sizeof er, pl_ra_version()); jesc_buf(eg, sizeof eg, g_pl.game); jesc_buf(es, sizeof es, g_pl.system); jesc_buf(ec, sizeof ec, g_pl.core);
    jesc_buf(en, sizeof en, g_pl.nick); jesc_buf(ea, sizeof ea, kind == 3 ? "" : relay ? e->mitm_ip : e->ip); jesc_buf(et, sizeof et, g_pl.to);
    char l[960]; snprintf(l, sizeof l, "{\"t\":\"play_invite\",\"to\":\"%s\",\"game\":\"%s\",\"system\":\"%s\",\"core\":\"%s\",\"core_sha\":\"%s\",\"mode\":\"%s\",\"addr\":\"%s\",\"port\":%lld,\"session\":\"%s\",\"nick\":\"%s\",\"ra\":\"%s\"}",
        et, eg, es, ec, sha, kind == 3 ? "wait" : kind == 2 ? "lan" : relay ? "relay" : "direct", ea, kind == 3 ? 0 : relay ? (e->mitm_port ? e->mitm_port : 55435) : (e->port ? e->port : 55435), relay && kind != 3 ? e->session : "", en, er);
    ws_send(g_conn, 1, l, strlen(l));
}

/* ---------- events to the app ---------- */
static void pl_send_status(const char *state) { char l[120]; snprintf(l, sizeof l, "{\"t\":\"play_status\",\"state\":\"%s\"}", state); apps_broadcast(l); }
static void pl_fail(const char *why) {
    popup_retroarch(&g_plcfg, why);
    char l[200], ew[120]; jesc_buf(ew, sizeof ew, why); snprintf(l, sizeof l, "{\"t\":\"play_error\",\"msg\":\"%s\"}", ew);
    apps_broadcast(l); logf_("play: failed: %s", why);
    if (g_pl.iid[0] && g_conn && g_authed && pl_hosting()) { char ci[40], cl[120]; jesc_buf(ci, sizeof ci, g_pl.iid); snprintf(cl, sizeof cl, "{\"t\":\"play_cancel\",\"iid\":\"%s\"}", ci); ws_send(g_conn, 1, cl, strlen(cl)); }   /* the friend's invitation goes away */
    g_pl.st = PL_IDLE;
}
static void pl_go_relay(const Cfg *cfg) {                                  /* restart the host in relay mode */
    char args[64]; snprintf(args, sizeof args, "-H");
    if (pl_write_run(args, 1) || pl_start(cfg)) { pl_fail("cannot start the relay"); return; }
    g_pl.st = PL_WAIT_RELAY; g_pl.t0 = mono_ms(); g_pl.next_poll = g_pl.t0 + PL_POLL_MS; g_pl.seen_unconn = 0;
    logf_("play: direct host not reachable, restarted through the relay"); pl_send_status("trying_relay");
}

/* Cores that emulate two machines joined by a link cable inside ONE core: over Netplay the host plays machine 1 and the guest machine 2. Each player must
 * hear (and where the core can, see) their own machine, and the cable must be on, otherwise the game's 2 player / link menu cannot be used. */
typedef struct { const char *core, *dir, *base, *k[3], *v[3][2]; } PlLink;            /* v[n][0] = value for player 1, [1] = for player 2 */
static const PlLink g_pllink[] = {
    { "tgbdual_libretro.so",  "TGB Dual", "tgbdual",  { "tgbdual_gblink_enable", "tgbdual_single_screen_mp", "tgbdual_audio_output" },
      { { "enabled", "enabled" }, { "player 1 only", "player 2 only" }, { "Game Boy #1", "Game Boy #2" } } },
    { "sameduck_libretro.so", "SameDuck", "sameduck", { "sameduck_link", "sameduck_audio_output", NULL },
      { { "enabled", "enabled" }, { "Mega Duck #1", "Mega Duck #2" }, { NULL, NULL } } },
};
static void pl_link_options(const char *core, int player) {
    const PlLink *L = NULL; for (size_t q = 0; q < sizeof g_pllink / sizeof g_pllink[0]; q++) if (!strcmp(core, g_pllink[q].core)) L = &g_pllink[q];
    if (!L) return;
    char path[420], tmp[430]; snprintf(path, sizeof path, "%s/Saves/CurrentProfile/config/%s/%s.opt", xroot(), L->dir, L->dir); snprintf(tmp, sizeof tmp, "%s.new", path);
    char buf[4096] = ""; FILE *f = fopen(path, "r"); size_t n = 0; if (f) { n = fread(buf, 1, sizeof buf - 1, f); fclose(f); } buf[n] = 0;
    FILE *o = fopen(tmp, "w"); if (!o) return;
    int done[3] = { 0, 0, 0 };
    for (char *line = strtok(buf, "\n"); line; line = strtok(NULL, "\n")) {
        int hit = 0;
        for (int i = 0; i < 3 && L->k[i]; i++) if (!strncmp(line, L->k[i], strlen(L->k[i])) && line[strlen(L->k[i])] == ' ') { fprintf(o, "%s = \"%s\"\n", L->k[i], L->v[i][player == 2]); done[i] = 1; hit = 1; }
        if (!hit) fprintf(o, "%s\n", line);
    }
    for (int i = 0; i < 3 && L->k[i]; i++) if (!done[i]) fprintf(o, "%s = \"%s\"\n", L->k[i], L->v[i][player == 2]);
    if (fclose(o) == 0) rename(tmp, path); else unlink(tmp);
}

static void play_host(const Cfg *cfg, const char *rom, const char *core, int relay, int lan, const char *to, const char *game, const char *system) {
    if (g_pl.st != PL_IDLE && g_pl.st != PL_READY) { pl_fail("already busy"); return; }
    if (!pl_rom_ok(rom)) { pl_fail("game not found"); return; }
    if (!pl_core_ok(core)) { pl_fail("core not installed"); return; }
    uint8_t r[3]; if (!rnd_bytes(r, 3)) { pl_fail("no randomness"); return; }
    memset(&g_pl, 0, sizeof g_pl);
    snprintf(g_pl.rom, sizeof g_pl.rom, "%s", rom); snprintf(g_pl.core, sizeof g_pl.core, "%s", core);
    snprintf(g_pl.nick, sizeof g_pl.nick, "mc%02x%02x%02x", r[0], r[1], r[2]); g_pl.relay_forced = relay;
    snprintf(g_pl.to, sizeof g_pl.to, "%s", to); snprintf(g_pl.peer, sizeof g_pl.peer, "%s", to); snprintf(g_pl.game, sizeof g_pl.game, "%s", game); snprintf(g_pl.system, sizeof g_pl.system, "%s", system);
    g_pl.lan = lan; pl_link_options(core, 1);
    if (lan) {                                                              /* same Wi-Fi: no router test, no relay, no lobby: invite at once */
        struct in_addr ip, mask; if (!pl_lan_ip(&ip, &mask)) { pl_fail("no Wi-Fi address"); return; }
        if (pl_write_run("-H", 0) || pl_start(cfg)) { pl_fail("cannot start the game"); return; }
        PlEntry e; memset(&e, 0, sizeof e); e.found = 1; e.connectable = 1; e.port = 55435; snprintf(e.ip, sizeof e.ip, "%s", inet_ntoa(ip));
        char l[220]; snprintf(l, sizeof l, "{\"t\":\"play_ready\",\"mode\":\"lan\",\"addr\":\"%s\",\"port\":55435,\"nick\":\"%s\"}", e.ip, g_pl.nick); apps_broadcast(l);
        g_pl.st = PL_READY; logf_("play: host ready (lan %s)", e.ip); pl_send_invite(&e, 2); return;
    }
    g_pl.st = relay ? PL_WAIT_RELAY : PL_WAIT_DIRECT; { PlEntry none; memset(&none, 0, sizeof none); pl_send_invite(&none, 3); if (g_pl.st == PL_IDLE) return; }     /* the friend sees the invitation at once, "getting ready" */
    if (relay) { pl_go_relay(cfg); return; }
    if (pl_write_run("-H", 0) || pl_start(cfg)) { pl_fail("cannot start the game"); return; }
    g_pl.st = PL_WAIT_DIRECT; g_pl.t0 = mono_ms(); g_pl.next_poll = g_pl.t0 + PL_POLL_MS;
    pl_send_status("starting");
}

static void play_join_ex(const Cfg *cfg, const char *rom, const char *core, const char *mode, const char *addr, long long port, const char *session, const char *iid, const char *corepath) {
    if (g_pl.st != PL_IDLE && g_pl.st != PL_READY) { pl_fail("already busy"); return; }
    int relay = !strcmp(mode, "relay");
    if (!pl_rom_ok(rom)) { pl_fail("game not found"); return; }
    if (!corepath && !pl_core_ok(core)) { pl_fail("core not installed"); return; }
    if (!pl_addr_ok(addr) || !pl_port_ok(port) || (relay && !pl_sess_ok(session)) || (!relay && strcmp(mode, "direct") && strcmp(mode, "lan"))) { pl_fail("bad invitation"); return; }
    if (!strcmp(mode, "lan") && !pl_same_net(addr)) { pl_fail("not on the same network as the host"); return; }
    char host_name[40] = ""; for (int i = 0; i < PL_MAXINV; i++) if (iid[0] && g_inv[i].iid[0] && !strcmp(g_inv[i].iid, iid)) jstr(g_inv[i].line, "from", host_name, sizeof host_name);
    memset(&g_pl, 0, sizeof g_pl); snprintf(g_pl.peer, sizeof g_pl.peer, "%s", host_name); g_pl.lan = !strcmp(mode, "lan"); snprintf(g_corepath, sizeof g_corepath, "%s", corepath ? corepath : "");
    snprintf(g_pl.rom, sizeof g_pl.rom, "%s", rom); snprintf(g_pl.core, sizeof g_pl.core, "%s", core); snprintf(g_pl.nick, sizeof g_pl.nick, "mcj%05d", (int)(mono_ms() % 100000));
    char args[260]; pl_link_options(core, 2);
    if (relay) snprintf(args, sizeof args, "-C %s --port=%lld --mitm-session=%s", addr, port, session);
    else snprintf(args, sizeof args, "-C %s --port=%lld", addr, port);
    if (pl_write_run(args, 0) || pl_start(cfg)) { pl_fail("cannot start the game"); return; }
    g_pl.st = PL_JOINING; g_pl.t0 = mono_ms(); pl_send_status("joining"); pl_rtt_probe(relay ? "relay" : "host", addr, port);
    if (iid[0] && g_conn && g_authed) {                                       /* tell the host we are on our way */
        char ei[40], l[120]; jesc_buf(ei, sizeof ei, iid); snprintf(l, sizeof l, "{\"t\":\"play_reply\",\"iid\":\"%s\",\"answer\":\"accept\"}", ei); ws_send(g_conn, 1, l, strlen(l)); pl_inv_drop(iid);
    }
}

static void play_join(const Cfg *cfg, const char *rom, const char *core, const char *mode, const char *addr, long long port, const char *session, const char *iid) {
    if (g_cw.on) g_cw.on = 0; pl_core_cleanup(); play_join_ex(cfg, rom, core, mode, addr, port, session, iid, NULL);
}

/* ---- getting the core of the host (only when ours is missing or different; the user pressed the button) ---- */
static void pl_cw_fail(const char *why) { g_cw.on = 0; pl_fail(why); }
static int core_offer_ok(const char *from, const char *name, const char *sha, long long size, char *dir, size_t cap) {
    if (g_cw.on) logf_("play: core offer from %s: %s %lld bytes", from, name, size);
    if (!g_cw.on || strcmp(from, g_cw.from) || strcmp(name, g_cw.core) || strlen(sha) != 64 || strcmp(sha, g_cw.sha) || size <= 0 || size > 16 * 1024 * 1024) return 0;
    snprintf(dir, cap, "%s", g_cw.dir); return 1;
}
static void core_received(const char *path) {
    if (!g_cw.on) return;
    if (!path) { pl_cw_fail("could not get the core"); return; }
    cfg_load(&g_plcfg); g_cw.on = 0;
    play_join_ex(&g_plcfg, g_cw.rom, g_cw.core, g_cw.mode, g_cw.addr, g_cw.port, g_cw.session, g_cw.iid, path);
}
static void play_getcore(const char *iid, const char *rom) {
    pl_inv_expire(); const PlInv *iv = NULL; for (int i = 0; i < PL_MAXINV; i++) if (g_inv[i].iid[0] && !strcmp(g_inv[i].iid, iid)) iv = &g_inv[i];
    if (!iv) { pl_fail("that invitation is gone"); return; }
    if (g_pl.st != PL_IDLE && g_pl.st != PL_READY) { pl_fail("already busy"); return; }
    if (!pl_rom_ok(rom)) { pl_fail("game not found"); return; }
    if (!g_conn || !g_authed) { pl_fail("not connected to the server"); return; }
    memset(&g_cw, 0, sizeof g_cw);
    jstr(iv->line, "from", g_cw.from, sizeof g_cw.from); jstr(iv->line, "core", g_cw.core, sizeof g_cw.core); jstr(iv->line, "core_sha", g_cw.sha, sizeof g_cw.sha);
    jstr(iv->line, "mode", g_cw.mode, sizeof g_cw.mode); jstr(iv->line, "addr", g_cw.addr, sizeof g_cw.addr); jstr(iv->line, "session", g_cw.session, sizeof g_cw.session); jint(iv->line, "port", &g_cw.port);
    size_t cl = strlen(g_cw.core);
    if (!g_cw.from[0] || cl < 13 || strcmp(g_cw.core + cl - 12, "_libretro.so") || !name_ok(g_cw.core) || strlen(g_cw.sha) != 64) { memset(&g_cw, 0, sizeof g_cw); pl_fail("bad invitation"); return; }
    for (const char *c = iid; *c; c++) if (!isalnum((unsigned char)*c) && *c != '-' && *c != '_') { memset(&g_cw, 0, sizeof g_cw); pl_fail("bad invitation"); return; }
    snprintf(g_cw.iid, sizeof g_cw.iid, "%s", iid); snprintf(g_cw.rom, sizeof g_cw.rom, "%s", rom);
    pl_core_cleanup(); char b[380]; snprintf(b, sizeof b, "%s/play", g_dir); mkdir(b, 0700); snprintf(b, sizeof b, "%s/play/cores", g_dir); mkdir(b, 0700);
    snprintf(g_cw.dir, sizeof g_cw.dir, "%s/play/cores/%s", g_dir, iid); mkdir(g_cw.dir, 0700);
    g_cw.on = 1; g_cw.t0 = mono_ms();
    char ei[60], l[160]; jesc_buf(ei, sizeof ei, iid); snprintf(l, sizeof l, "{\"t\":\"play_reply\",\"iid\":\"%s\",\"answer\":\"need_core\"}", ei); ws_send(g_conn, 1, l, strlen(l));
    pl_send_status("getting_core");
}

/* ---- getting the game of the host (only when we do not have it; the user pressed the button) ---- */
static int rom_offer_ok(const char *from, const char *name, long long size, char *dir, size_t cap) {
    if (!g_rw.on || strcmp(from, g_rw.from) || size <= 0 || size > ROM_SHARE_MAX) return 0;
    size_t gl = strlen(g_rw.game); if (strncasecmp(name, g_rw.game, gl) || name[gl] != '.') return 0;        /* <game>.<extension>: the one we were invited to */
    snprintf(dir, cap, "%s", g_rw.dir); return 1;
}
static void rom_received(const char *path) {
    if (!g_rw.on) return;
    char iid[40]; snprintf(iid, sizeof iid, "%s", g_rw.iid); g_rw.on = 0;
    if (!path) { pl_fail("could not get the game"); return; }
    char l[120], ei[60]; jesc_buf(ei, sizeof ei, iid); snprintf(l, sizeof l, "{\"t\":\"play_rom_ready\",\"iid\":\"%s\"}", ei); apps_broadcast(l);
}
static void play_getrom(const char *iid) {
    pl_inv_expire(); const PlInv *iv = NULL; for (int i = 0; i < PL_MAXINV; i++) if (g_inv[i].iid[0] && !strcmp(g_inv[i].iid, iid)) iv = &g_inv[i];
    if (!iv) { pl_fail("that invitation is gone"); return; }
    if (g_pl.st != PL_IDLE && g_pl.st != PL_READY) { pl_fail("already busy"); return; }
    if (!g_conn || !g_authed) { pl_fail("not connected to the server"); return; }
    memset(&g_rw, 0, sizeof g_rw);
    jstr(iv->line, "from", g_rw.from, sizeof g_rw.from); jstr(iv->line, "game", g_rw.game, sizeof g_rw.game); jstr(iv->line, "system", g_rw.system, sizeof g_rw.system);
    if (!g_rw.from[0] || !g_rw.game[0] || !g_rw.system[0] || !pl_text_ok(g_rw.game, 128) || !pl_text_ok(g_rw.system, 40) || strpbrk(g_rw.game, "/\\") || strpbrk(g_rw.system, "/\\") || g_rw.system[0] == '.' || g_rw.game[0] == '.' || strstr(g_rw.system, "..")) { memset(&g_rw, 0, sizeof g_rw); pl_fail("bad invitation"); return; }
    for (const char *c = iid; *c; c++) if (!isalnum((unsigned char)*c) && *c != '-' && *c != '_') { memset(&g_rw, 0, sizeof g_rw); pl_fail("bad invitation"); return; }
    snprintf(g_rw.dir, sizeof g_rw.dir, "%s/Roms/%s", xroot(), g_rw.system); mkdir(g_rw.dir, 0755);
    struct stat sb; if (stat(g_rw.dir, &sb) || !S_ISDIR(sb.st_mode)) { memset(&g_rw, 0, sizeof g_rw); pl_fail("cannot store the game"); return; }
    snprintf(g_rw.iid, sizeof g_rw.iid, "%s", iid); g_rw.on = 1; g_rw.t0 = mono_ms();
    char ei[60], l[160]; jesc_buf(ei, sizeof ei, iid); snprintf(l, sizeof l, "{\"t\":\"play_reply\",\"iid\":\"%s\",\"answer\":\"need_rom\"}", ei); ws_send(g_conn, 1, l, strlen(l));
    pl_send_status("getting_game");
}

static void play_stop(void) {
    g_cw.on = 0; g_rw.on = 0;
    if (g_pl.st == PL_IDLE) return;
    if (g_pl.fpid > 0) { kill(g_pl.fpid, SIGKILL); waitpid(g_pl.fpid, NULL, 0); g_pl.fpid = 0; }
    if (g_pl.st != PL_READY && g_pl.st != PL_JOINING) pl_kill_ra();
    g_pl.st = PL_IDLE; pl_send_status("stopped");
}

static void pl_ready(const PlEntry *e, int relay) {
    char l[420], ip[100], se[60], ni[40]; jesc_buf(ni, sizeof ni, g_pl.nick);
    if (relay) { jesc_buf(ip, sizeof ip, e->mitm_ip); jesc_buf(se, sizeof se, e->session);
        snprintf(l, sizeof l, "{\"t\":\"play_ready\",\"mode\":\"relay\",\"addr\":\"%s\",\"port\":%lld,\"session\":\"%s\",\"nick\":\"%s\"}", ip, e->mitm_port ? e->mitm_port : 55435, se, ni); }
    else { jesc_buf(ip, sizeof ip, e->ip);
        snprintf(l, sizeof l, "{\"t\":\"play_ready\",\"mode\":\"direct\",\"addr\":\"%s\",\"port\":%lld,\"nick\":\"%s\"}", ip, e->port ? e->port : 55435, ni); }
    apps_broadcast(l); g_pl.st = PL_READY; logf_("play: host ready (%s)", relay ? "relay" : "direct"); pl_send_invite(e, relay);
    if (relay) pl_rtt_probe("relay", e->mitm_ip, e->mitm_port ? e->mitm_port : 55435);
    if (g_pl.to[0]) { char m[100]; snprintf(m, sizeof m, "Invitation sent to %s", g_pl.to); popup_retroarch(&g_plcfg, m); }
}

static void play_tick(void) {
    const Cfg *cfg = &g_plcfg;
    if (g_cw.on && mono_ms() - g_cw.t0 > 90000) pl_cw_fail("the core did not arrive");
    if (g_rw.on && mono_ms() - g_rw.t0 > 180000) { g_rw.on = 0; pl_fail("the game did not arrive"); }
    if (g_corepath[0] && g_pl.st == PL_JOINING && mono_ms() - g_pl.t0 > 45000 && !getenv("MIYCHAT_PLAY_TEST") && !retroarch_running(&g_plcfg)) { pl_core_cleanup(); g_pl.st = PL_IDLE; }   /* the game is over: the borrowed core goes */
    if (g_pl.st != PL_WAIT_DIRECT && g_pl.st != PL_WAIT_RELAY) return;
    int relay = g_pl.st == PL_WAIT_RELAY; long long now = mono_ms();
    if (g_pl.fpid > 0) {
        int status; pid_t w = waitpid(g_pl.fpid, &status, WNOHANG);
        if (w == g_pl.fpid) {
            g_pl.fpid = 0;
            if (WIFEXITED(status) && !WEXITSTATUS(status)) {
                FILE *f = fopen(g_pl.fout, "r"); PlEntry e; memset(&e, 0, sizeof e);
                if (f) { char *b = malloc(1 << 20); if (b) { size_t n = fread(b, 1, (1 << 20) - 1, f); b[n] = 0; pl_find_entry(b, g_pl.nick, &e); memset(b, 0, n); free(b); } fclose(f); }
                unlink(g_pl.fout);
                if (e.found && !relay) {
                    if (e.connectable) { pl_ready(&e, 0); return; }
                    if (++g_pl.seen_unconn >= 2) { pl_go_relay(cfg); return; }       /* the lobby's reachability check can lag one poll */
                } else if (e.found && relay && e.session[0]) { pl_ready(&e, 1); return; }
            } else unlink(g_pl.fout);
        } else if (now - g_pl.t0 > 60000) { kill(g_pl.fpid, SIGKILL); }
    }
    if (g_pl.st == PL_WAIT_DIRECT && now - g_pl.t0 > PL_DIRECT_WAIT_MS) { pl_go_relay(cfg); return; }
    if (g_pl.st == PL_WAIT_RELAY && now - g_pl.t0 > PL_RELAY_WAIT_MS) { pl_kill_ra(); pl_fail("could not reach the relay"); return; }
    if (g_pl.fpid == 0 && now >= g_pl.next_poll) { pl_fetch_start(); g_pl.next_poll = now + PL_POLL_MS; }
}

static void play_app(App *a, const char *line) {
    cfg_load(&g_plcfg); const Cfg *cfg = &g_plcfg;
    char t[24] = "", rom[420] = "", core[100] = "", mode[12] = "", addr[96] = "", sess[48] = "", to[40] = "", game[128] = "", system[40] = "", iid[40] = ""; long long port = 0, relay = 0, lan = 0;
    jstr(line, "t", t, sizeof t); jstr(line, "rom", rom, sizeof rom); jstr(line, "core", core, sizeof core);
    jstr(line, "mode", mode, sizeof mode); jstr(line, "addr", addr, sizeof addr); jstr(line, "session", sess, sizeof sess);
    jint(line, "port", &port); jint(line, "relay", &relay); jint(line, "lan", &lan); jstr(line, "to", to, sizeof to); jstr(line, "game", game, sizeof game); jstr(line, "system", system, sizeof system); jstr(line, "iid", iid, sizeof iid);
    if (!strcmp(t, "play_host")) play_host(cfg, rom, core, (int)relay, (int)lan, to, game, system);
    else if (!strcmp(t, "play_join")) play_join(cfg, rom, core, mode, addr, port, sess, iid);
    else if (!strcmp(t, "play_getcore")) play_getcore(iid, rom);
    else if (!strcmp(t, "play_getrom")) play_getrom(iid);
    else if (!strcmp(t, "play_check")) {                                     /* is the invited core here, and the same build as the host's? */
        char want[70] = "", have[65] = "", state[10] = "ok"; jstr(line, "core_sha", want, sizeof want);
        if (!pl_core_ok(core)) strcpy(state, "missing");
        else if (want[0]) { char cp[320]; snprintf(cp, sizeof cp, "%s/RetroArch/.retroarch/cores/%s", xroot(), core); if (!pl_sha_file(cp, have) || strcmp(have, want)) strcpy(state, "differs"); }
        char l[240], ei[40]; jesc_buf(ei, sizeof ei, iid); snprintf(l, sizeof l, "{\"t\":\"play_checked\",\"iid\":\"%s\",\"core\":\"%s\",\"ra\":\"%s\"}", ei, state, pl_ra_version()); app_send(a, l);
    }
    else if (!strcmp(t, "play_stop")) play_stop();
    else if (!strcmp(t, "play_decline")) {                                   /* the player said no: the server tells the host */
        if (g_conn && g_authed && iid[0]) { char ei[40], l[120]; jesc_buf(ei, sizeof ei, iid); snprintf(l, sizeof l, "{\"t\":\"play_reply\",\"iid\":\"%s\",\"answer\":\"decline\"}", ei); ws_send(g_conn, 1, l, strlen(l)); }
        pl_inv_drop(iid);
    }
    else app_send(a, "{\"t\":\"error\",\"code\":\"unknown_command\",\"msg\":\"unknown command\"}");
}
