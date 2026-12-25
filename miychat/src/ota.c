/* OTA updater. Trust chain: the binary embeds an Ed25519 public key; the signed manifest lists every
 * file with its SHA-512; files are only moved into place after every hash has been checked. */
#include "ota.h"
#include "cfg.h"
#include "ipc.h"
#include "json.h"
#include "pubkey.h"
#include "../deps/monocypher/monocypher.h"
#include "../deps/monocypher/monocypher-ed25519.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

Ota O;
#define MAXF 64                    /* releases up to 20261223.2011 accept only 32: tools/release.py keeps to that */
#define MAXSIZE (8 * 1024 * 1024)
typedef struct { char path[200]; unsigned char sha[64]; long long size; int need; } OFile;
static OFile g_f[MAXF]; static int g_nf;
static pid_t g_pid; static char g_out[400];       /* running curl: pid and file it writes */
static int g_step, g_phase;                       /* phase 0 manifest.json, 1 manifest.sig, 2 files */
static char g_stage[300], g_manifest[400], g_sigf[400];

static const char *root(void) { const char *r = getenv("MC_ROOT"); return r && *r ? r : "/mnt/SDCARD"; }
static void fail(const char *m) { O.state = OTA_ERROR; snprintf(O.err, sizeof O.err, "%s", m); }

static int hexval(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static int unhex(const char *h, unsigned char *out, int n) {
    for (int i = 0; i < n; i++) { int a = hexval(h[2 * i]), b = a < 0 ? -1 : hexval(h[2 * i + 1]); if (b < 0) return 0; out[i] = (unsigned char)(a * 16 + b); }
    return h[2 * n] == 0 || h[2 * n] == '\n' || h[2 * n] == '\r';
}
static const unsigned char *pubkey(void) {
    static unsigned char k[32];
#ifdef OTA_ALLOW_PUBKEY_ENV            /* native test builds only; the Miyoo build never has this */
    const char *e = getenv("MC_OTA_PUBKEY"); if (e && unhex(e, k, 32)) return k;
#endif
    memcpy(k, OTA_PUBKEY, 32); return k;
}
int ota_verify_sig(const unsigned char *msg, int len, const char *sig_hex) {
    unsigned char sig[64]; if (strlen(sig_hex) < 128 || !unhex(sig_hex, sig, 64)) return 0;
    return crypto_ed25519_check(sig, pubkey(), msg, (size_t)len) == 0;
}

static char *slurp(const char *p, long *len) {
    FILE *f = fopen(p, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n < 0 || n > 1 << 20) { fclose(f); return NULL; }
    char *b = malloc((size_t)n + 1); if (!b) { fclose(f); return NULL; }
    if (fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); return NULL; }
    fclose(f); b[n] = 0; if (len) *len = n; return b;
}
static int sha512_file(const char *p, unsigned char out[64]) {
    FILE *f = fopen(p, "rb"); if (!f) return 0;
    crypto_sha512_ctx c; crypto_sha512_init(&c); unsigned char buf[4096]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) crypto_sha512_update(&c, buf, n);
    fclose(f); crypto_sha512_final(&c, out); return 1;
}
static void mkdirs(const char *path) {
    char t[400]; snprintf(t, sizeof t, "%s", path);
    for (char *p = t + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(t, 0755); *p = '/'; }
}
static void rmtree_flat(const char *dir) {            /* staging is flat: remove its files, then the dir */
    char cmd[420]; snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir); if (system(cmd)) {}
}
static const char *base_url(void) {
    static char u[300]; const char *e = getenv("MC_OTA_URL"); if (e && *e) return e;
    if (cfg_get("ota_url", u, sizeof u, "") && u[0]) return u;
    if (cfg_get_server("ota", u, sizeof u, "") && u[0]) return u;
    return "";
}
static int path_ok(const char *p) {
    if (!p[0] || p[0] == '/' || strstr(p, "..") || strchr(p, '\\') || strchr(p, '\'') || strchr(p, ' ')) return 0;
    return !strncmp(p, "App/Miychat/", 12) || !strcmp(p, ".miychat/msgd") || !strcmp(p, ".tmp_update/startup/msgd.sh");
}

