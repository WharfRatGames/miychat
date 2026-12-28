/* The app's own sounds (bank and trade scenes): played by the app itself, no helper needed. key: the setting that turns it off ("sound" = Message sound, "charge_sound" = Charging sounds). */
#include "snd.h"
#include "cfg.h"
#include "ui.h"
#include <sys/wait.h>

static pid_t cur;
int ui_sound_busy(void) { if (cur > 0 && waitpid(cur, NULL, WNOHANG) != 0) cur = 0; return cur > 0; }
void ui_sound(const char *name, int start, int secs, const char *key) {
    if (!cfg_get_int(key, 1)) return;
    if (cur > 0) { if (waitpid(cur, NULL, WNOHANG) == 0) { kill(cur, SIGTERM); waitpid(cur, NULL, 0); } cur = 0; }          /* a new sound cuts the old one short */
    const char *as = getenv("MC_ASSETS"), *lg = getenv("MIYCHAT_SOUND_LOG"); char wav[400]; struct stat st; snprintf(wav, sizeof wav, "%s/%s.wav", as && *as ? as : ".", name);
    if (lg) { FILE *f = fopen(lg, "a"); if (f) { fprintf(f, "SOUND|%s@%d\n", name, start); fclose(f); } }
    if (stat(wav, &st)) return;
    pid_t p = fork(); if (p == 0) snd_child(wav, start, secs);
    if (p > 0) cur = p;
}
