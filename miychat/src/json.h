/* Tiny JSON reader for msgd's line protocol (objects, arrays, strings, numbers, bools). */
#ifndef JSON_H
#define JSON_H
typedef enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ } JType;
typedef struct J { JType t; double n; char *s; char *key; struct J *child, *next; } J;
J *j_parse(const char *text);                       /* NULL on error; free with j_free */
void j_free(J *j);
const J *j_get(const J *obj, const char *key);
const char *j_str(const J *obj, const char *key, const char *def);
long long j_int(const J *obj, const char *key, long long def);
int j_bool(const J *obj, const char *key, int def);
int j_escape(char *out, int cap, const char *s);    /* JSON-escape s into out (no quotes); returns length */
#endif