/* ---- curl child ---- */
static int run_curl(const char *url, const char *out) {
    const char *cu = getenv("MC_CURL"); char own[300]; snprintf(own, sizeof own, "%s/.tmp_update/bin/curl", root());
    if (!cu) cu = access(own, X_OK) == 0 ? own : "curl";
    const char *assets = getenv("MC_ASSETS"); char ca[400] = ""; if (assets) snprintf(ca, sizeof ca, "%s/ca.pem", assets);
    unlink(out); snprintf(g_out, sizeof g_out, "%s", out);
    pid_t p = fork(); if (p < 0) return -1;
    if (p == 0) {
        int dn = open("/dev/null", 0); if (dn >= 0) { dup2(dn, 0); dup2(dn, 1); dup2(dn, 2); }
        if (ca[0] && access(ca, R_OK) == 0) execlp(cu, cu, "-fsS", "--max-time", "120", "--connect-timeout", "15", "--cacert", ca, "-o", out, url, (char *)NULL);
        else execlp(cu, cu, "-fsS", "--max-time", "120", "--connect-timeout", "15", "-o", out, url, (char *)NULL);
        _exit(127);
    }
    g_pid = p; return 0;
}
static int curl_done(int *ok) {                      /* 1 when the child has exited */
    if (!g_pid) return 0; int st; pid_t r = waitpid(g_pid, &st, WNOHANG);
    if (r == 0) return 0; g_pid = 0; *ok = r > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0; return 1;
}
static void url_for(char *out, int cap, const char *rel) { snprintf(out, cap, "%s/%s", base_url(), rel); }

/* ---- transactional install: every file that is replaced is first copied to .miychat/ota-undo and logged (fsync'd) in a journal.
 * A failed install rolls back at once; a power cut leaves the journal behind and the next start rolls back. Done = the undo dir is removed. ---- */
static char g_undo[300], g_jour[320]; static int g_jn;
static int copy_file(const char *from, const char *to) {
    FILE *a = fopen(from, "rb"), *b = fopen(to, "wb"); char buf[4096]; size_t n; int ok = a && b;
    while (ok && (n = fread(buf, 1, sizeof buf, a)) > 0) if (fwrite(buf, 1, n, b) != n) ok = 0;
    if (a) fclose(a); if (b) { fflush(b); fsync(fileno(b)); if (fclose(b)) ok = 0; }
    return ok;
}
static void undo_paths(void) { snprintf(g_undo, sizeof g_undo, "%s/.miychat/ota-undo", root()); snprintf(g_jour, sizeof g_jour, "%s/journal", g_undo); }
static int journal_add(const char *path, const char *abs_path, int existed) {            /* R = replaced (a copy is in the undo dir), N = new file; written before the file is touched */
    char bk[340]; if (existed) { snprintf(bk, sizeof bk, "%s/b%d", g_undo, g_jn); if (!copy_file(abs_path, bk)) return -1; }
    FILE *f = fopen(g_jour, "a"); if (!f) return -1;
    fprintf(f, "%c\t%s\n", existed ? 'R' : 'N', path); fflush(f); fsync(fileno(f)); if (fclose(f)) return -1;
    g_jn++; return 0;
}
static int rollback(void) {                                         /* undo what the journal lists, newest first; 1 if msgd's binary was among them */
    undo_paths(); FILE *f = fopen(g_jour, "r"); if (!f) { rmtree_flat(g_undo); return 0; }
    char (*ln)[260] = malloc(sizeof(char[260]) * 256); int n = 0, msgd = 0; if (!ln) { fclose(f); return 0; }
    while (n < 256 && fgets(ln[n], 260, f)) { ln[n][strcspn(ln[n], "\r\n")] = 0; n++; } fclose(f);
    for (int i = n - 1; i >= 0; i--) {
        if (ln[i][1] != '\t' || !path_ok(ln[i] + 2)) continue;
        char dst[500], bk[340]; snprintf(dst, sizeof dst, "%s/%s", root(), ln[i] + 2); snprintf(bk, sizeof bk, "%s/b%d", g_undo, i);
        if (ln[i][0] == 'R') { char tmp[520]; snprintf(tmp, sizeof tmp, "%s.new", dst); if (copy_file(bk, tmp)) rename(tmp, dst); else unlink(tmp); }
        else unlink(dst);
        if (!strcmp(ln[i] + 2, ".miychat/msgd")) msgd = 1;
    }
    free(ln); rmtree_flat(g_undo); return msgd;
}

