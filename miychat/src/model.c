void gicon_scan(void);
#include "model.h"
#include "ipc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

Model M;
static Conv g_conv[MAX_FRIENDS]; static int g_nconv = 0;
static int g_cid = 0;

void model_init(void) { memset(&M, 0, sizeof M); snprintf(M.state, sizeof M.state, "offline"); g_nconv = 0; g_cid = 0; }

Friend *model_friend(const char *u) { for (int i = 0; i < M.nf; i++) if (!strcmp(M.f[i].user, u)) return &M.f[i]; return NULL; }

Conv *model_conv(const char *u) {
    for (int i = 0; i < g_nconv; i++) if (!strcmp(g_conv[i].with, u)) return &g_conv[i];
    if (g_nconv >= MAX_FRIENDS) return &g_conv[0];
    Conv *c = &g_conv[g_nconv++]; memset(c, 0, sizeof *c); snprintf(c->with, sizeof c->with, "%s", u); return c;
}

int model_idle_count(void) { int n = 0; for (int i = 0; i < M.nf; i++) n += !M.f[i].group && M.f[i].online && M.f[i].idle; return n; }
int friend_state(const Friend *f) { return !f || !f->online ? 0 : f->idle ? 2 : 1; }      /* 0 offline (red), 1 online (green), 2 idle (yellow) */
int model_online_count(void) { int n = 0; for (int i = 0; i < M.nf; i++) n += !M.f[i].group && M.f[i].online; return n; }

static void conv_add(Conv *c, const Msg *m) {
    for (int i = 0; i < c->n; i++) if (m->id && c->msgs[i].id == m->id) return;      /* duplicate */
    if (c->n == MAX_MSGS) { memmove(c->msgs, c->msgs + 1, (MAX_MSGS - 1) * sizeof(Msg)); c->n--; }
    c->msgs[c->n++] = *m;
}

static void set_preview(Friend *f, const char *text, long long ts, int mine) {
    if (!f) return;
    snprintf(f->preview, sizeof f->preview, "%s%.60s", mine ? "You: " : "", text); f->preview_ts = ts;
}

static void read_activity(Friend *f, const J *c) {      /* what the friend is playing and has played lately (the server only sends what they allow) */
    snprintf(f->playing, sizeof f->playing, "%s", j_str(c, "playing", "")); snprintf(f->system, sizeof f->system, "%s", j_str(c, "system", "")); f->since = j_int(c, "since", 0);
    snprintf(f->status, sizeof f->status, "%s", j_str(c, "status", "")); snprintf(f->bio, sizeof f->bio, "%s", j_str(c, "bio", "")); f->icon = (int)j_int(c, "icon", 0); f->bg = (int)j_int(c, "bg", 1);
    f->idle = j_bool(c, "idle", 0); f->idle_since = j_int(c, "idle_since", 0);
    f->nrecent = 0; const J *r = j_get(c, "recent");
    for (const J *x = r ? r->child : NULL; x && f->nrecent < 5; x = x->next) {
        Played *p = &f->recent[f->nrecent++]; snprintf(p->game, sizeof p->game, "%s", j_str(x, "game", "")); snprintf(p->system, sizeof p->system, "%s", j_str(x, "system", "")); p->ts = j_int(x, "ts", 0); p->total = j_int(x, "total", -1); p->d14 = j_int(x, "d14", -1); p->now = j_bool(x, "now", 0); snprintf(p->icon, sizeof p->icon, "%s", j_str(x, "icon", ""));
    }
}

static void read_own_profile(const J *ev) {                 /* hello / friends / profile: my status, bio and recent activity */
    if (j_get(ev, "my_status")) snprintf(M.my_status, sizeof M.my_status, "%s", j_str(ev, "my_status", ""));
    if (j_get(ev, "my_icon")) { M.my_icon = (int)j_int(ev, "my_icon", 0); M.my_bg = (int)j_int(ev, "my_bg", 1); }
    if (j_get(ev, "my_bio")) snprintf(M.my_bio, sizeof M.my_bio, "%s", j_str(ev, "my_bio", ""));
    const J *r = j_get(ev, "my_recent"); if (!r) return;
    M.my_nrecent = 0;
    for (const J *x = r->child; x && M.my_nrecent < 5; x = x->next) {
        Played *p = &M.my_recent[M.my_nrecent++]; snprintf(p->game, sizeof p->game, "%s", j_str(x, "game", "")); snprintf(p->system, sizeof p->system, "%s", j_str(x, "system", "")); p->ts = j_int(x, "ts", 0); p->total = j_int(x, "total", -1); p->d14 = j_int(x, "d14", -1); p->now = j_bool(x, "now", 0); snprintf(p->icon, sizeof p->icon, "%s", j_str(x, "icon", ""));
    }
    gicon_scan();                                                  /* games with no icon: send our cover picture for them */
}

