/* File transfer engine for msgd (included into msgd.c; single translation unit).
 *
 * Sending:  app -> file_send {to,path}  -> hash the file (in slices) -> file_offer to the server -> friend accepts ->
 *           both sides exchange X25519 keys through the server (file_sig) -> direct UDP (hole punching, our own small
 *           reliable protocol, every packet ChaCha20-Poly1305 sealed) -> if that fails the app may allow the server relay.
 * Receiving: server file_offer -> app (Accept with a folder / Decline) -> data arrives directly or from the relay ->
 *           SHA-256 checked against the offer -> renamed into place. Nothing touches the destination before the check.
 * Everything here is a non-blocking state machine driven by xfer_tick() from the poll loop. */
#include <limits.h>
#include <strings.h>
#include <sys/statvfs.h>
#include "mbedtls/sha256.h"
#include "../deps/monocypher/monocypher.h"

#define MAX_XF 6
#define XBLOCK 1024                    /* plaintext bytes per direct packet */
#define XWIN 128                       /* packets in flight */
#define RELAY_PLAIN 24000              /* plaintext bytes per relay chunk (+16 byte tag stays under the server's 32 KiB) */
#define RELAY_WIN 8
#define P2P_IDLE_MS 15000
#define PK_DATA 2
#define PK_ACK 3
#define PK_FIN 4
#define PK_FINACK 5
#define PK_HELLO 1

typedef enum { X_FREE = 0, X_HASHING, X_OFFERING, X_OFFERED_IN, X_SETUP, X_DIRECT, X_ASK_RELAY, X_RELAY_UP, X_RELAY_DOWN, X_LINGER } XState;

typedef struct {
    XState st; char xid[20]; int out, cid, kind;                           /* kind 1 = a RetroArch core, kind 2 = the game, both for a Play session (see play.h) */
    char peer[40], name[112]; long long size; char sha[65], my_sha[65];
    int relay_ok, consent, sent_offer; long long t_state, t_prog, last_rx;
    char src[400], part[400], dir[500], dest[620]; int mode;            /* mode 0 = refuse if exists, 1 = keep both, 2 = replace */
    int fd; long long hash_off; mbedtls_sha256_context sha_ctx;
    uint8_t sk[32], pk[32], peer_pk[32], k_tx[32], k_rx[32], k_relay[32]; int have_peer, keys, sent_k1;
    char peer_ip[48]; int peer_port; char peer_local[48];
    int us; struct sockaddr_in cand[2]; int ncand, locked; struct sockaddr_in addr; uint32_t hello_ctr, ack_ctr; long long hello_at;
    /* direct: sender */
    uint32_t nblocks, next_new, base; uint8_t *bm; long long *sent_at; int fin_sent; long long fin_at; int rto; int srtt;
    /* direct: receiver */
    uint32_t next_exp; long long ack_at; int unacked; int done_ok, done_bad;
    /* relay */
    uint32_t nchunks, rnext, rinflight, rack; int relay_started; uint8_t *rbm;
} Xf;
static Xf g_xf[MAX_XF];
static int core_offer_ok(const char *from, const char *name, const char *sha, long long size, char *dir, size_t cap);   /* play.h: are we waiting for exactly this core? */
static void core_received(const char *path);                                                                              /* play.h: it arrived (path) or did not (NULL) */
static int core_elf_ok(const char *path);
static int rom_offer_ok(const char *from, const char *name, long long size, char *dir, size_t cap);   /* play.h: are we waiting for exactly this game? */
static void rom_received(const char *path);                                                             /* play.h: it arrived (path) or did not (NULL) */
static int g_xseq = 0;

#ifdef XFER_TEST
static int xtest_drop(void) { const char *d = getenv("MIYCHAT_XFER_DROP"); return d && (rand() % 100) < atoi(d); }
#endif

/* ---------- small helpers ---------- */
static const char *xroot(void) { const char *r = getenv("MIYCHAT_ROOT"); return r && *r ? r : "/mnt/SDCARD"; }
static void hexs(const uint8_t *b, int n, char *out) { static const char *H = "0123456789abcdef"; for (int i = 0; i < n; i++) { out[2 * i] = H[b[i] >> 4]; out[2 * i + 1] = H[b[i] & 15]; } out[2 * n] = 0; }
static int unhexs(const char *h, uint8_t *out, int n) { for (int i = 0; i < n; i++) { int a = hexv(h[2 * i]), b = a < 0 ? -1 : hexv(h[2 * i + 1]); if (b < 0) return 0; out[i] = (uint8_t)(a * 16 + b); } return 1; }
static int rnd_bytes(uint8_t *b, size_t n) {                                /* 1 = filled with random bytes; 0 = could not: never fall back to predictable keys */
    FILE *u = fopen("/dev/urandom", "r"); if (!u) return 0;
    int ok = fread(b, 1, n, u) == n; fclose(u); if (!ok) memset(b, 0, n); return ok;
}
static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static uint32_t get32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

static int name_ok(const char *n) {
    size_t l = strlen(n); if (l < 1 || l > 100 || n[0] == ' ' || n[l - 1] == ' ' || n[0] == '.') return 0;
    for (const char *p = n; *p; p++) if ((unsigned char)*p < 32 || *p == 127 || strchr("/\\:*?\"<>|", *p)) return 0;
    return 1;
}