void ota_init(void) {
    memset(&O, 0, sizeof O); O.state = OTA_IDLE;
    char p[400]; snprintf(p, sizeof p, "%s/App/Miychat/version.txt", root()); char *v = slurp(p, NULL);
    if (v) { v[strcspn(v, "\r\n")] = 0; snprintf(O.cur, sizeof O.cur, "%s", v); free(v); } else snprintf(O.cur, sizeof O.cur, "unknown");
    snprintf(g_stage, sizeof g_stage, "%s/.miychat/update", root());
    { undo_paths(); struct stat us; if (!stat(g_jour, &us) && rollback()) {                  /* an install was cut short (power loss, crash): put the old files back */
        char fl[400]; snprintf(fl, sizeof fl, "%s/.miychat/restart_msgd", root()); FILE *f = fopen(fl, "w"); if (f) fclose(f); } }
    snprintf(g_manifest, sizeof g_manifest, "%s/manifest.json", g_stage); snprintf(g_sigf, sizeof g_sigf, "%s/manifest.sig", g_stage);
}

void ota_check(int silent) {
    if (O.state == OTA_CHECKING || O.state == OTA_DOWNLOADING) return;
    O.silent = silent; O.err[0] = O.notes[0] = O.new_ver[0] = 0; O.done = O.total = 0; g_nf = 0;
    rmtree_flat(g_stage); mkdirs(g_stage); mkdir(g_stage, 0755);
    char u[400]; url_for(u, sizeof u, "manifest.json");
    if (run_curl(u, g_manifest)) { fail("Can't start the download"); return; }
    g_phase = 0; O.state = OTA_CHECKING;
}

static void finish_check(void) {
    long n = 0, sn = 0; char *m = slurp(g_manifest, &n), *s = slurp(g_sigf, &sn);
    if (!m || !s) { free(m); free(s); fail("Download failed"); return; }
    if (!ota_verify_sig((const unsigned char *)m, (int)n, s)) { free(m); free(s); fail("Update is not signed by Miychat - ignored"); return; }
    free(s);
    J *j = j_parse(m); free(m); if (!j) { fail("Bad update manifest"); return; }
    const char *ver = j_str(j, "version", "");
    if (strlen(ver) < 8 || strlen(ver) >= sizeof O.new_ver) { j_free(j); fail("Bad update manifest"); return; }
    snprintf(O.new_ver, sizeof O.new_ver, "%s", ver); snprintf(O.notes, sizeof O.notes, "%s", j_str(j, "notes", ""));
    if (strcmp(O.new_ver, O.cur) <= 0) { j_free(j); O.state = OTA_UPTODATE; return; }       /* never downgrade or replay */
    const J *fl = j_get(j, "files"); g_nf = 0; O.total = 0;
    for (const J *e = fl && fl->t == J_ARR ? fl->child : NULL; e; e = e->next) {
        if (g_nf >= MAXF) { j_free(j); fail("Bad update manifest"); return; }
        OFile *f = &g_f[g_nf]; snprintf(f->path, sizeof f->path, "%s", j_str(e, "p", "")); f->size = j_int(e, "size", -1);
        if (!path_ok(f->path) || f->size < 0 || f->size > MAXSIZE || !unhex(j_str(e, "sha512", ""), f->sha, 64)) { j_free(j); fail("Update has an unsafe file list"); return; }
        char dst[500]; unsigned char have[64]; snprintf(dst, sizeof dst, "%s/%s", root(), f->path);
        f->need = !(sha512_file(dst, have) && !memcmp(have, f->sha, 64));
        if (f->need) O.total += f->size;
        g_nf++;
    }
    j_free(j); if (!g_nf) { fail("Bad update manifest"); return; }
    O.state = OTA_AVAILABLE;
}

void ota_install(void) {
    if (O.state != OTA_AVAILABLE) return;
    g_phase = 2; g_step = -1; O.done = 0; O.state = OTA_DOWNLOADING;
}