/* a group chat from the server (roster or a "group" frame): one row in the friends list, user "#<gid>" */
static void read_group(const J *g) {
    long long gid = j_int(g, "gid", 0); if (gid <= 0) return;
    char key[20]; snprintf(key, sizeof key, "#%lld", gid);
    Friend *f = model_friend(key);
    if (!f) { if (M.nf >= MAX_FRIENDS) return; f = &M.f[M.nf++]; memset(f, 0, sizeof *f); snprintf(f->user, sizeof f->user, "%s", key); }
    f->group = 1; f->gid = (int)gid; snprintf(f->display, sizeof f->display, "%s", j_str(g, "name", "Group")); snprintf(f->owner, sizeof f->owner, "%s", j_str(g, "owner", ""));
    Friend was = *f;                                         /* the member list does not say who has read what: keep what we know */
    f->ngm = 0; f->online = 0; const J *ms = j_get(g, "members");
    for (const J *x = ms ? ms->child : NULL; x && f->ngm < MAX_GM; x = x->next) {
        snprintf(f->gm[f->ngm].user, 20, "%s", j_str(x, "user", "")); snprintf(f->gm[f->ngm].display, 24, "%s", j_str(x, "display", j_str(x, "user", ""))); f->gm[f->ngm].online = j_bool(x, "online", 0);
        f->gm[f->ngm].since = j_int(x, "since", 0);
        f->gm[f->ngm].upto = 0; for (int i = 0; i < was.ngm; i++) if (!strcasecmp(was.gm[i].user, f->gm[f->ngm].user)) f->gm[f->ngm].upto = was.gm[i].upto;
        if (f->gm[f->ngm].online && strcasecmp(f->gm[f->ngm].user, M.user)) f->online = 1;
        f->ngm++;
    }
    f->unread = (int)j_int(g, "unread", 0); f->last_seen = j_int(g, "last", 0);
}
static const char *gm_name(const Friend *g, const char *user) {
    if (g) for (int i = 0; i < g->ngm; i++) if (!strcasecmp(g->gm[i].user, user)) return g->gm[i].display;
    return user;
}

static void apply_roster(const J *ev) {
    static Friend old[MAX_FRIENDS]; int nold = M.nf; memcpy(old, M.f, sizeof(Friend) * nold);
    M.nf = 0; M.ni = M.no = 0;
    for (const J *c = j_get(ev, "friends") ? j_get(ev, "friends")->child : NULL; c && M.nf < MAX_FRIENDS; c = c->next) {
        Friend *f = &M.f[M.nf++]; memset(f, 0, sizeof *f);
        snprintf(f->user, sizeof f->user, "%s", j_str(c, "user", "")); snprintf(f->display, sizeof f->display, "%s", j_str(c, "display", f->user));
        read_activity(f, c);
        f->ra = j_bool(c, "ra", 0); f->online = j_bool(c, "online", 0); f->last_seen = j_int(c, "last_seen", 0);
        for (int i = 0; i < nold; i++) if (!strcmp(old[i].user, f->user)) { f->unread = old[i].unread; snprintf(f->preview, sizeof f->preview, "%s", old[i].preview); f->preview_ts = old[i].preview_ts; }
    }
    for (const J *c = j_get(ev, "groups") ? j_get(ev, "groups")->child : NULL; c && M.nf < MAX_FRIENDS; c = c->next) read_group(c);
    for (int k = 0; k < M.nf; k++) if (M.f[k].group) for (int o = 0; o < nold; o++) if (!strcmp(old[o].user, M.f[k].user))          /* who has read what: only the history and "group_read" say it, so carry it over */
        for (int i = 0; i < M.f[k].ngm; i++) for (int j = 0; j < old[o].ngm; j++) if (!strcasecmp(old[o].gm[j].user, M.f[k].gm[i].user)) M.f[k].gm[i].upto = old[o].gm[j].upto;
    for (const J *c = j_get(ev, "muted") ? j_get(ev, "muted")->child : NULL; c; c = c->next) if (c->t == J_STR) { Friend *f = model_friend(c->s); if (f) f->muted = 1; }
    for (const J *c = j_get(ev, "incoming") ? j_get(ev, "incoming")->child : NULL; c && M.ni < MAX_REQ; c = c->next) if (c->t == J_STR) snprintf(M.incoming[M.ni++], 20, "%s", c->s);
    for (const J *c = j_get(ev, "outgoing") ? j_get(ev, "outgoing")->child : NULL; c && M.no < MAX_REQ; c = c->next) if (c->t == J_STR) snprintf(M.outgoing[M.no++], 20, "%s", c->s);
}