/* ---------- what may be sent: saves, save states and ROMs - and the content has to look like one ---------- */
#define OK_SAVE_EXTS " srm sav sa1 sa2 eep fla mcr mcd nvram rtc bsv dsv "
#define OK_ROM_EXTS " rom gba gb gbc nes fds sfc smc fig swc md gen smd bin gg sms pce sgx 32x a26 a78 lnx ws wsc ngp ngc nds n64 z64 v64 cue iso chd pbp zip col int vb "
static int ext_listed(const char *ext, const char *list) {              /* ext without the dot */
    char k[40]; size_t n = strlen(ext); if (!n || n > 12) return 0;
    k[0] = ' '; for (size_t i = 0; i < n; i++) k[i + 1] = (char)tolower((unsigned char)ext[i]); k[n + 1] = ' '; k[n + 2] = 0;
    return strstr(list, k) != NULL;
}
static int type_ok_name(const char *name) {
    const char *d = strrchr(name, '.'); if (!d || d == name) return 0; const char *e = d + 1;
    if (ext_listed(e, OK_SAVE_EXTS) || ext_listed(e, OK_ROM_EXTS)) return 1;
    if (!strncasecmp(e, "state", 5) || (strlen(e) == 3 && !strncasecmp(e, "st", 2) && isdigit((unsigned char)e[2]))) return 1;
    return 0;
}
/* a zip is fine only if everything inside looks like a ROM or save (read from its central directory) */
static int zip_content_ok(int fd, long long size) {
    uint8_t tail[66000]; long long n = size < (long long)sizeof tail ? size : (long long)sizeof tail;
    if (pread(fd, tail, n, size - n) != n) return 0;
    long long e = -1; for (long long i = n - 22; i >= 0; i--) if (tail[i] == 'P' && tail[i + 1] == 'K' && tail[i + 2] == 5 && tail[i + 3] == 6) { e = i; break; }
    if (e < 0) return 0;
    uint32_t count = tail[e + 10] | (tail[e + 11] << 8), cdsize = get32(tail + e + 12), cdoff = get32(tail + e + 16);
    if (cdsize > 4u * 1024 * 1024 || (long long)cdoff + cdsize > size || count == 0 || count > 20000) return 0;
    uint8_t *cd = malloc(cdsize); if (!cd) return 0;
    int ok = pread(fd, cd, cdsize, cdoff) == (ssize_t)cdsize; size_t p = 0; int files = 0;
    for (uint32_t i = 0; ok && i < count; i++) {
        if (p + 46 > cdsize || get32(cd + p) != 0x02014b50) { ok = 0; break; }
        size_t nl = cd[p + 28] | (cd[p + 29] << 8), xl = cd[p + 30] | (cd[p + 31] << 8), cl = cd[p + 32] | (cd[p + 33] << 8);
        if (p + 46 + nl + xl + cl > cdsize) { ok = 0; break; }
        char nm[300]; size_t m = nl < sizeof nm - 1 ? nl : sizeof nm - 1; memcpy(nm, cd + p + 46, m); nm[m] = 0;
        if (m && nm[m - 1] != '/') {                                       /* a file, not a folder entry */
            const char *d = strrchr(nm, '.'); const char *ext = d ? d + 1 : "";
            if (!d || !(ext_listed(ext, OK_ROM_EXTS) || ext_listed(ext, OK_SAVE_EXTS)) || ext_listed(ext, " zip ")) ok = 0;
            files++;
        }
        p += 46 + nl + xl + cl;
    }
    free(cd); return ok && files > 0;
}
/* 1 = fine, 0 = not what its name says (pictures, music, video, programs, documents renamed to a save/ROM name) */
static int content_ok(const char *path, const char *name) {
    int fd = open(path, O_RDONLY); if (fd < 0) return 0;
    struct stat st; if (fstat(fd, &st)) { close(fd); return 0; }
    uint8_t b[4096]; ssize_t n = pread(fd, b, sizeof b, 0); int ok = n >= 4;
    #define SIG(off, str, len) (n >= (off) + (len) && !memcmp(b + (off), str, len))
    if (ok && (SIG(0, "\x89PNG", 4) || SIG(0, "\xff\xd8\xff", 3) || SIG(0, "GIF8", 4) || SIG(0, "RIFF", 4) || SIG(0, "RIFX", 4) || SIG(0, "OggS", 4) || SIG(0, "fLaC", 4) || SIG(0, "ID3", 3) ||
        SIG(4, "ftyp", 4) || SIG(0, "\x1a\x45\xdf\xa3", 4) || SIG(0, "%PDF", 4) || SIG(0, "MZ", 2) || SIG(0, "\x7f""ELF", 4) || SIG(0, "II*\0", 4) || SIG(0, "MM\0*", 4) ||
        SIG(0, "MThd", 4) || SIG(0, "\0\0\1\xba", 4) || SIG(0, "\0\0\1\xb3", 4) || SIG(0, "wOFF", 4) || SIG(0, "{\\rtf", 5) || SIG(0, "<?xml", 5) || SIG(0, "<html", 5) || SIG(0, "<!DOC", 5) ||
        SIG(0, "7z\xbc\xaf", 4) || SIG(0, "Rar!", 4) || SIG(0, "\x1f\x8b", 2) || SIG(0, "BZh", 3) || SIG(0, "\xfd""7zXZ", 5) || SIG(0, "SQLite", 6) ||
        (n >= 6 && SIG(0, "BM", 2) && b[2] + (b[3] << 8) + (b[4] << 16) + ((uint32_t)b[5] << 24) == (uint32_t)st.st_size))) ok = 0;
    const char *d = strrchr(name, '.'); const char *ext = d ? d + 1 : "";
    int is_zip = n >= 4 && SIG(0, "PK\3\4", 4);
    if (ok && (is_zip || SIG(0, "PK\5\6", 4))) ok = !strcasecmp(ext, "zip") && zip_content_ok(fd, st.st_size);   /* a zip must be named .zip and hold only ROMs/saves */
    else if (ok && !strcasecmp(ext, "zip")) ok = 0;                                                      /* named .zip but not a zip */
    if (ok && !strcasecmp(ext, "cue")) { for (ssize_t i = 0; i < n; i++) if (!b[i]) { ok = 0; break; } }    /* a cue sheet is text */
    if (ok && !strcasecmp(ext, "chd")) ok = SIG(0, "MComprHD", 8);
    #undef SIG
    close(fd); return ok;
}
/* is path (already resolved) inside the SD root and not in a system or hidden folder? */
static int path_allowed(const char *real) {
    char root[PATH_MAX]; if (!realpath(xroot(), root)) return 0;
    size_t rl = strlen(root);
    if (strncmp(real, root, rl) || (real[rl] != '/' && real[rl] != 0)) return 0;
    const char *rest = real + rl; while (*rest == '/') rest++;
    char first[64]; size_t n = strcspn(rest, "/"); snprintf(first, sizeof first, "%.*s", (int)(n < 63 ? n : 63), rest);
    if (first[0] == '.') return 0;
    static const char *const bad[] = { "app", "miyoo", "retroarch", "emu", NULL };
    for (int i = 0; bad[i]; i++) if (!strcasecmp(first, bad[i])) return 0;
    return 1;
}

static Xf *xf_by_xid(const char *xid) { for (int i = 0; i < MAX_XF; i++) if (g_xf[i].st && !strcmp(g_xf[i].xid, xid)) return &g_xf[i]; return NULL; }
static Xf *xf_by_cid(int cid) { for (int i = 0; i < MAX_XF; i++) if (g_xf[i].st && g_xf[i].out && g_xf[i].cid == cid) return &g_xf[i]; return NULL; }
static Xf *xf_new(void) { for (int i = 0; i < MAX_XF; i++) if (!g_xf[i].st) { memset(&g_xf[i], 0, sizeof g_xf[i]); g_xf[i].fd = -1; g_xf[i].us = -1; return &g_xf[i]; } return NULL; }

static void xf_event(const char *fmt, ...) {
    char l[1500]; va_list ap; va_start(ap, fmt); vsnprintf(l, sizeof l, fmt, ap); va_end(ap); apps_broadcast(l);
}
static void ws_json(const char *fmt, ...) {
    char l[700]; va_list ap; va_start(ap, fmt); int n = vsnprintf(l, sizeof l, fmt, ap); va_end(ap);
    if (g_conn && g_authed && n > 0 && n < (int)sizeof l) ws_send(g_conn, 1, l, n);
}
static void xf_release(Xf *x) {
    if (x->fd >= 0) close(x->fd);
    if (x->us >= 0) close(x->us);
    free(x->bm); free(x->sent_at); free(x->rbm);
    crypto_wipe(x->sk, 32); crypto_wipe(x->k_tx, 32); crypto_wipe(x->k_rx, 32); crypto_wipe(x->k_relay, 32);
    memset(x, 0, sizeof *x); x->fd = -1; x->us = -1;
}
/* the transfer failed or was cancelled: tell the app, optionally the server, clean up */
static void xf_fail(Xf *x, const char *reason, int tell_server) {
    if (x->kind == 1 && !x->out) core_received(NULL);
    if (x->kind == 2 && !x->out) rom_received(NULL);
    char ex[40]; jesc_buf(ex, sizeof ex, x->xid);
    if (x->xid[0]) xf_event("{\"t\":\"file_failed\",\"xid\":\"%s\",\"cid\":%d,\"reason\":\"%s\",\"dir\":\"%s\"}", ex, x->cid, reason, x->out ? "out" : "in");
    else xf_event("{\"t\":\"file_failed\",\"cid\":%d,\"reason\":\"%s\",\"dir\":\"out\"}", x->cid, reason);
    if (tell_server && x->xid[0]) ws_json("{\"t\":\"file_cancel\",\"xid\":\"%s\"}", ex);
    if (!x->out && x->part[0]) unlink(x->part);
    logf_("transfer %s failed: %s", x->xid, reason);
    xf_release(x);
}
static void xf_progress(Xf *x, long long done, const char *mode, int force) {
    if (x->kind) return;                                                /* cores and borrowed games are an internal matter of Play: nothing shows in the file screens */
    long long now = mono_ms(); if (!force && now - x->t_prog < 250) return; x->t_prog = now;
    xf_event("{\"t\":\"file_progress\",\"xid\":\"%s\",\"cid\":%d,\"done\":%lld,\"total\":%lld,\"mode\":\"%s\",\"dir\":\"%s\"}", x->xid, x->cid, done, x->size, mode, x->out ? "out" : "in");
}

