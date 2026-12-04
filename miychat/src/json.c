#include "json.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void ws(const char **p) { while (**p == ' ' || **p == '\n' || **p == '\t' || **p == '\r') (*p)++; }
static int hex4(const char *p) { int v = 0; for (int i = 0; i < 4; i++) { int c = tolower((unsigned char)p[i]); if (!isxdigit(c)) return -1; v = v * 16 + (c <= '9' ? c - '0' : c - 'a' + 10); } return v; }

static char *parse_str(const char **pp) {
    const char *p = *pp + 1; size_t cap = 16, n = 0; char *o = malloc(cap); if (!o) return NULL;
    while (*p && *p != '"') {
        if (n + 8 > cap) { cap *= 2; char *t = realloc(o, cap); if (!t) { free(o); return NULL; } o = t; }
        if (*p == '\\') {
            p++;
            if (*p == 'n') { o[n++] = '\n'; p++; } else if (*p == 't') { o[n++] = '\t'; p++; } else if (*p == 'r') { p++; }
            else if (*p == 'u') {
                int cp = hex4(p + 1); if (cp < 0) { free(o); return NULL; } p += 5;
                if (cp >= 0xD800 && cp < 0xDC00 && p[0] == '\\' && p[1] == 'u') { int lo = hex4(p + 2); if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); p += 6; } }
                if (cp < 0x80) o[n++] = cp;
                else if (cp < 0x800) { o[n++] = 0xC0 | (cp >> 6); o[n++] = 0x80 | (cp & 63); }
                else if (cp < 0x10000) { o[n++] = 0xE0 | (cp >> 12); o[n++] = 0x80 | ((cp >> 6) & 63); o[n++] = 0x80 | (cp & 63); }
                else { o[n++] = 0xF0 | (cp >> 18); o[n++] = 0x80 | ((cp >> 12) & 63); o[n++] = 0x80 | ((cp >> 6) & 63); o[n++] = 0x80 | (cp & 63); }
            } else o[n++] = *p++;
        } else o[n++] = *p++;
    }
    if (*p != '"') { free(o); return NULL; }
    o[n] = 0; *pp = p + 1; return o;
}

static J *parse_val(const char **p, int depth) {
    if (depth > 12) return NULL;
    ws(p); J *j = calloc(1, sizeof *j); if (!j) return NULL;
    if (**p == '"') { j->t = J_STR; j->s = parse_str(p); if (!j->s) { free(j); return NULL; } return j; }
    if (**p == '{' || **p == '[') {
        int obj = **p == '{'; j->t = obj ? J_OBJ : J_ARR; (*p)++; ws(p);
        J **tail = &j->child;
        if (**p == (obj ? '}' : ']')) { (*p)++; return j; }
        for (;;) {
            ws(p); char *key = NULL;
            if (obj) {
                if (**p != '"') goto bad;
                key = parse_str(p); if (!key) goto bad; ws(p);
                if (**p != ':') { free(key); goto bad; } (*p)++;
            }
            J *c = parse_val(p, depth + 1); if (!c) { free(key); goto bad; }
            c->key = key; *tail = c; tail = &c->next; ws(p);
            if (**p == ',') { (*p)++; continue; }
            if (**p == (obj ? '}' : ']')) { (*p)++; return j; }
            goto bad;
        }
    bad: j_free(j); return NULL;
    }
    if (!strncmp(*p, "true", 4)) { j->t = J_BOOL; j->n = 1; *p += 4; return j; }
    if (!strncmp(*p, "false", 5)) { j->t = J_BOOL; *p += 5; return j; }
    if (!strncmp(*p, "null", 4)) { *p += 4; return j; }
    char *e; double v = strtod(*p, &e); if (e == *p) { free(j); return NULL; }
    j->t = J_NUM; j->n = v; *p = e; return j;
}

J *j_parse(const char *text) { const char *p = text; J *j = parse_val(&p, 0); if (!j) return NULL; ws(&p); return j; }
void j_free(J *j) { while (j) { J *n = j->next; j_free(j->child); free(j->s); free(j->key); free(j); j = n; } }
const J *j_get(const J *o, const char *key) { if (!o || o->t != J_OBJ) return NULL; for (const J *c = o->child; c; c = c->next) if (c->key && !strcmp(c->key, key)) return c; return NULL; }
const char *j_str(const J *o, const char *key, const char *def) { const J *c = j_get(o, key); return c && c->t == J_STR ? c->s : def; }
long long j_int(const J *o, const char *key, long long def) { const J *c = j_get(o, key); return c && (c->t == J_NUM || c->t == J_BOOL) ? (long long)c->n : def; }
int j_bool(const J *o, const char *key, int def) { const J *c = j_get(o, key); return c && (c->t == J_BOOL || c->t == J_NUM) ? c->n != 0 : def; }

int j_escape(char *out, int cap, const char *s) {
    int n = 0;
    for (; *s && n + 8 < cap; s++) {
        unsigned char c = *s;
        if (c == '"' || c == '\\') { out[n++] = '\\'; out[n++] = c; }
        else if (c < 32) n += snprintf(out + n, 8, "\\u%04x", c);
        else out[n++] = c;
    }
    out[n] = 0; return n;
}