static void apply_msg_row(Conv *c, const J *r, const char *me) {
    Msg m; memset(&m, 0, sizeof m);
    m.id = j_int(r, "id", 0); snprintf(m.from, sizeof m.from, "%s", j_str(r, "from", "")); snprintf(m.text, sizeof m.text, "%s", j_str(r, "text", ""));
    m.ts = j_int(r, "ts", 0); m.mine = !strcasecmp(m.from, me);       /* names are case-insensitive: the config may hold "Finkleroy" while the server says "finkleroy" */
    m.state = m.mine ? (j_bool(r, "read", 0) ? 3 : j_bool(r, "delivered", 0) ? 2 : 1) : 3; m.sys = j_bool(r, "sys", 0);
    conv_add(c, &m);
}

/* ---------- file transfers ---------- */
Xfer *model_xfer(const char *xid) { if (!xid || !*xid) return NULL; for (int i = 0; i < M.nx; i++) if (!strcmp(M.x[i].xid, xid)) return &M.x[i]; return NULL; }
Xfer *model_xfer_cid(int cid) { if (!cid) return NULL; for (int i = M.nx - 1; i >= 0; i--) if (M.x[i].out && M.x[i].cid == cid) return &M.x[i]; return NULL; }
Xfer *model_xfer_first_offer(void) { for (int i = 0; i < M.nx; i++) if (!M.x[i].out && M.x[i].st == XS_OFFER && !M.x[i].later) return &M.x[i]; return NULL; }
Xfer *model_xfer_pending(const char *peer) { for (int i = 0; i < M.nx; i++) if (!M.x[i].out && M.x[i].st == XS_OFFER && !strcmp(M.x[i].peer, peer)) return &M.x[i]; return NULL; }
Xfer *model_xfer_live(const char *peer) {
    for (int i = M.nx - 1; i >= 0; i--) { Xfer *x = &M.x[i]; if (strcmp(x->peer, peer)) continue; if (x->st <= XS_P2PFAIL) return x; }
    return NULL;
}
static Xfer *xfer_new(void) {
    if (M.nx == MAX_X) {                                  /* drop the oldest finished one (else the oldest) */
        int k = 0; for (int i = 0; i < M.nx; i++) if (M.x[i].st > XS_P2PFAIL) { k = i; break; }
        memmove(&M.x[k], &M.x[k + 1], (size_t)(M.nx - k - 1) * sizeof(Xfer)); M.nx--;
    }
    Xfer *x = &M.x[M.nx++]; memset(x, 0, sizeof *x); return x;
}
static Xfer *xfer_for(const J *ev) {                       /* the transfer an event is about */
    Xfer *x = model_xfer(j_str(ev, "xid", ""));
    if (!x && !strcmp(j_str(ev, "dir", "out"), "out")) x = model_xfer_cid((int)j_int(ev, "cid", 0));
    return x;
}
static int apply_file(const char *t, const J *ev) {
    Xfer *x;
    if (!strcmp(t, "file_queued")) {
        x = xfer_new(); x->out = 1; x->st = XS_HASH; x->cid = (int)j_int(ev, "cid", 0); x->size = j_int(ev, "size", 0);
        snprintf(x->name, sizeof x->name, "%s", j_str(ev, "name", "")); snprintf(x->peer, sizeof x->peer, "%s", j_str(ev, "to", "")); x->t0 = net_now();
    } else if (!strcmp(t, "file_offered")) {
        x = model_xfer_cid((int)j_int(ev, "cid", 0)); if (!x) return 0;
        snprintf(x->xid, sizeof x->xid, "%s", j_str(ev, "xid", "")); x->relay_ok = j_bool(ev, "relay_ok", 0); x->st = XS_WAIT;
    } else if (!strcmp(t, "file_offer")) {
        const char *id = j_str(ev, "xid", ""); if (model_xfer(id)) return 0;       /* msgd resends offers when the app attaches */
        x = xfer_new(); snprintf(x->xid, sizeof x->xid, "%s", id); snprintf(x->peer, sizeof x->peer, "%s", j_str(ev, "from", ""));
        snprintf(x->name, sizeof x->name, "%s", j_str(ev, "name", "")); x->size = j_int(ev, "size", 0); x->st = XS_OFFER; x->t0 = net_now();
        Friend *f = model_friend(x->peer); if (f) { f->unread++; char pv[64]; snprintf(pv, sizeof pv, "sent you a file: %s", x->name); set_preview(f, pv, net_now(), 0); }
    } else if (!(x = xfer_for(ev))) return 0;
    else if (!strcmp(t, "file_accepted")) { x->st = XS_ACTIVE; x->t0 = net_now(); }
    else if (!strcmp(t, "file_declined")) x->st = XS_DECLINED;
    else if (!strcmp(t, "file_cancelled")) x->st = XS_CANCELLED;
    else if (!strcmp(t, "file_p2p_failed")) { x->st = XS_P2PFAIL; x->relay_ok = j_bool(ev, "relay_ok", 0); }
    else if (!strcmp(t, "file_progress")) {
        long long now = net_now(), d = j_int(ev, "done", 0);
        if (x->st != XS_ACTIVE) { x->st = XS_ACTIVE; x->t0 = now; x->t_last = now; x->b_last = d; }
        if (now > x->t_last) { double r = (double)(d - x->b_last) / (double)(now - x->t_last); x->rate = x->rate > 0 ? x->rate * 0.5 + r * 0.5 : r; x->t_last = now; x->b_last = d; }
        x->done = d; if (j_int(ev, "total", 0)) x->size = j_int(ev, "total", 0); snprintf(x->mode, sizeof x->mode, "%s", j_str(ev, "mode", ""));
    } else if (!strcmp(t, "file_done")) {
        x->st = XS_DONE; x->done = x->size; if (j_str(ev, "path", "")[0]) snprintf(x->path, sizeof x->path, "%s", j_str(ev, "path", "")); if (j_str(ev, "mode", "")[0]) snprintf(x->mode, sizeof x->mode, "%s", j_str(ev, "mode", ""));
    } else if (!strcmp(t, "file_failed")) { x->st = XS_FAILED; snprintf(x->reason, sizeof x->reason, "%s", j_str(ev, "reason", "")); }
    else return 0;
    if (x->st >= XS_DONE) x->t_last = net_now();          /* when it finished (the chat card fades after a minute) */
    return 1;
}