/* ---------- keys and sealed packets ---------- */
static void derive_keys(Xf *x) {
    uint8_t shared[32], in[32 + 20 + 64], h[64]; crypto_x25519(shared, x->sk, x->peer_pk);
    memcpy(in, shared, 32); size_t n = 32; size_t xl = strlen(x->xid); memcpy(in + n, x->xid, xl); n += xl;
    /* order the two public keys so both sides hash the same bytes */
    const uint8_t *a = x->out ? x->pk : x->peer_pk, *b = x->out ? x->peer_pk : x->pk; memcpy(in + n, a, 32); memcpy(in + n + 32, b, 32); n += 64;
    crypto_blake2b(h, 64, in, n);
    uint8_t *s2r = h, *r2s = h + 32;                        /* sender->receiver, receiver->sender */
    memcpy(x->k_tx, x->out ? s2r : r2s, 32); memcpy(x->k_rx, x->out ? r2s : s2r, 32);
    uint8_t in2[64 + 5]; memcpy(in2, h, 64); memcpy(in2 + 64, "relay", 5); crypto_blake2b(x->k_relay, 32, in2, sizeof in2);
    crypto_wipe(shared, 32); crypto_wipe(h, 64); crypto_wipe(in, sizeof in); x->keys = 1;
}
static void nonce_for(uint8_t nonce[24], int type, uint32_t seq) { memset(nonce, 0, 24); nonce[0] = type; put32(nonce + 1, seq); }
static int pkt_seal(Xf *x, int type, uint32_t seq, const uint8_t *pt, size_t n, uint8_t *out) {      /* returns packet length */
    uint8_t nonce[24]; nonce_for(nonce, type, seq);
    out[0] = type; put32(out + 1, seq);
    crypto_aead_lock(out + 5, out + 5 + n, x->k_tx, nonce, (const uint8_t *)x->xid, strlen(x->xid), pt, n);
    return (int)(5 + n + 16);
}
static int pkt_open(Xf *x, const uint8_t *in, size_t len, int *type, uint32_t *seq, uint8_t *pt) {      /* returns plaintext length or -1 */
    if (len < 21) return -1;
    uint8_t nonce[24]; *type = in[0]; *seq = get32(in + 1); nonce_for(nonce, *type, *seq); size_t n = len - 21;
    if (crypto_aead_unlock(pt, in + 5 + n, x->k_rx, nonce, (const uint8_t *)x->xid, strlen(x->xid), in + 5, n)) return -1;
    return (int)n;
}
static void udp_send(Xf *x, const uint8_t *p, int n, const struct sockaddr_in *to) {
#ifdef XFER_TEST
    if (xtest_drop()) return;
#endif
    sendto(x->us, p, n, 0, (const struct sockaddr *)to, sizeof *to);
}

/* ---------- destination, file names ---------- */
static int dest_dir_ok(const char *dir, char *real, size_t cap) {
    char root[PATH_MAX], dflt[PATH_MAX + 32]; if (!realpath(xroot(), root)) return 0;
    snprintf(dflt, sizeof dflt, "%s/Miychat Downloads", root);
    struct stat st; char t[400]; snprintf(t, sizeof t, "%s", dir);
    size_t tl = strlen(t); while (tl > 1 && t[tl - 1] == '/') t[--tl] = 0;
    if (!strcmp(t, dflt) && stat(t, &st)) mkdir(t, 0755);                 /* the one folder we may create ourselves */
    char r[PATH_MAX]; if (!realpath(t, r) || stat(r, &st) || !S_ISDIR(st.st_mode) || !path_allowed(r)) return 0;
    snprintf(real, cap, "%s", r); return 1;
}
static void split_ext(const char *name, char *base, size_t bc, char *ext, size_t ec) {
    const char *dot = strrchr(name, '.'); if (!dot || dot == name) { snprintf(base, bc, "%s", name); ext[0] = 0; return; }
    snprintf(base, bc, "%.*s", (int)(dot - name), name); snprintf(ext, ec, "%s", dot);
}
static int pick_dest(Xf *x) {                                            /* fills x->dest; 0 ok, -1 exists (mode 0) */
    snprintf(x->dest, sizeof x->dest, "%s/%s", x->dir, x->name); struct stat st;
    if (stat(x->dest, &st)) return 0;
    if (x->mode == 2) return 0;
    if (x->mode == 0) return -1;
    char base[110], ext[110]; split_ext(x->name, base, sizeof base, ext, sizeof ext);
    for (int i = 2; i < 1000; i++) { snprintf(x->dest, sizeof x->dest, "%s/%s (%d)%s", x->dir, base, i, ext); if (stat(x->dest, &st)) return 0; }
    return -1;
}
/* At commit time: take the final name atomically (O_EXCL), so a file that appeared since the offer is never overwritten by
   "Don't replace" / "Keep both". Works on FAT (no hard links needed); the empty claim is then replaced by the rename. Replace keeps plain rename. */
static int claim_dest(Xf *x) {
    char base[110], ext[110]; split_ext(x->name, base, sizeof base, ext, sizeof ext);
    for (int i = 1; i < 1000; i++) {
        if (i == 1) snprintf(x->dest, sizeof x->dest, "%s/%s", x->dir, x->name); else snprintf(x->dest, sizeof x->dest, "%s/%s (%d)%s", x->dir, base, i, ext);
        if (x->mode == 2) return 0;
        int fd = open(x->dest, O_WRONLY | O_CREAT | O_EXCL, 0644);
        if (fd >= 0) { close(fd); return 0; }
        if (errno != EEXIST) return -1;
        if (x->mode == 0) return -1;                                      /* the name is taken now: do not replace it */
    }
    return -1;
}

