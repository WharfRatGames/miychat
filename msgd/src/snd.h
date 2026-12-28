/* Playing a WAV on the Miyoo. The same file is in msgd/src and miychat/src (a test compares them): the app plays its own scene sounds, msgd the message sounds. */
#ifndef SND_H
#define SND_H
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>

/* OnionOS's sound server reads plain 48 kHz stereo samples from a pipe. Writing them there ourselves starts at once and always plays to the end; its ffplay
 * often quits after 0.8 s of a longer sound (seen 2026-12-28: the chip had got 155648 of 1104000 bytes). -1 = no such pipe, nobody reads it, or another rate: use ffplay. */
static int snd_pipe(void) {
    const char *t = getenv("MIYCHAT_AUDIO_PIPE"), *p = t ? t : "/tmp/audio_fifo_server"; struct stat st; if (stat(p, &st) || !S_ISFIFO(st.st_mode)) return -1;
    if (!t) {                                                        /* a game may have set the chip to something else */
        FILE *f = fopen("/proc/mi_modules/mi_ao/mi_ao0", "r"); char l[256]; int ok = 0; if (!f) return -1;
        while (!ok && fgets(l, sizeof l, f)) { int r = 0; char bits[16] = "", ch[16] = ""; if (sscanf(l, "LineOut %d %15s %15s", &r, bits, ch) == 3) { ok = r == 48000 && !strcmp(bits, "16bit") && !strcmp(ch, "stereo") ? 1 : 2; } }
        fclose(f); if (ok != 1) return -1;
    }
    for (int i = 0; i < 15; i++) { int fd = open(p, O_WRONLY | O_NONBLOCK); if (fd >= 0) return fd; if (errno != ENXIO) return -1; usleep(20000); }          /* the server reopens it after each sound */
    return -1;
}
/* 0 = played, -1 = not possible this way (nothing was heard) */
static int snd_play(const char *wav, int start, int secs) {
    int in = open(wav, O_RDONLY); if (in < 0) return -1;
    unsigned char h[12], c[8], b[4096], f[16]; const unsigned char want[16] = { 1, 0, 2, 0, 0x80, 0xbb, 0, 0, 0, 0xee, 2, 0, 4, 0, 16, 0 }; int fmt = 0; long data = 0, len = 0;
    if (read(in, h, 12) == 12 && !memcmp(h, "RIFF", 4)) while (read(in, c, 8) == 8) {          /* 48 kHz, stereo, 16 bit; other blocks (LIST...) are skipped */
        long n = c[4] | c[5] << 8 | c[6] << 16 | (long)(c[7] & 0x7f) << 24, at = lseek(in, 0, SEEK_CUR);
        if (!memcmp(c, "fmt ", 4)) fmt = n >= 16 && read(in, f, 16) == 16 && !memcmp(f, want, 16);
        if (!memcmp(c, "data", 4)) { data = at; len = n; break; }
        if (lseek(in, at + n + (n & 1), SEEK_SET) < 0) break;
    }
    if (!fmt || !data) { close(in); return -1; }
    int out = snd_pipe(); if (out < 0) { close(in); return -1; }
    fcntl(out, F_SETFL, fcntl(out, F_GETFL) & ~O_NONBLOCK); fcntl(out, 1031 /* F_SETPIPE_SZ */, 4096);
    long left = secs * 192000L; if (left > len - start * 192000L) left = len - start * 192000L;
    lseek(in, data + start * 192000L, SEEK_SET); alarm(secs + 10);                    /* never hangs around if the server stops reading */
    for (ssize_t n; left > 0 && (n = read(in, b, left < (long)sizeof b ? (size_t)left : sizeof b)) > 0; left -= n)
        for (ssize_t o = 0; o < n; ) { ssize_t w = write(out, b + o, n - o); if (w < 0 && errno == EINTR) continue; if (w <= 0) { close(in); close(out); return 0; } o += w; }
    close(in); close(out); return 0;
}

/* what a forked child does: plays the sound and ends */
static void snd_child(const char *wav, int start, int secs) {
    signal(SIGTERM, SIG_DFL); signal(SIGINT, SIG_DFL); signal(SIGPIPE, SIG_DFL); signal(SIGALRM, SIG_DFL); prctl(PR_SET_NAME, "miysound");
    int nul = open("/dev/null", O_RDWR); if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
    for (int f = 3; f < 256; f++) close(f);
    if (nice(-10) == -1 && errno) {}                                  /* msgd runs at a low priority: the sound must not stutter */
    if (!snd_play(wav, start, secs)) _exit(0);
    char tl[12], ss[12]; snprintf(tl, sizeof tl, "%d", secs); snprintf(ss, sizeof ss, "%d", start);          /* the way OnionOS's own player goes */
    setenv("LD_LIBRARY_PATH", "/lib:/config/lib:/mnt/SDCARD/miyoo/lib:/mnt/SDCARD/.tmp_update/lib:/mnt/SDCARD/.tmp_update/lib/parasyte", 1); setenv("LD_PRELOAD", "/mnt/SDCARD/miyoo/lib/libpadsp.so", 1);
    execl("/mnt/SDCARD/.tmp_update/bin/ffplay", "ffplay", "-nodisp", "-autoexit", "-ss", ss, "-t", tl, "-loglevel", "quiet", wav, (char *)NULL);
    _exit(0);
}
#endif