int model_file_send(const char *to, const char *path) {
    static int cid = 1000; char ep[500], line[700]; j_escape(ep, sizeof ep, path);
    snprintf(line, sizeof line, "{\"t\":\"file_send\",\"to\":\"%s\",\"path\":\"%s\",\"cid\":%d}", to, ep, ++cid); ipc_send(line); return cid;
}
void model_file_accept(Xfer *x, const char *dir, int mode) {
    char ed[500], line[700]; j_escape(ed, sizeof ed, dir);
    snprintf(line, sizeof line, "{\"t\":\"file_accept\",\"xid\":\"%s\",\"dir\":\"%s\",\"mode\":%d}", x->xid, ed, mode); ipc_send(line);
    x->st = XS_ACTIVE; x->t0 = net_now(); x->done = 0; M.seq++;
}
void model_file_simple(const char *t, const Xfer *x) { char line[120]; snprintf(line, sizeof line, "{\"t\":\"%s\",\"xid\":\"%s\"}", t, x->xid); ipc_send(line); }

long long net_now(void) { return (long long)time(NULL) + M.clock_off; }

int model_apply(const J *ev) {
    const char *t = j_str(ev, "t", "");
    if ((!strcmp(t, "hello") || !strcmp(t, "friends")) && j_int(ev, "now", 0) > 1700000000) M.clock_off = j_int(ev, "now", 0) - (long long)time(NULL);
    if ((!strcmp(t, "hello") || !strcmp(t, "friends")) && !getenv("MC_TZ_FIXED")) {     /* the server says which timezone this device is in (from its address) */
        const char *z = j_str(ev, "tz", "");
        if (z[0] && strlen(z) < 64 && strcmp(z, getenv("TZ") ? getenv("TZ") : "")) { setenv("TZ", z, 1); tzset(); M.seq++; }
    }
    if (!strcmp(t, "status")) {
        snprintf(M.state, sizeof M.state, "%s", j_str(ev, "state", "offline")); snprintf(M.user, sizeof M.user, "%s", j_str(ev, "user", ""));
        M.msgd_up = 1; if (strcmp(M.state, "not_logged_in")) M.busy = 0;
    } else if (!strcmp(t, "auth_ok")) { snprintf(M.user, sizeof M.user, "%s", j_str(ev, "user", M.user)); M.busy = 0; }
    else if (!strcmp(t, "hello") || !strcmp(t, "friends")) { apply_roster(ev); read_own_profile(ev); if (j_get(ev, "ra_user")) snprintf(M.ra_user, sizeof M.ra_user, "%s", j_str(ev, "ra_user", "")); if (j_get(ev, "has_email")) { M.has_email = j_bool(ev, "has_email", 0); snprintf(M.email, sizeof M.email, "%s", j_str(ev, "email", "")); snprintf(M.pending_email, sizeof M.pending_email, "%s", j_str(ev, "pending_email", "")); } }
    else if (!strncmp(t, "file_", 5)) { if (!apply_file(t, ev)) return 0; }
    else if (!strcmp(t, "ra_set")) snprintf(M.ra_user, sizeof M.ra_user, "%s", j_str(ev, "user", ""));
    else if (!strcmp(t, "profile")) read_own_profile(ev);
    else if (!strcmp(t, "email_set")) { M.has_email = j_bool(ev, "has_email", 0); snprintf(M.email, sizeof M.email, "%s", j_str(ev, "email", "")); snprintf(M.pending_email, sizeof M.pending_email, "%s", j_str(ev, "pending_email", "")); }
    else if (!strcmp(t, "email_code_sent")) snprintf(M.pending_email, sizeof M.pending_email, "%s", j_str(ev, "email", ""));
    else if (!strcmp(t, "presence")) {
        Friend *f = model_friend(j_str(ev, "user", ""));
        if (f) { f->ra = j_bool(ev, "ra", 0); f->online = j_bool(ev, "online", 0); f->last_seen = j_int(ev, "last_seen", f->last_seen); read_activity(f, ev); }
    } else if (!strcmp(t, "msg")) {
        const char *from = j_str(ev, "from", ""); Conv *c = model_conv(from); Msg m; memset(&m, 0, sizeof m);
        m.id = j_int(ev, "id", 0); snprintf(m.from, sizeof m.from, "%s", from); snprintf(m.text, sizeof m.text, "%s", j_str(ev, "text", "")); m.ts = j_int(ev, "ts", 0); m.state = 3;
        conv_add(c, &m); Friend *f = model_friend(from); if (f) { f->unread++; set_preview(f, m.text, m.ts, 0); }
    } else if (!strcmp(t, "muted")) {
        for (int i = 0; i < M.nf; i++) M.f[i].muted = 0;
        for (const J *c = j_get(ev, "keys") ? j_get(ev, "keys")->child : NULL; c; c = c->next) if (c->t == J_STR) { Friend *f = model_friend(c->s); if (f) f->muted = 1; }
    } else if (!strcmp(t, "group")) {
        read_group(ev);
    } else if (!strcmp(t, "group_gone")) {
        char key[20]; snprintf(key, sizeof key, "#%lld", j_int(ev, "gid", 0));
        for (int i = 0; i < M.nf; i++) if (!strcmp(M.f[i].user, key)) { memmove(&M.f[i], &M.f[i + 1], (size_t)(M.nf - i - 1) * sizeof(Friend)); M.nf--; break; }
        Conv *c = model_conv(key); c->n = 0; c->loaded = 0;
    } else if (!strcmp(t, "gmsg")) {
        char key[20]; snprintf(key, sizeof key, "#%lld", j_int(ev, "gid", 0)); Friend *g = model_friend(key); Conv *c = model_conv(key); Msg m; memset(&m, 0, sizeof m);
        m.id = j_int(ev, "id", 0); snprintf(m.from, sizeof m.from, "%s", j_str(ev, "from", "")); snprintf(m.text, sizeof m.text, "%s", j_str(ev, "text", "")); m.ts = j_int(ev, "ts", 0);
        m.sys = j_bool(ev, "sys", 0); m.mine = !strcasecmp(m.from, M.user); m.state = m.mine ? 1 : 3;
        conv_add(c, &m);
        if (g) { if (!m.mine && !m.sys) g->unread++; char pv[64]; if (m.sys) snprintf(pv, sizeof pv, "%s", m.text); else snprintf(pv, sizeof pv, "%s: %s", gm_name(g, m.from), m.text); set_preview(g, pv, m.ts, 0); }
    } else if (!strcmp(t, "group_history")) {
        char key[20]; snprintf(key, sizeof key, "#%lld", j_int(ev, "gid", 0)); Conv *c = model_conv(key); const J *arr = j_get(ev, "msgs");
        for (const J *r = arr ? arr->child : NULL; r; r = r->next) apply_msg_row(c, r, M.user);
        for (int i = 1; i < c->n; i++) { Msg x = c->msgs[i]; int k = i - 1; while (k >= 0 && c->msgs[k].id && x.id && c->msgs[k].id > x.id) { c->msgs[k + 1] = c->msgs[k]; k--; } c->msgs[k + 1] = x; }
        c->loaded = 1;
        Friend *g = model_friend(key); const J *rd = j_get(ev, "reads");
        if (g && rd) for (int i = 0; i < g->ngm; i++) { long long up = j_int(rd, g->gm[i].user, 0); if (up > g->gm[i].upto) g->gm[i].upto = up; }
    } else if (!strcmp(t, "group_read")) {
        char key[20]; snprintf(key, sizeof key, "#%lld", j_int(ev, "gid", 0)); Friend *g = model_friend(key); const char *by = j_str(ev, "by", ""); long long up = j_int(ev, "upto", 0);
        if (g && !strcasecmp(by, M.user)) g->unread = 0;                                          /* read on another device */
        else if (g) for (int i = 0; i < g->ngm; i++) if (!strcasecmp(g->gm[i].user, by) && up > g->gm[i].upto) g->gm[i].upto = up;
    } else if (!strcmp(t, "sent") || !strcmp(t, "group_sent")) {
        int cid = (int)j_int(ev, "cid", 0);
        for (int i = 0; i < g_nconv; i++) for (int k = 0; k < g_conv[i].n; k++) { Msg *m = &g_conv[i].msgs[k]; if (m->mine && m->cid == cid && m->state == 0) { m->id = j_int(ev, "id", 0); m->ts = j_int(ev, "ts", m->ts); m->state = 1; } }
    } else if (!strcmp(t, "delivered") || !strcmp(t, "read")) {
        long long id = j_int(ev, "id", 0), upto = j_int(ev, "upto", 0); int rd = !strcmp(t, "read");
        for (int i = 0; i < g_nconv; i++) for (int k = 0; k < g_conv[i].n; k++) {
            Msg *m = &g_conv[i].msgs[k]; if (!m->mine || !m->id) continue;
            if (rd ? (m->id <= upto && !strcmp(g_conv[i].with, j_str(ev, "by", ""))) : m->id == id) { int s = rd ? 3 : 2; if (m->state < s) m->state = s; }
        }
    } else if (!strcmp(t, "history")) {
        Conv *c = model_conv(j_str(ev, "with", "")); const J *arr = j_get(ev, "msgs");
        for (const J *r = arr ? arr->child : NULL; r; r = r->next) apply_msg_row(c, r, M.user);
        /* keep chronological order */
        for (int i = 1; i < c->n; i++) { Msg x = c->msgs[i]; int k = i - 1; while (k >= 0 && c->msgs[k].id && x.id && c->msgs[k].id > x.id) { c->msgs[k + 1] = c->msgs[k]; k--; } c->msgs[k + 1] = x; }
        c->loaded = 1;
        Friend *f = model_friend(c->with); if (f && c->n && !f->preview[0]) set_preview(f, c->msgs[c->n - 1].text, c->msgs[c->n - 1].ts, c->msgs[c->n - 1].mine);
    } else if (!strcmp(t, "error")) {
        snprintf(M.err_code, sizeof M.err_code, "%s", j_str(ev, "code", "")); snprintf(M.err_msg, sizeof M.err_msg, "%s", j_str(ev, "msg", "")); M.err_seq++; M.busy = 0;
        int cid = (int)j_int(ev, "ref", 0);
        if (cid) for (int i = 0; i < g_nconv; i++) for (int k = 0; k < g_conv[i].n; k++) if (g_conv[i].msgs[k].mine && g_conv[i].msgs[k].cid == cid && g_conv[i].msgs[k].state == 0) g_conv[i].msgs[k].state = -1;   /* failed */
    } else if (!strcmp(t, "friend_req") || !strcmp(t, "friend_ok")) { /* a fresh roster follows from the server */ }
    else return 0;
    M.seq++; return 1;
}