/* ---------- sending: hash, offer ---------- */
static void begin_send(App *a, char *line) {
    char to[40] = "", path[300] = "", real[PATH_MAX]; jstr(line, "to", to, sizeof to); jstr(line, "path", path, sizeof path);
    long long cid = 0; jint(line, "cid", &cid);
    #define FSEND_ERR(code) do { char l[200]; snprintf(l, sizeof l, "{\"t\":\"file_failed\",\"cid\":%lld,\"reason\":\"%s\",\"dir\":\"out\"}", cid, code); app_send(a, l); return; } while (0)
    if (!g_conn || !g_authed) FSEND_ERR("offline");
    struct stat st;
    if (!to[0] || !realpath(path, real) || stat(real, &st) || !S_ISREG(st.st_mode) || !path_allowed(real)) FSEND_ERR("bad_path");
    if (strlen(real) > 390) FSEND_ERR("bad_path");
    if (st.st_size <= 0) FSEND_ERR("empty");
    const char *nm = strrchr(real, '/'); nm = nm ? nm + 1 : real; if (!name_ok(nm)) FSEND_ERR("bad_name");
    if (!type_ok_name(nm)) FSEND_ERR("bad_type");
    if (!content_ok(real, nm)) FSEND_ERR("not_a_rom");
    Xf *x = xf_new(); if (!x) FSEND_ERR("busy");
    x->out = 1; x->cid = (int)cid ? (int)cid : ++g_xseq; snprintf(x->peer, sizeof x->peer, "%s", to); snprintf(x->name, sizeof x->name, "%s", nm);
    snprintf(x->src, sizeof x->src, "%s", real); x->size = st.st_size;
    x->fd = open(real, O_RDONLY); if (x->fd < 0) { xf_release(x); FSEND_ERR("read_error"); }
    mbedtls_sha256_init(&x->sha_ctx); mbedtls_sha256_starts(&x->sha_ctx, 0);
    x->st = X_HASHING; x->t_state = mono_ms();
    xf_event("{\"t\":\"file_queued\",\"cid\":%d,\"name\":\"%s\",\"size\":%lld,\"to\":\"%s\"}", x->cid, nm, x->size, to);
    #undef FSEND_ERR
}
/* a RetroArch core for this very session: a 32-bit ARM shared object, nothing else */
static int core_elf_ok(const char *path) {
    int fd = open(path, O_RDONLY); if (fd < 0) return 0; uint8_t h[20]; ssize_t n = pread(fd, h, sizeof h, 0); close(fd);
    return n == (ssize_t)sizeof h && !memcmp(h, "\x7f""ELF", 4) && h[4] == 1 && h[5] == 1 && h[16] == 3 && h[17] == 0 && h[18] == 40 && h[19] == 0;       /* ELF32, little endian, ET_DYN, EM_ARM */
}
static int core_send_start(const char *to, const char *core) {              /* host: send the core of this session to the friend who asked */
    char path[420]; snprintf(path, sizeof path, "%s/RetroArch/.retroarch/cores/%s", xroot(), core);
    struct stat st; if (!g_conn || !g_authed || stat(path, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > 16 * 1024 * 1024 || !name_ok(core) || !core_elf_ok(path)) return -1;
    Xf *x = xf_new(); if (!x) return -1;
    x->out = 1; x->kind = 1; x->cid = ++g_xseq; snprintf(x->peer, sizeof x->peer, "%s", to); snprintf(x->name, sizeof x->name, "%s", core);
    snprintf(x->src, sizeof x->src, "%s", path); x->size = st.st_size;
    x->fd = open(path, O_RDONLY); if (x->fd < 0) { xf_release(x); return -1; }
    mbedtls_sha256_init(&x->sha_ctx); mbedtls_sha256_starts(&x->sha_ctx, 0); x->st = X_HASHING; x->t_state = mono_ms();
    return 0;
}
#define ROM_SHARE_MAX (64LL * 1024 * 1024)
static int rom_send_start(const char *to, const char *path) {             /* host: send the game of this session to the friend who asked (a ROM inside Roms/, nothing else) */
    char real[PATH_MAX]; struct stat st;
    if (!g_conn || !g_authed || !realpath(path, real) || stat(real, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > ROM_SHARE_MAX || !path_allowed(real) || strlen(real) > 390) return -1;
    const char *nm = strrchr(real, '/'); nm = nm ? nm + 1 : real;
    if (!name_ok(nm) || !type_ok_name(nm) || !content_ok(real, nm)) return -1;
    Xf *x = xf_new(); if (!x) return -1;
    x->out = 1; x->kind = 2; x->cid = ++g_xseq; snprintf(x->peer, sizeof x->peer, "%s", to); snprintf(x->name, sizeof x->name, "%s", nm);
    snprintf(x->src, sizeof x->src, "%s", real); x->size = st.st_size;
    x->fd = open(real, O_RDONLY); if (x->fd < 0) { xf_release(x); return -1; }
    mbedtls_sha256_init(&x->sha_ctx); mbedtls_sha256_starts(&x->sha_ctx, 0); x->st = X_HASHING; x->t_state = mono_ms();
    return 0;
}
static void hash_slice(Xf *x) {                                          /* hash up to 256 KB of the source file per tick */
    uint8_t buf[16384]; int budget = 16;
    while (budget-- > 0 && x->hash_off < x->size) {
        ssize_t n = pread(x->fd, buf, sizeof buf, x->hash_off);
        if (n <= 0) { xf_fail(x, "read_error", 0); return; }
        if (x->hash_off + n > x->size) n = (ssize_t)(x->size - x->hash_off);
        mbedtls_sha256_update(&x->sha_ctx, buf, n); x->hash_off += n;
    }
    if (x->hash_off >= x->size) {
        uint8_t h[32]; mbedtls_sha256_finish(&x->sha_ctx, h); hexs(h, 32, x->my_sha);
        char en[240]; jesc_buf(en, sizeof en, x->name);
        ws_json("{\"t\":\"file_offer\",\"to\":\"%s\",\"name\":\"%s\",\"size\":%lld,\"sha256\":\"%s\",\"cid\":%d}", x->peer, en, x->size, x->my_sha, x->cid);
        x->st = X_OFFERING; x->t_state = mono_ms();
    }
}

/* ---------- key exchange + direct setup ---------- */
static void local_ip(char *out, size_t cap) {
#ifdef XFER_TEST
    const char *t = getenv("MIYCHAT_LOCAL_IP"); if (t) { snprintf(out, cap, "%s", t); return; }
#endif
    snprintf(out, cap, "127.0.0.1");
    int s = socket(AF_INET, SOCK_DGRAM, 0); if (s < 0) return;
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(53) }; inet_pton(AF_INET, "8.8.8.8", &a.sin_addr);
    if (connect(s, (struct sockaddr *)&a, sizeof a) == 0) { struct sockaddr_in me; socklen_t l = sizeof me; if (getsockname(s, (struct sockaddr *)&me, &l) == 0) inet_ntop(AF_INET, &me.sin_addr, out, cap); }
    close(s);
}
static int send_k1(Xf *x) {                                              /* our public key + UDP port + LAN address, through the server */
    Cfg cfg; cfg_load(&cfg);
    if (x->us < 0 && cfg.p2p) {
        x->us = socket(AF_INET, SOCK_DGRAM, 0);
        if (x->us >= 0) { struct sockaddr_in a = { .sin_family = AF_INET }; fcntl(x->us, F_SETFL, O_NONBLOCK); int rb = 1 << 20; setsockopt(x->us, SOL_SOCKET, SO_RCVBUF, &rb, sizeof rb); if (bind(x->us, (struct sockaddr *)&a, sizeof a)) { close(x->us); x->us = -1; } }
    }
    if (!rnd_bytes(x->sk, 32)) { xf_fail(x, "read_error", 1); return 0; }      /* no randomness: fail the transfer */
    crypto_x25519_public_key(x->pk, x->sk);
    int port = 0; if (x->us >= 0) { struct sockaddr_in me; socklen_t l = sizeof me; if (getsockname(x->us, (struct sockaddr *)&me, &l) == 0) port = ntohs(me.sin_port); }
    char pkh[65], lip[48]; hexs(x->pk, 32, pkh); local_ip(lip, sizeof lip);
    ws_json("{\"t\":\"file_sig\",\"xid\":\"%s\",\"data\":\"K1 %s %d %s\"}", x->xid, pkh, port, lip);
    x->sent_k1 = 1; return 1;
}
static void xf_on_sig(Xf *x, const char *data, const char *ip) {
    char tag[4] = "", pkh[80] = "", lip[48] = ""; int port = 0;
    if (sscanf(data, "%3s %64s %d %47s", tag, pkh, &port, lip) < 3 || strcmp(tag, "K1") || strlen(pkh) != 64 || !unhexs(pkh, x->peer_pk, 32)) return;
    if (x->have_peer) return;                                             /* first key wins; ignore later ones */
    x->have_peer = 1; x->peer_port = port; snprintf(x->peer_ip, sizeof x->peer_ip, "%s", ip); snprintf(x->peer_local, sizeof x->peer_local, "%s", lip);
    if (!x->sent_k1 && !send_k1(x)) return;
    derive_keys(x);
    x->ncand = 0;
    if (port > 0) {
        struct sockaddr_in c; memset(&c, 0, sizeof c); c.sin_family = AF_INET; c.sin_port = htons(port);
        if (lip[0] && inet_pton(AF_INET, lip, &c.sin_addr) == 1) x->cand[x->ncand++] = c;
        if (ip[0] && inet_pton(AF_INET, ip, &c.sin_addr) == 1 && (x->ncand == 0 || c.sin_addr.s_addr != x->cand[0].sin_addr.s_addr)) x->cand[x->ncand++] = c;
    }
    x->st = X_SETUP; x->t_state = mono_ms(); x->hello_at = 0;
}

/* ---------- accepting ---------- */
static int accept_core(Xf *x, const char *dir, int kind) {                /* auto-accept a Play core or game into the folder we chose (never anywhere else) */
    x->kind = kind; snprintf(x->dir, sizeof x->dir, "%s", dir); x->mode = 2; snprintf(x->dest, sizeof x->dest, "%s/%s", x->dir, x->name);
    char pd[320]; snprintf(pd, sizeof pd, "%s/incoming", g_dir); mkdir(pd, 0700); snprintf(x->part, sizeof x->part, "%s/%s.part", pd, x->xid);
    x->fd = open(x->part, O_RDWR | O_CREAT | O_TRUNC, 0600); if (x->fd < 0) { ws_json("{\"t\":\"file_decline\",\"xid\":\"%s\"}", x->xid); xf_release(x); return 0; }
    mbedtls_sha256_init(&x->sha_ctx); mbedtls_sha256_starts(&x->sha_ctx, 0); x->hash_off = 0;
    ws_json("{\"t\":\"file_accept\",\"xid\":\"%s\"}", x->xid);
    x->st = X_SETUP; x->t_state = mono_ms(); x->last_rx = mono_ms();
    return send_k1(x) ? 1 : 0;
}
static void begin_accept(App *a, char *line) {
    char xid[24] = "", dir[300] = "", name[110] = ""; long long mode = 0; jstr(line, "xid", xid, sizeof xid); jstr(line, "dir", dir, sizeof dir); jstr(line, "name", name, sizeof name); jint(line, "mode", &mode);
    Xf *x = xf_by_xid(xid);
    #define FACC_ERR(code) do { char l[200]; snprintf(l, sizeof l, "{\"t\":\"file_failed\",\"xid\":\"%s\",\"reason\":\"%s\",\"dir\":\"in\"}", xid, code); app_send(a, l); return; } while (0)
    if (!x || x->out || x->st != X_OFFERED_IN) FACC_ERR("no_such_transfer");
    if (name[0] && !name_ok(name)) FACC_ERR("bad_name");
    if (name[0]) snprintf(x->name, sizeof x->name, "%s", name);
    char real[400]; if (!dest_dir_ok(dir, real, sizeof real)) FACC_ERR("bad_dest");
    if (strlen(real) > 380) FACC_ERR("bad_dest");
    snprintf(x->dir, sizeof x->dir, "%s", real); x->mode = mode == 1 ? 1 : mode == 2 ? 2 : 0;
    if (pick_dest(x) < 0) FACC_ERR("exists");
    struct statvfs sv; if (statvfs(x->dir, &sv) == 0 && (unsigned long long)sv.f_bavail * sv.f_frsize < (unsigned long long)x->size + (1u << 20)) FACC_ERR("no_space");
    char pd[320]; snprintf(pd, sizeof pd, "%s/incoming", g_dir); mkdir(pd, 0700);
    snprintf(x->part, sizeof x->part, "%s/%s.part", pd, x->xid);
    x->fd = open(x->part, O_RDWR | O_CREAT | O_TRUNC, 0600); if (x->fd < 0) FACC_ERR("write_error");
    mbedtls_sha256_init(&x->sha_ctx); mbedtls_sha256_starts(&x->sha_ctx, 0); x->hash_off = 0;
    ws_json("{\"t\":\"file_accept\",\"xid\":\"%s\"}", x->xid);
    x->st = X_SETUP; x->t_state = mono_ms(); x->last_rx = mono_ms();
    if (!send_k1(x)) return;
    #undef FACC_ERR
}

/* ---------- direct path ---------- */
static void direct_start_sender(Xf *x) {
    x->nblocks = (uint32_t)((x->size + XBLOCK - 1) / XBLOCK);
    x->bm = calloc((x->nblocks + 7) / 8 + 1, 1); x->sent_at = calloc(XWIN, sizeof *x->sent_at); x->rto = 250; x->srtt = 0;
    x->st = X_DIRECT; x->last_rx = mono_ms();
}
#define BMGET(b, i) ((b)[(i) >> 3] & (1 << ((i) & 7)))
#define BMSET(b, i) ((b)[(i) >> 3] |= (1 << ((i) & 7)))
static void send_block(Xf *x, uint32_t seq) {
    uint8_t pt[XBLOCK], pkt[5 + XBLOCK + 16]; long long off = (long long)seq * XBLOCK; size_t n = XBLOCK;
    if (off + (long long)n > x->size) n = (size_t)(x->size - off);
    ssize_t r = pread(x->fd, pt, n, off); if (r != (ssize_t)n) { xf_fail(x, "read_error", 1); return; }
#ifdef XFER_TEST
    if (getenv("MIYCHAT_XFER_CORRUPT") && seq == 0) pt[0] ^= 0xff;                     /* test hook: the sender "corrupts" a file */
#endif
    int len = pkt_seal(x, PK_DATA, seq, pt, n, pkt); udp_send(x, pkt, len, &x->addr);
    x->sent_at[seq % XWIN] = mono_ms();
}
static void finish_receive(Xf *x, int ok);

static void direct_rx_packet(Xf *x, const uint8_t *buf, size_t len, const struct sockaddr_in *from) {
    uint8_t pt[XBLOCK + 64]; int type; uint32_t seq; int n = pkt_open(x, buf, len, &type, &seq, pt);
    if (n < 0) return;                                                    /* not from our peer */
    x->last_rx = mono_ms();
    if (!x->locked) { x->locked = 1; x->addr = *from; if (!x->out && x->st == X_SETUP) x->st = X_DIRECT; }
    else if (type == PK_HELLO && memcmp(&x->addr, from, sizeof *from)) x->addr = *from;
    if (type == PK_HELLO) {                                               /* answer so the other side can lock too */
        if (x->st == X_SETUP || x->st == X_DIRECT) { uint8_t p[5 + 1 + 16], one = x->out; int l = pkt_seal(x, PK_HELLO, ++x->hello_ctr, &one, 1, p); udp_send(x, p, l, from); }
        if (x->out && x->st == X_SETUP) direct_start_sender(x);
        return;
    }
    if (x->out) {
        if (type == PK_ACK && n >= 12) {
            uint32_t ne = get32(pt); uint64_t mask = 0; for (int i = 0; i < 8; i++) mask |= (uint64_t)pt[4 + i] << (8 * i);
            long long now = mono_ms();
            for (uint32_t s = x->base; s < ne && s < x->nblocks; s++) if (!BMGET(x->bm, s)) { BMSET(x->bm, s); int rtt = (int)(now - x->sent_at[s % XWIN]); x->srtt = x->srtt ? (x->srtt * 7 + rtt) / 8 : rtt; }
            for (int i = 0; i < 64; i++) if ((mask >> i) & 1) { uint32_t s = ne + 1 + i; if (s < x->nblocks && !BMGET(x->bm, s)) BMSET(x->bm, s); }
            while (x->base < x->nblocks && BMGET(x->bm, x->base)) x->base++;
            x->rto = x->srtt * 2 < 120 ? 120 : x->srtt * 2 > 2000 ? 2000 : x->srtt * 2;
            xf_progress(x, (long long)x->base * XBLOCK > x->size ? x->size : (long long)x->base * XBLOCK, "direct", 0);
        } else if (type == PK_FINACK && n >= 1) {
            if (pt[0] == 1) {
                char ex[40]; jesc_buf(ex, sizeof ex, x->xid);
                xf_progress(x, x->size, "direct", 1);
                if (!x->kind) xf_event("{\"t\":\"file_done\",\"xid\":\"%s\",\"cid\":%d,\"dir\":\"out\",\"mode\":\"direct\"}", ex, x->cid);
                logf_("transfer %s sent (direct)", x->xid); xf_release(x);
            } else xf_fail(x, "bad_checksum", 1);
        }
        return;
    }
    /* receiver */
    if (type == PK_DATA && x->st == X_DIRECT && n > 0) {
        if (!x->bm) { x->nblocks = (uint32_t)((x->size + XBLOCK - 1) / XBLOCK); x->bm = calloc((x->nblocks + 7) / 8 + 1, 1); }
        if (seq >= x->nblocks || seq >= x->next_exp + 4096) return;
        size_t want = XBLOCK; if ((long long)seq * XBLOCK + (long long)want > x->size) want = (size_t)(x->size - (long long)seq * XBLOCK);
        if ((size_t)n != want) return;
        if (!BMGET(x->bm, seq)) {
            if (pwrite(x->fd, pt, n, (long long)seq * XBLOCK) != n) { xf_fail(x, "write_error", 1); return; }
            BMSET(x->bm, seq);
        }
        while (x->next_exp < x->nblocks && BMGET(x->bm, x->next_exp)) x->next_exp++;
        x->unacked++;
    } else if (type == PK_FIN) {
        if (x->st == X_LINGER) { uint8_t ok = x->done_ok ? 1 : 0, p[5 + 1 + 16]; int l = pkt_seal(x, PK_FINACK, ++x->ack_ctr, &ok, 1, p); udp_send(x, p, l, &x->addr); }
        else if (x->st == X_DIRECT && x->next_exp >= x->nblocks && x->hash_off >= x->size) finish_receive(x, 1);
    }
}
static void send_ack(Xf *x) {
    uint8_t pt[12], pkt[5 + 12 + 16]; uint64_t mask = 0;
    for (int i = 0; i < 64; i++) { uint32_t s = x->next_exp + 1 + i; if (s < x->nblocks && BMGET(x->bm, s)) mask |= (uint64_t)1 << i; }
    put32(pt, x->next_exp); for (int i = 0; i < 8; i++) pt[4 + i] = (uint8_t)(mask >> (8 * i));
    int l = pkt_seal(x, PK_ACK, ++x->ack_ctr, pt, 12, pkt); udp_send(x, pkt, l, &x->addr); x->unacked = 0; x->ack_at = mono_ms();
}
static void rx_hash_advance(Xf *x) {
    uint8_t buf[16384]; int budget = 16; long long limit = (long long)x->next_exp * XBLOCK; if (limit > x->size) limit = x->size;
    if (x->st == X_RELAY_DOWN) limit = x->hash_off;                     /* relay hashes as chunks arrive */
    while (budget-- > 0 && x->hash_off < limit) {
        long long want = limit - x->hash_off; if (want > (long long)sizeof buf) want = sizeof buf;
        ssize_t n = pread(x->fd, buf, want, x->hash_off); if (n <= 0) { xf_fail(x, "read_error", 1); return; }
        mbedtls_sha256_update(&x->sha_ctx, buf, n); x->hash_off += n;
    }
}
/* every byte is here: compare the hash, then move the file into place */
static void finish_receive(Xf *x, int direct) {
    uint8_t h[32]; char hex[65]; mbedtls_sha256_context c; mbedtls_sha256_init(&c); mbedtls_sha256_clone(&c, &x->sha_ctx); mbedtls_sha256_finish(&c, h); mbedtls_sha256_free(&c); hexs(h, 32, hex);
    int ok = !strcmp(hex, x->sha); int bad_type = 0;
    if (ok && x->kind == 1 && !core_elf_ok(x->part)) { ok = 0; bad_type = 1; unlink(x->part); }
    else if (ok && x->kind != 1 && !content_ok(x->part, x->name)) { ok = 0; bad_type = 1; unlink(x->part); }          /* looks like a picture, song, program... not a save or ROM: throw it away */
    int claimed = 0;
    if (ok) { if (claim_dest(x) < 0) ok = 0; else claimed = x->mode != 2; }
    if (ok) { close(x->fd); x->fd = -1; if (rename(x->part, x->dest)) { ok = 0; if (claimed) unlink(x->dest); } }
    if (direct) { uint8_t b = ok ? 1 : 0, p[5 + 1 + 16]; int l = pkt_seal(x, PK_FINACK, ++x->ack_ctr, &b, 1, p); for (int i = 0; i < 3; i++) udp_send(x, p, l, &x->addr); }
    if (!ok) { xf_fail(x, bad_type ? "not_a_rom" : !strcmp(hex, x->sha) ? "write_error" : "bad_checksum", direct ? 0 : 1); return; }
    char ex[40], ep[640]; jesc_buf(ex, sizeof ex, x->xid); jesc_buf(ep, sizeof ep, x->dest);
    xf_progress(x, x->size, direct ? "direct" : "server", 1);
    if (!x->kind) xf_event("{\"t\":\"file_done\",\"xid\":\"%s\",\"dir\":\"in\",\"mode\":\"%s\",\"path\":\"%s\"}", ex, direct ? "direct" : "server", ep);
    logf_("transfer %s received -> %s", x->xid, x->dest);
    if (x->kind == 1) { char dp[640]; snprintf(dp, sizeof dp, "%s", x->dest); chmod(dp, 0644); core_received(dp); }
    if (x->kind == 2) { char dp[640]; snprintf(dp, sizeof dp, "%s", x->dest); rom_received(dp); }
    ws_json("{\"t\":\"file_done\",\"xid\":\"%s\"}", x->xid);        /* direct too: otherwise the server keeps the offer open for a week */
    if (!direct) { xf_release(x); return; }
    x->done_ok = 1; x->st = X_LINGER; x->t_state = mono_ms();
}

/* ---------- relay ---------- */
static void rnonce(uint8_t n[24], uint32_t seq) { memset(n, 0, 24); n[0] = 0x10; put32(n + 1, seq); }
static void relay_send_chunks(Xf *x) {
    while (x->rinflight < RELAY_WIN && x->rnext < x->nchunks) {
        uint8_t pt[RELAY_PLAIN], *ct = malloc(RELAY_PLAIN + 16), nonce[24]; if (!ct) return;
        long long off = (long long)x->rnext * RELAY_PLAIN; size_t n = RELAY_PLAIN; if (off + (long long)n > x->size) n = (size_t)(x->size - off);
        if (pread(x->fd, pt, n, off) != (ssize_t)n) { free(ct); xf_fail(x, "read_error", 1); return; }
        rnonce(nonce, x->rnext); crypto_aead_lock(ct, ct + n, x->k_relay, nonce, (const uint8_t *)x->xid, strlen(x->xid), pt, n);
        size_t cl = n + 16, b64n = 4 * ((cl + 2) / 3) + 1; char *b = malloc(b64n + 160), *d = malloc(b64n); size_t ol = 0;
        if (b && d) {
            mbedtls_base64_encode((uint8_t *)d, b64n, &ol, ct, cl); d[ol] = 0;
            int hn = snprintf(b, 160, "{\"t\":\"file_chunk\",\"xid\":\"%s\",\"seq\":%u,\"data\":\"", x->xid, x->rnext);
            memcpy(b + hn, d, ol); memcpy(b + hn + ol, "\"}", 2);
            if (g_conn && g_authed) ws_send(g_conn, 1, b, hn + ol + 2);
        }
        free(b); free(d); free(ct); x->rnext++; x->rinflight++;
    }
}
static void relay_begin_upload(Xf *x) {
    x->nchunks = (uint32_t)((x->size + RELAY_PLAIN - 1) / RELAY_PLAIN);
    long long bytes = x->size + 16LL * x->nchunks;
    ws_json("{\"t\":\"file_relay\",\"xid\":\"%s\",\"bytes\":%lld}", x->xid, bytes);
    x->st = X_RELAY_UP; x->t_state = mono_ms(); x->rnext = x->rack = x->rinflight = 0; x->relay_started = 0;
    if (x->us >= 0) { close(x->us); x->us = -1; }
}
static void relay_request(Xf *x) {
    while (x->rinflight < 4 && x->rnext < x->nchunks) { ws_json("{\"t\":\"file_get\",\"xid\":\"%s\",\"seq\":%u}", x->xid, x->rnext); x->rnext++; x->rinflight++; }
}

/* the direct path did not work: quietly use the server relay (no question, no notice); the file is too big for it -> fail */
static void p2p_gave_up(Xf *x, long long now) {
    x->t_state = now;
    if (x->have_peer && x->relay_ok) relay_begin_upload(x); else xf_fail(x, "too_big", 1);
}
/* ---------- server frames ---------- */
static int raw_field(const char *pl, const char *key, const char **p, size_t *n) {
    const char *s = jfind(pl, key); if (!s || *s != '"') return 0; s++; const char *e = strchr(s, '"'); if (!e) return 0; *p = s; *n = e - s; return 1;
}
static void on_server(const char *t, char *pl) {
    char xid[24] = ""; jstr(pl, "xid", xid, sizeof xid);
    if (!strcmp(t, "file_offer")) {                                     /* a friend wants to send us something */
        if (xf_by_xid(xid)) return;
        char from[40] = "", name[120] = "", sha[80] = ""; long long size = 0; jstr(pl, "from", from, sizeof from); jstr(pl, "name", name, sizeof name); jstr(pl, "sha256", sha, sizeof sha); jint(pl, "size", &size);
        char cdir[400]; int is_core = core_offer_ok(from, name, sha, size, cdir, sizeof cdir), is_rom = 0;          /* the core we asked for with the Play invitation: taken without a screen */
        if (!is_core) is_rom = rom_offer_ok(from, name, size, cdir, sizeof cdir);          /* the game we asked for with the Play invitation */
        if (!is_core && (!name_ok(name) || !type_ok_name(name) || size <= 0 || strlen(sha) != 64)) { ws_json("{\"t\":\"file_decline\",\"xid\":\"%s\"}", xid); return; }
        Xf *x = xf_new(); if (!x) { ws_json("{\"t\":\"file_decline\",\"xid\":\"%s\"}", xid); return; }
        snprintf(x->xid, sizeof x->xid, "%s", xid); snprintf(x->peer, sizeof x->peer, "%s", from); snprintf(x->name, sizeof x->name, "%s", name); snprintf(x->sha, sizeof x->sha, "%s", sha);
        x->size = size; x->st = X_OFFERED_IN; x->t_state = mono_ms();
        if (is_core) { if (!accept_core(x, cdir, 1)) core_received(NULL); return; }
        if (is_rom) { if (!accept_core(x, cdir, 2)) rom_received(NULL); return; }
        apps_broadcast(pl);
        if (apps_n() == 0) { Cfg c; cfg_load(&c); char m[140], sz[24]; if (size >= 1048576) snprintf(sz, sizeof sz, "%.1f MB", size / 1048576.0); else snprintf(sz, sizeof sz, "%lld KB", (size + 1023) / 1024); snprintf(m, sizeof m, "%s (%s)", name, sz); notify_as(&c, "FILE OFFER", from, m); }
        return;
    }
    if (!strcmp(t, "file_offered")) {
        long long cid = 0; jint(pl, "cid", &cid); Xf *x = xf_by_cid((int)cid); if (!x || x->st != X_OFFERING) return;
        snprintf(x->xid, sizeof x->xid, "%s", xid); x->relay_ok = jfind(pl, "relay_ok") && !strncmp(jfind(pl, "relay_ok"), "true", 4);
        apps_broadcast(pl); return;
    }
    Xf *x = xf_by_xid(xid);
    if (!strcmp(t, "error")) {                                          /* an error about one of ours */
        long long cid = 0; char ref[40] = ""; jstr(pl, "ref", ref, sizeof ref); Xf *e = ref[0] ? xf_by_xid(ref) : NULL;
        if (!e && jint(pl, "ref", &cid)) e = xf_by_cid((int)cid);
        if (e) { char code[32] = ""; jstr(pl, "code", code, sizeof code); xf_fail(e, code[0] ? code : "server_error", 0); }
        return;
    }
    if (!x) return;
    if (!strcmp(t, "file_accepted")) {
        if (x->out && x->st == X_OFFERING) { apps_broadcast(pl); if (!send_k1(x)) return; x->st = X_SETUP; x->t_state = mono_ms(); x->last_rx = mono_ms(); }
    } else if (!strcmp(t, "file_declined")) { apps_broadcast(pl); xf_release(x); }
    else if (!strcmp(t, "file_cancelled")) { apps_broadcast(pl); if (!x->out && x->part[0]) unlink(x->part); xf_release(x); }
    else if (!strcmp(t, "file_sig")) { char data[1100] = "", ip[48] = ""; jstr(pl, "data", data, sizeof data); jstr(pl, "ip", ip, sizeof ip); xf_on_sig(x, data, ip); }
    else if (!strcmp(t, "file_relay_ok") && x->out && x->st == X_RELAY_UP) { x->relay_started = 1; relay_send_chunks(x); }
    else if (!strcmp(t, "file_chunk_ok") && x->out && x->st == X_RELAY_UP) {
        long long s = 0; jint(pl, "seq", &s); if (x->rinflight) x->rinflight--; x->rack++;
        xf_progress(x, (long long)x->rack * RELAY_PLAIN > x->size ? x->size : (long long)x->rack * RELAY_PLAIN, "server", 0);
        if (x->rack >= x->nchunks) ws_json("{\"t\":\"file_end\",\"xid\":\"%s\"}", x->xid); else relay_send_chunks(x);
    } else if (!strcmp(t, "file_delivered") && x->out) {
        char ex[40]; jesc_buf(ex, sizeof ex, x->xid); xf_progress(x, x->size, "server", 1);
        if (!x->kind) xf_event("{\"t\":\"file_done\",\"xid\":\"%s\",\"cid\":%d,\"dir\":\"out\",\"mode\":\"server\"}", ex, x->cid); xf_release(x);
    } else if (!strcmp(t, "file_ready") && !x->out && (x->st == X_SETUP || x->st == X_DIRECT)) {
        long long bytes = 0, chunks = 0; jint(pl, "bytes", &bytes); jint(pl, "chunks", &chunks);
        if (!x->keys) { xf_fail(x, "no_key", 1); return; }
        if (x->us >= 0) { close(x->us); x->us = -1; }
        x->nchunks = (uint32_t)chunks; x->rnext = x->rinflight = 0; x->hash_off = 0; mbedtls_sha256_starts(&x->sha_ctx, 0);
        x->st = X_RELAY_DOWN; x->t_state = mono_ms(); relay_request(x);
    } else if (!strcmp(t, "file_data") && !x->out && x->st == X_RELAY_DOWN) {
        long long seq = 0; jint(pl, "seq", &seq); const char *d; size_t dl;
        if (!raw_field(pl, "data", &d, &dl) || seq != (long long)(x->rnext - x->rinflight)) { xf_fail(x, "relay_error", 1); return; }
        size_t cap = dl / 4 * 3 + 4, ol = 0; uint8_t *ct = malloc(cap), *pt = malloc(cap);
        if (!ct || !pt || mbedtls_base64_decode(ct, cap, &ol, (const uint8_t *)d, dl) || ol < 17) { free(ct); free(pt); xf_fail(x, "relay_error", 1); return; }
        uint8_t nonce[24]; rnonce(nonce, (uint32_t)seq); size_t pn = ol - 16;
        long long off = seq * RELAY_PLAIN; long long want = RELAY_PLAIN; if (off + want > x->size) want = x->size - off;
        if (crypto_aead_unlock(pt, ct + pn, x->k_relay, nonce, (const uint8_t *)x->xid, strlen(x->xid), ct, pn) || (long long)pn != want || pwrite(x->fd, pt, pn, off) != (ssize_t)pn) {
            free(ct); free(pt); xf_fail(x, "bad_data", 1); return; }
        free(ct); free(pt); x->rinflight--; x->hash_off = off + pn;
        { long long hoff = off; uint8_t buf[RELAY_PLAIN]; ssize_t r = pread(x->fd, buf, pn, hoff); if (r == (ssize_t)pn) mbedtls_sha256_update(&x->sha_ctx, buf, pn); }
        xf_progress(x, x->hash_off, "server", 0);
        if ((uint32_t)seq + 1 >= x->nchunks) finish_receive(x, 0); else relay_request(x);
    }
}

/* ---------- app commands ---------- */
static void on_app(App *a, char *line) {
    char t[24] = "", xid[24] = ""; jstr(line, "t", t, sizeof t); jstr(line, "xid", xid, sizeof xid);
    if (!strcmp(t, "file_send")) { begin_send(a, line); return; }
    if (!strcmp(t, "file_accept")) { begin_accept(a, line); return; }
    Xf *x = xf_by_xid(xid);
    if (!x) { char l[200]; snprintf(l, sizeof l, "{\"t\":\"file_failed\",\"xid\":\"%s\",\"reason\":\"no_such_transfer\"}", xid); app_send(a, l); return; }
    if (!strcmp(t, "file_decline")) { if (x->st == X_OFFERED_IN) { ws_json("{\"t\":\"file_decline\",\"xid\":\"%s\"}", x->xid); xf_release(x); } }
    else if (!strcmp(t, "file_cancel")) xf_fail(x, "cancelled", 1);
    else if (!strcmp(t, "file_use_relay")) {
        if (x->out && x->st == X_ASK_RELAY && x->have_peer && x->relay_ok) relay_begin_upload(x);
        else if (x->out && x->st == X_ASK_RELAY) xf_fail(x, "too_big", 1);
    }
}
static void xfer_on_auth(void) {                                          /* (re)connected: the server resends the offers that are really still open, so forget the rest (a cancel we missed while offline) */
    for (int i = 0; i < MAX_XF; i++) if (g_xf[i].st == X_OFFERED_IN) xf_release(&g_xf[i]);
}
static void xfer_app_attached(App *a) {                                   /* a freshly opened app learns about waiting offers */
    for (int i = 0; i < MAX_XF; i++) if (g_xf[i].st == X_OFFERED_IN) {
        Xf *x = &g_xf[i]; char l[600], en[240]; jesc_buf(en, sizeof en, x->name);
        snprintf(l, sizeof l, "{\"t\":\"file_offer\",\"xid\":\"%s\",\"from\":\"%s\",\"name\":\"%s\",\"size\":%lld,\"sha256\":\"%s\",\"ts\":0}", x->xid, x->peer, en, x->size, x->sha);
        app_send(a, l);
    }
}

/* ---------- the loop ---------- */
static void direct_pump(Xf *x) {
    long long now = mono_ms();
    if (x->us >= 0) {
        uint8_t buf[2048]; struct sockaddr_in from; socklen_t fl; int guard = 0;
        for (;;) {
            fl = sizeof from; ssize_t n = recvfrom(x->us, buf, sizeof buf, 0, (struct sockaddr *)&from, &fl);
            if (n <= 0 || ++guard > 600) break;
            direct_rx_packet(x, buf, (size_t)n, &from); if (!x->st || x->us < 0) return;
        }
    }
    if (x->st == X_SETUP && x->keys && x->us >= 0 && now - x->hello_at > 300) {          /* punch towards every candidate */
        x->hello_at = now; uint8_t one = x->out, p[5 + 1 + 16];
        for (int i = 0; i < x->ncand; i++) { int l = pkt_seal(x, PK_HELLO, ++x->hello_ctr, &one, 1, p); udp_send(x, p, l, x->locked ? &x->addr : &x->cand[i]); }
        if (x->locked && !x->out) { x->st = X_DIRECT; x->last_rx = now; }
    }
    if (!x->out && x->st == X_SETUP && x->locked) { x->st = X_DIRECT; x->last_rx = now; }
    if (x->out && x->st == X_DIRECT) {
        for (int burst = 0; burst < 64 && x->next_new < x->nblocks && x->next_new < x->base + XWIN; burst++) { send_block(x, x->next_new++); if (!x->st) return; }
        for (uint32_t s = x->base; s < x->next_new && s < x->base + XWIN; s++)
            if (!BMGET(x->bm, s) && now - x->sent_at[s % XWIN] > x->rto) { send_block(x, s); if (!x->st) return; }
        if (x->base >= x->nblocks && now - x->fin_at > 300) { uint8_t p[5 + 16]; int l = pkt_seal(x, PK_FIN, ++x->hello_ctr, (const uint8_t *)"", 0, p); udp_send(x, p, l, &x->addr); x->fin_at = now; }
    }
    if (!x->out && x->st == X_DIRECT) {
        rx_hash_advance(x); if (!x->st) return;
        if (x->unacked >= 8 || (x->unacked && now - x->ack_at > 30) || (x->next_exp >= x->nblocks && x->nblocks && now - x->ack_at > 200)) send_ack(x);
        xf_progress(x, (long long)x->next_exp * XBLOCK > x->size ? x->size : (long long)x->next_exp * XBLOCK, "direct", 0);
    }
}
static void xfer_tick(void) {
    long long now = mono_ms(); Cfg cfg; int have_cfg = 0;
    for (int i = 0; i < MAX_XF; i++) {
        Xf *x = &g_xf[i]; if (!x->st) continue;
        if (!have_cfg) { cfg_load(&cfg); have_cfg = 1; }
        switch (x->st) {
        case X_HASHING: hash_slice(x); break;
        case X_OFFERING: if (now - x->t_state > 600000) xf_fail(x, "timeout", 0); break;
        case X_OFFERED_IN: if (now - x->t_state > 7 * 86400000LL) xf_release(x); break;
        case X_SETUP: case X_DIRECT:
            if (x->st == X_SETUP && (!x->have_peer || x->us < 0 || !cfg.p2p)) {                 /* no direct path possible: waiting for the relay or giving up */
                if (x->out && x->have_peer && now - x->t_state > (cfg.p2p ? cfg.p2p_timeout * 1000 : 0)) { p2p_gave_up(x, now); }
                else if (!x->out && now - x->t_state > 600000) xf_fail(x, "timeout", 1);
                else if (x->out && !x->have_peer && now - x->t_state > 60000) xf_fail(x, "timeout", 1);
                break;
            }
            direct_pump(x); if (!x->st) break;
            if (x->st == X_SETUP && x->out && now - x->t_state > cfg.p2p_timeout * 1000) { p2p_gave_up(x, now); break; }
            if (x->st == X_DIRECT && now - x->last_rx > P2P_IDLE_MS) { if (x->out) { p2p_gave_up(x, now); } else xf_fail(x, "timeout", 1); }
            break;
        case X_ASK_RELAY: if (now - x->t_state > 120000) xf_fail(x, "timeout", 1); break;
        case X_RELAY_UP: case X_RELAY_DOWN: if (now - x->t_state > 3600000) xf_fail(x, "timeout", 1); break;
        case X_LINGER: {
            uint8_t buf[2048]; struct sockaddr_in from; socklen_t fl;
            while (x->us >= 0) { fl = sizeof from; ssize_t n = recvfrom(x->us, buf, sizeof buf, 0, (struct sockaddr *)&from, &fl); if (n <= 0) break; uint8_t pt[64]; int ty; uint32_t sq; if (pkt_open(x, buf, n, &ty, &sq, pt) >= 0 && ty == PK_FIN) { uint8_t ok = 1, p[5 + 1 + 16]; int l = pkt_seal(x, PK_FINACK, ++x->ack_ctr, &ok, 1, p); udp_send(x, p, l, &from); } }
            if (now - x->t_state > 4000) xf_release(x);
            break; }
        default: break;
        }
    }
}
static int xfer_busy(void) { for (int i = 0; i < MAX_XF; i++) if (g_xf[i].st >= X_HASHING && g_xf[i].st != X_OFFERED_IN) return 1; return 0; }
static void xfer_sweep_incoming(void) {                                    /* at start (we are the only msgd): a half-received file from a crash or power cut is useless and can be tens of MB */
    char pd[320]; snprintf(pd, sizeof pd, "%s/incoming", g_dir); DIR *d = opendir(pd); if (!d) return; struct dirent *e;
    while ((e = readdir(d))) { size_t n = strlen(e->d_name); if (n > 5 && !strcmp(e->d_name + n - 5, ".part")) { char p[400]; snprintf(p, sizeof p, "%s/%s", pd, e->d_name); unlink(p); } }
    closedir(d);
}
static void xfer_shutdown(void) {
    for (int i = 0; i < MAX_XF; i++) if (g_xf[i].st && g_xf[i].st != X_OFFERED_IN) { if (g_xf[i].xid[0] && g_conn && g_authed) ws_json("{\"t\":\"file_cancel\",\"xid\":\"%s\"}", g_xf[i].xid); if (!g_xf[i].out && g_xf[i].part[0]) unlink(g_xf[i].part); xf_release(&g_xf[i]); }
}
