#include "cfg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

const char *cfg_dir(void) { const char *d = getenv("MIYCHAT_DIR"); return d ? d : "/mnt/SDCARD/.miychat"; }
static void path(char *out, size_t n) { snprintf(out, n, "%s/config", cfg_dir()); }

int cfg_get(const char *key, char *out, int cap, const char *def) {
    char p[300], line[300]; path(p, sizeof p); size_t kl = strlen(key);
    FILE *f = fopen(p, "r");
    while (f && fgets(line, sizeof line, f)) if (!strncmp(line, key, kl) && line[kl] == '=') { line[strcspn(line, "\r\n")] = 0; snprintf(out, cap, "%s", line + kl + 1); fclose(f); return 1; }
    if (f) fclose(f);
    snprintf(out, cap, "%s", def ? def : ""); return 0;
}
int cfg_get_server(const char *key, char *out, int cap, const char *def) {          /* the "server" file that ships with the app */
    char p[300], line[300]; const char *as = getenv("MC_ASSETS"); snprintf(p, sizeof p, "%s/server", as && *as ? as : "."); size_t kl = strlen(key);
    FILE *f = fopen(p, "r"); if (!f) { snprintf(p, sizeof p, "%s/server", cfg_dir()); f = fopen(p, "r"); }
    while (f && fgets(line, sizeof line, f)) if (!strncmp(line, key, kl) && line[kl] == '=') { line[strcspn(line, "\r\n")] = 0; snprintf(out, cap, "%s", line + kl + 1); fclose(f); return 1; }
    if (f) fclose(f);
    snprintf(out, cap, "%s", def ? def : ""); return 0;
}
int cfg_get_int(const char *key, int def) { char v[32]; return cfg_get(key, v, sizeof v, NULL) && v[0] ? atoi(v) : def; }

void cfg_set_val(const char *key, const char *val) {
    char p[300], tmp[310], line[300]; path(p, sizeof p); snprintf(tmp, sizeof tmp, "%s.tmp", p); mkdir(cfg_dir(), 0700);
    FILE *in = fopen(p, "r"), *out = fopen(tmp, "w"); if (!out) { if (in) fclose(in); return; }
    size_t kl = strlen(key); int done = 0;
    while (in && fgets(line, sizeof line, in)) { if (!strncmp(line, key, kl) && line[kl] == '=') { fprintf(out, "%s=%s\n", key, val); done = 1; } else fputs(line, out); }
    if (!done) fprintf(out, "%s=%s\n", key, val);
    if (in) fclose(in);
    fclose(out); rename(tmp, p);
}