void model_send_text(const char *to, const char *text) {
    Conv *c = model_conv(to); Msg m; memset(&m, 0, sizeof m);
    m.mine = 1; m.cid = ++g_cid; snprintf(m.from, sizeof m.from, "%s", M.user); snprintf(m.text, sizeof m.text, "%s", text); m.ts = net_now();
    conv_add(c, &m); set_preview(model_friend(to), text, m.ts, 1);
    char et[600], line[800]; j_escape(et, sizeof et, text);
    if (to[0] == '#') snprintf(line, sizeof line, "{\"t\":\"group_send\",\"gid\":%s,\"text\":\"%s\",\"cid\":%d}", to + 1, et, m.cid);
    else snprintf(line, sizeof line, "{\"t\":\"send\",\"to\":\"%s\",\"text\":\"%s\",\"cid\":%d}", to, et, m.cid);
    if (ipc_send(line) < 0) c->msgs[c->n - 1].state = -1;
    M.seq++;
}

void model_group_make(const char *name, const char (*users)[20], int n) {
    char en[100], mem[400] = "", line[600]; j_escape(en, sizeof en, name);
    for (int i = 0; i < n; i++) { size_t l = strlen(mem); snprintf(mem + l, sizeof mem - l, "%s\"%s\"", i ? "," : "", users[i]); }
    snprintf(line, sizeof line, "{\"t\":\"group_create\",\"name\":\"%s\",\"members\":[%s]}", en, mem); ipc_send(line);
}
void model_mute(const char *key, int on) {
    char line[100]; snprintf(line, sizeof line, "{\"t\":\"chat_mute\",\"key\":\"%s\",\"on\":%s}", key, on ? "true" : "false"); ipc_send(line);
    Friend *f = model_friend(key); if (f) f->muted = on; M.seq++;
}
void model_group_add(int gid, const char *user) { char line[160]; snprintf(line, sizeof line, "{\"t\":\"group_add\",\"gid\":%d,\"user\":\"%s\"}", gid, user); ipc_send(line); }
void model_group_leave(int gid) { char line[80]; snprintf(line, sizeof line, "{\"t\":\"group_leave\",\"gid\":%d}", gid); ipc_send(line); }