static void next_download(void) {                    /* start the next needed file, or finish */
    for (g_step++; g_step < g_nf && !g_f[g_step].need; g_step++) {}
    if (g_step < g_nf) {
        char u[500], o[500]; url_for(u, sizeof u, "files/"); strncat(u, g_f[g_step].path, sizeof u - strlen(u) - 1);
        snprintf(o, sizeof o, "%s/f%d.part", g_stage, g_step);
        if (run_curl(u, o)) fail("Can't start the download");
        return;
    }
    /* all downloaded and verified: move into place; version.txt goes last so a half install is retried */
    int msgd = 0; undo_paths(); rmtree_flat(g_undo); mkdirs(g_jour); g_jn = 0;
    int budget = -1;
#ifdef OTA_ALLOW_PUBKEY_ENV
    { const char *e = getenv("MC_OTA_DIE_AFTER"); if (e) budget = atoi(e); }                   /* tests: simulate a power cut after N files */
#endif
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < g_nf; i++) {
        int is_ver = !strcmp(g_f[i].path, "App/Miychat/version.txt"); if (!g_f[i].need || is_ver != pass) continue;
        char src[500], dst[500], tmp[520]; snprintf(src, sizeof src, "%s/f%d.part", g_stage, i); snprintf(dst, sizeof dst, "%s/%s", root(), g_f[i].path);
        snprintf(tmp, sizeof tmp, "%s.new", dst); mkdirs(dst);
        if (rename(src, tmp)) {                      /* fall back to copy if rename fails */
            FILE *a = fopen(src, "rb"), *b = fopen(tmp, "wb"); char buf[4096]; size_t n; int ok = a && b;
            while (ok && (n = fread(buf, 1, sizeof buf, a)) > 0) if (fwrite(buf, 1, n, b) != n) ok = 0;
            if (a) fclose(a); if (b && fclose(b)) ok = 0; if (!ok) { unlink(tmp); rollback(); fail("Couldn't write to the card - nothing was changed"); return; }
        }
        { const char *pp = g_f[i].path; size_t L = strlen(pp);
          if (!strcmp(pp, "App/Miychat/miychat") || !strcmp(pp, ".miychat/msgd") || (L > 3 && !strcmp(pp + L - 3, ".sh"))) chmod(tmp, 0755); }
        { struct stat es; int existed = !stat(dst, &es);
          if (journal_add(g_f[i].path, dst, existed)) { unlink(tmp); rollback(); fail("Couldn't write to the card - nothing was changed"); return; } }
        if (budget == 0) _exit(7);
        if (rename(tmp, dst)) { unlink(tmp); rollback(); fail("Couldn't write to the card - nothing was changed"); return; }
        if (budget > 0) budget--;
        if (!strcmp(g_f[i].path, ".miychat/msgd")) msgd = 1;
    }
    rmtree_flat(g_undo);                              /* all files are in place: the install is final */
    if (msgd) {                                      /* launch.sh restarts the helper on the next (re)launch */
        char fl[400]; snprintf(fl, sizeof fl, "%s/.miychat/restart_msgd", root()); FILE *f = fopen(fl, "w"); if (f) fclose(f); O.restart_msgd = 1;
        ipc_send("{\"t\":\"quit\"}");                 /* stop the old helper now; the boot supervisor (or launch.sh) starts the new one */
    }
    rmtree_flat(g_stage); snprintf(O.cur, sizeof O.cur, "%s", O.new_ver); O.state = OTA_READY;
}

void ota_cancel(void) {
    if (g_pid) { kill(g_pid, SIGTERM); int st; waitpid(g_pid, &st, 0); g_pid = 0; }
    if (O.state == OTA_CHECKING || O.state == OTA_DOWNLOADING) { rmtree_flat(g_stage); O.state = OTA_IDLE; }
}

int ota_poll(void) {
    OtaState before = O.state; long long d0 = O.done; int ok;
    if (O.state == OTA_CHECKING) {
        if (curl_done(&ok)) {
            if (!ok) fail("Couldn't reach the update server");
            else if (g_phase == 0) { char u[400]; url_for(u, sizeof u, "manifest.sig"); if (run_curl(u, g_sigf)) fail("Can't start the download"); else g_phase = 1; }
            else finish_check();
        }
    } else if (O.state == OTA_DOWNLOADING) {
        if (g_pid) {
            struct stat st; long long base = 0; for (int i = 0; i < g_step; i++) if (g_f[i].need) base += g_f[i].size;
            O.done = base + (stat(g_out, &st) == 0 ? st.st_size : 0);
            if (curl_done(&ok)) {
                OFile *f = &g_f[g_step]; unsigned char h[64]; struct stat s2;
                if (!ok) fail("Download failed");
                else if (stat(g_out, &s2) || s2.st_size != f->size || !sha512_file(g_out, h) || memcmp(h, f->sha, 64)) fail("A downloaded file is damaged - nothing was installed");
                else next_download();
            }
        } else if (g_step < 0) next_download();
    }
    if (O.state == OTA_ERROR && before != OTA_ERROR) rmtree_flat(g_stage);
    return O.state != before || O.done != d0;
}
