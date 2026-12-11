/* Over-the-air updates: download a signed manifest, verify (Ed25519) and install changed files.
 * Non-blocking: ota_poll() is called every frame and drives a curl child process. */
#ifndef OTA_H
#define OTA_H
typedef enum { OTA_IDLE, OTA_CHECKING, OTA_UPTODATE, OTA_AVAILABLE, OTA_DOWNLOADING, OTA_READY, OTA_ERROR } OtaState;
typedef struct {
    OtaState state;
    char cur[24], new_ver[24];     /* installed / offered version ("20261204.2032") */
    char err[96];                  /* shown when state == OTA_ERROR */
    char notes[1024];               /* optional release note from the manifest */
    long long done, total;         /* bytes downloaded / to download */
    int silent;                    /* the check was automatic: don't show errors */
    int restart_msgd;              /* helper was replaced: launch.sh will restart it (flag file .miychat/restart_msgd) */
} Ota;
extern Ota O;
void ota_init(void);               /* reads the installed version */
void ota_check(int silent);        /* start a check (ignored while busy) */
void ota_install(void);            /* download + verify + install what the check found */
void ota_cancel(void);
int  ota_poll(void);               /* returns 1 if anything changed (redraw) */
int  ota_verify_sig(const unsigned char *msg, int len, const char *sig_hex);   /* 1 = good (exported for tests) */
#endif