void model_open_chat(const char *user) {
    Conv *c = model_conv(user); Friend *f = model_friend(user); char line[160];
    if (f) f->unread = 0;
    if (user[0] == '#') {                                    /* a group: its history, and everything in it counts as read */
        snprintf(line, sizeof line, "{\"t\":\"group_history\",\"gid\":%s,\"limit\":60}", user + 1); ipc_send(line);
        long long lg = 0; for (int i = 0; i < c->n; i++) if (c->msgs[i].id > lg) lg = c->msgs[i].id;
        if (lg) { snprintf(line, sizeof line, "{\"t\":\"group_read\",\"gid\":%s,\"upto\":%lld}", user + 1, lg); ipc_send(line); }
        return;
    }
    snprintf(line, sizeof line, "{\"t\":\"history\",\"with\":\"%s\",\"limit\":60}", user); ipc_send(line);
    long long last = 0; for (int i = 0; i < c->n; i++) if (!c->msgs[i].mine && c->msgs[i].id > last) last = c->msgs[i].id;
    if (last) { snprintf(line, sizeof line, "{\"t\":\"read\",\"with\":\"%s\",\"upto\":%lld}", user, last); ipc_send(line); }
}

void model_login(const char *kind, const char *user, const char *pass) {
    char eu[80], ep[300], line[500]; j_escape(eu, sizeof eu, user); j_escape(ep, sizeof ep, pass);
    snprintf(line, sizeof line, "{\"t\":\"%s\",\"user\":\"%s\",\"pass\":\"%s\"}", kind, eu, ep);
    M.err_code[0] = 0; M.err_msg[0] = 0;
    if (ipc_send(line) == 0) M.busy = 1; else { snprintf(M.err_msg, sizeof M.err_msg, "Can't reach the message helper"); snprintf(M.err_code, sizeof M.err_code, "no_msgd"); M.err_seq++; }
    M.seq++;
}
