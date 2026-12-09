/* The shared config file (also read by msgd): key=value lines in $MIYCHAT_DIR/config. */
#ifndef CFG_H
#define CFG_H
const char *cfg_dir(void);
int cfg_get(const char *key, char *out, int cap, const char *def);   /* returns 1 if present */
int cfg_get_server(const char *key, char *out, int cap, const char *def);
int cfg_get_int(const char *key, int def);
void cfg_set_val(const char *key, const char *val);
#endif
