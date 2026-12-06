/*
 * TurkishDPI - pure decisions of the automatic updater (see updplan.h).
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#include <stdio.h>
#include <string.h>
#include "updplan.h"
#include "updpkg.h"

const updplan_item_t UPDPLAN_ITEMS[UPDPLAN_NITEMS] = {
    { "TurkishDPI.exe", UPDPLAN_EXE },
    { "WinDivert.dll", UPDPLAN_WINDIVERT },
    { "WinDivert64.sys", UPDPLAN_WINDIVERT },
    { "WinDivert32.sys", UPDPLAN_WINDIVERT },
    { "LICENSE", UPDPLAN_TEXT },
    { "NOTICE", UPDPLAN_TEXT },
    { "THIRD_PARTY_LICENSES.txt", UPDPLAN_TEXT },
    { "WinDivert-LICENSE.txt", UPDPLAN_TEXT },
    { "BENIOKU.txt", UPDPLAN_TEXT },
};

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; }

int updplan_item_index(const char *name) {
    for (int i = 0; i < UPDPLAN_NITEMS; i++) {
        const char *a = UPDPLAN_ITEMS[i].name, *b = name;
        while (*a && *b && lower((unsigned char)*a) == lower((unsigned char)*b)) { a++; b++; }
        if (!*a && !*b) return i;
    }
    return -1;
}

/* ---------- schedule ---------- */
uint64_t updplan_wait_s(int fails, uint32_t rnd) {
    uint64_t base = fails <= 0 ? UPDPLAN_INTERVAL_S
                  : fails == 1 ? UPDPLAN_BACKOFF1_S
                  : fails == 2 ? UPDPLAN_BACKOFF2_S : UPDPLAN_BACKOFF3_S;
    uint64_t j = base / 12;                       /* +- j */
    return base - j + (uint64_t)rnd % (2 * j + 1);
}

uint64_t updplan_next_check(uint64_t now, uint64_t last, int fails, uint32_t rnd) {
    uint64_t next;
    if (last == 0 || last > now) return now;      /* never, or the clock went back */
    next = last + updplan_wait_s(fails, rnd);
    return next < now ? now : next;
}

/* ---------- moment ---------- */
int updplan_moment(const updplan_facts_t *f) {
    /* nothing ever runs next to the conflicting-service question */
    if (f->conflict_hold) return UPDPLAN_WAIT_BUSY;
    /* a click is the user's decision; its command interrupts whatever the
     * controller does (which finishes an interrupted start first) */
    if (f->user_asked) return UPDPLAN_INSTALL;
    if (!f->auto_mode) return UPDPLAN_WAIT_OFF;
    if (f->next_start_only) return UPDPLAN_WAIT_NEXT_START;
    if (f->controller_busy) return UPDPLAN_WAIT_BUSY;
    /* nobody at the screen (locked, screen saver, another user) - and not
     * just for a moment */
    if (f->quns == UPDPLAN_QUNS_NOT_PRESENT)
        return f->not_present_ms >= UPDPLAN_LOCKED_MS ? UPDPLAN_INSTALL : UPDPLAN_WAIT_LOCKING;
    /* a game or a presentation never gets an engine restart */
    if (f->quns == UPDPLAN_QUNS_BUSY || f->quns == UPDPLAN_QUNS_RUNNING_D3D_FULL_SCREEN ||
        f->quns == UPDPLAN_QUNS_PRESENTATION_MODE || f->quns == UPDPLAN_QUNS_APP)
        return UPDPLAN_WAIT_FULLSCREEN;
    /* the user is in our window: "Şimdi kur" is offered there instead */
    if (f->window_in_use) return UPDPLAN_WAIT_WINDOW;
    /* an always-on, never-locked machine: after a week, an hour without
     * keyboard or mouse on the bare desktop (a windowed game played with a
     * gamepad has its own window in front) */
    if (f->staged_ms >= UPDPLAN_OVERDUE_MS && f->idle_ms >= UPDPLAN_IDLE_MS &&
        f->quns == UPDPLAN_QUNS_ACCEPTS_NOTIFICATIONS && f->shell_foreground)
        return UPDPLAN_INSTALL;
    return UPDPLAN_WAIT_PRESENT;
}

const char *updplan_moment_name(int m) {
    switch (m) {
    case UPDPLAN_INSTALL:         return "install";
    case UPDPLAN_WAIT_OFF:        return "waiting: automatic updates off";
    case UPDPLAN_WAIT_BUSY:       return "waiting: the controller is busy";
    case UPDPLAN_WAIT_NEXT_START: return "waiting: the next start (gave up in this run)";
    case UPDPLAN_WAIT_FULLSCREEN: return "waiting: full-screen application";
    case UPDPLAN_WAIT_WINDOW:     return "waiting: our window is in use";
    case UPDPLAN_WAIT_LOCKING:    return "waiting: locked for less than a minute";
    case UPDPLAN_WAIT_PRESENT:    return "waiting: the user is present (installs when locked or at the next start)";
    default:                      return "?";
    }
}

int updplan_show_failure(int user_asked, int fails) {
    return fails > 0 && (user_asked || fails >= UPDPLAN_SHOW_FAILS);
}

int updplan_fails_after(int fails, int result) {
    if (result != UPDPLAN_R_FAILED) return 0;
    if (fails < 0) fails = 0;
    return fails >= UPDPLAN_FAILS_CAP ? UPDPLAN_FAILS_CAP : fails + 1;
}

int updplan_repair_at_start(int started_by_update, int selftest) {
    return !started_by_update && !selftest;
}

/* ---------- install journal ---------- */
static int next_line(const char **p, const char *end, const char **ls, size_t *ll);
static const char JHDR[] = "TurkishDPI update journal ";
static const char HEXD[] = "0123456789abcdef";

static int jhex(int c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* n lowercase hex digits at s into *v (n <= 16) */
static int jhex_u64(const char *s, size_t n, uint64_t *v) {
    uint64_t x = 0;
    for (size_t i = 0; i < n; i++) {
        int h = jhex((unsigned char)s[i]);
        if (h < 0) return 0;
        x = x << 4 | (uint64_t)h;
    }
    *v = x;
    return 1;
}

/* "<8 hex> <16 hex> <64 hex>" at [*q, le); then end of line (last) or one
 * space. */
static int jfid(const char **q, const char *le, updplan_fid_t *f, int last) {
    const char *s = *q;
    uint64_t v;
    if (le - s < 8 + 1 + 16 + 1 + 64) return 0;
    if (!jhex_u64(s, 8, &v) || s[8] != ' ') return 0;
    f->vol = (uint32_t)v;
    if (!jhex_u64(s + 9, 16, &f->id) || s[25] != ' ') return 0;
    s += 26;
    for (int i = 0; i < 32; i++) {
        int h = jhex((unsigned char)s[2 * i]), l = jhex((unsigned char)s[2 * i + 1]);
        if (h < 0 || l < 0) return 0;
        f->sha[i] = (unsigned char)(h << 4 | l);
    }
    s += 64;
    if (last ? s != le : (s >= le || *s != ' ')) return 0;
    *q = last ? s : s + 1;
    return 1;
}

/* the rest of a line as a string: 1..cap-1 bytes, no control characters */
static int jstr(const char *s, const char *le, char *out, size_t cap) {
    size_t n = (size_t)(le - s);
    if (n == 0 || n >= cap) return 0;
    for (size_t i = 0; i < n; i++)
        if ((unsigned char)s[i] < 0x20 || s[i] == 0x7F) return 0;
    memcpy(out, s, n);
    out[n] = 0;
    return 1;
}

/* 1 if line [ls, ls + ll) is "<key> <rest>": *rest = the value */
static int jkey(const char *ls, size_t ll, const char *key, const char **rest) {
    size_t k = strlen(key);
    if (ll <= k + 1 || memcmp(ls, key, k) || ls[k] != ' ') return 0;
    *rest = ls + k + 1;
    return 1;
}

/* "<stem>.<1-10 digits>.old" for exactly this stem */
static int jaside_of(const char *aside, const char *stem) {
    size_t n = strlen(aside), sl = strlen(stem), d = 0;
    if (n < sl + 1 + 1 + 4 || memcmp(aside, stem, sl) || aside[sl] != '.' || strcmp(aside + n - 4, ".old")) return 0;
    for (size_t i = sl + 1; i < n - 4; i++) {
        if (aside[i] < '0' || aside[i] > '9') return 0;
        d++;
    }
    return d >= 1 && d <= 10;
}

static int jname_ok(const char *exe) {
    return !strchr(exe, '\\') && !strchr(exe, '/') && !strchr(exe, ':');
}

static int jparse_v2(const char *p, const char *end, updplan_journal_t *j) {
    const char *ls, *v;
    size_t ll;
    /* the fixed head, in this order */
    if (!next_line(&p, end, &ls, &ll) || !jkey(ls, ll, "tag", &v) || !jstr(v, ls + ll, j->tag, sizeof(j->tag)) ||
        !upd_tag_ok(j->tag))
        return 0;
    if (!next_line(&p, end, &ls, &ll) || !jkey(ls, ll, "from", &v) || !jstr(v, ls + ll, j->from, sizeof(j->from)) ||
        !upd_tag_ok(j->from))
        return 0;
    if (!next_line(&p, end, &ls, &ll) || !jkey(ls, ll, "dir", &v) || !jstr(v, ls + ll, j->dir, sizeof(j->dir)))
        return 0;
    if (!next_line(&p, end, &ls, &ll) || !jkey(ls, ll, "exe", &v) || !jstr(v, ls + ll, j->exe, sizeof(j->exe)) ||
        !jname_ok(j->exe))
        return 0;
    if (!next_line(&p, end, &ls, &ll) || !jkey(ls, ll, "self", &v) || !jfid(&v, ls + ll, &j->self, 1)) return 0;
    if (!next_line(&p, end, &ls, &ll) || !jkey(ls, ll, "new", &v) || !jfid(&v, ls + ll, &j->newexe, 1)) return 0;
    /* then wd lines, then at most one exeaside, then the end */
    while (next_line(&p, end, &ls, &ll)) {
        const char *le = ls + ll, *sp;
        char name[40];
        updplan_jwd_t *w;
        int idx;
        if (j->exeaside[0]) return 0;                          /* nothing after exeaside */
        if (jkey(ls, ll, "exeaside", &v)) {
            if (!jstr(v, le, j->exeaside, sizeof(j->exeaside)) || !jaside_of(j->exeaside, j->exe)) return 0;
            continue;
        }
        if (!jkey(ls, ll, "wd", &v) || j->nwd >= 3) return 0;
        w = &j->wd[j->nwd];
        if (!(sp = memchr(v, ' ', (size_t)(le - v))) || (size_t)(sp - v) >= sizeof(name)) return 0;
        memcpy(name, v, (size_t)(sp - v));
        name[sp - v] = 0;
        if ((idx = updplan_item_index(name)) < 0 || strcmp(name, UPDPLAN_ITEMS[idx].name) ||
            UPDPLAN_ITEMS[idx].kind != UPDPLAN_WINDIVERT)
            return 0;
        for (int i = 0; i < j->nwd; i++)
            if (j->wd[i].idx == idx) return 0;                 /* each file once */
        w->idx = idx;
        v = sp + 1;
        if (v < le && *v == '-' && v + 1 < le && v[1] == ' ') {
            w->added = 1;
            v += 2;
            if (!jfid(&v, le, &w->newf, 1)) return 0;
        } else {
            if (!(sp = memchr(v, ' ', (size_t)(le - v))) || (size_t)(sp - v) >= sizeof(w->aside)) return 0;
            memcpy(w->aside, v, (size_t)(sp - v));
            w->aside[sp - v] = 0;
            if (!jaside_of(w->aside, name)) return 0;
            v = sp + 1;
            if (!jfid(&v, le, &w->newf, 0) || !jfid(&v, le, &w->oldf, 1)) return 0;
        }
        j->nwd++;
    }
    return p == end;
}

/* 2.1.0's format: tag, dir, exe first (in this order), then "wd"/"exeaside"
 * lines; only tag, dir and exe are kept (the journal is never acted on). */
static int jparse_v1(const char *p, const char *end, updplan_journal_t *j) {
    const char *ls, *v;
    size_t ll;
    char tmp[UPDPLAN_JOURNAL_STR];
    if (!next_line(&p, end, &ls, &ll) || !jkey(ls, ll, "tag", &v) || !jstr(v, ls + ll, j->tag, sizeof(j->tag)) ||
        !upd_tag_ok(j->tag))
        return 0;
    if (!next_line(&p, end, &ls, &ll) || !jkey(ls, ll, "dir", &v) || !jstr(v, ls + ll, j->dir, sizeof(j->dir)))
        return 0;
    if (!next_line(&p, end, &ls, &ll) || !jkey(ls, ll, "exe", &v) || !jstr(v, ls + ll, j->exe, sizeof(j->exe)) ||
        !jname_ok(j->exe))
        return 0;
    while (next_line(&p, end, &ls, &ll))
        if (!(jkey(ls, ll, "wd", &v) || jkey(ls, ll, "exeaside", &v)) || !jstr(v, ls + ll, tmp, sizeof(tmp))) return 0;
    return p == end;
}

int updplan_journal_parse(const char *txt, size_t n, updplan_journal_t *j) {
    const char *p = txt, *end, *ls;
    size_t ll, hl = sizeof(JHDR) - 1;
    int ok = 0;
    memset(j, 0, sizeof(*j));
    if (!txt || n > UPDPLAN_JOURNAL_MAX || memchr(txt, 0, n)) return UPDPLAN_JF_BAD;
    end = txt + n;
    if (!next_line(&p, end, &ls, &ll) || ll <= hl || memcmp(ls, JHDR, hl)) return UPDPLAN_JF_BAD;
    if (ll == hl + 1 && ls[hl] == '2') {
        j->format = UPDPLAN_JF_V2;
        ok = jparse_v2(p, end, j);
    } else if (ll == hl + 1 && ls[hl] == '1') {
        j->format = UPDPLAN_JF_V1;
        ok = jparse_v1(p, end, j);
    } else {
        /* "TurkishDPI update journal <N>", N > 2 without leading zeros: a later
         * version's; nothing else of it is read */
        unsigned long x = 0;
        size_t d = ll - hl;
        ok = d >= 1 && d <= 4 && ls[hl] != '0';
        for (size_t i = hl; ok && i < ll; i++) {
            if (ls[i] < '0' || ls[i] > '9') ok = 0;
            else x = x * 10 + (unsigned long)(ls[i] - '0');
        }
        ok = ok && x > 2;
        j->format = UPDPLAN_JF_LATER;
    }
    if (!ok) {
        memset(j, 0, sizeof(*j));
        return UPDPLAN_JF_BAD;
    }
    return j->format;
}

static size_t jput_fid(char *out, size_t cap, const updplan_fid_t *f) {
    char b[8 + 1 + 16 + 1 + 64 + 1];
    size_t n = 0;
    for (int i = 7; i >= 0; i--) b[n++] = HEXD[(f->vol >> (4 * i)) & 15];
    b[n++] = ' ';
    for (int i = 15; i >= 0; i--) b[n++] = HEXD[(f->id >> (4 * i)) & 15];
    b[n++] = ' ';
    for (int i = 0; i < 32; i++) { b[n++] = HEXD[f->sha[i] >> 4]; b[n++] = HEXD[f->sha[i] & 15]; }
    b[n] = 0;
    if (n >= cap) return 0;
    memcpy(out, b, n + 1);
    return n;
}

/* appends fmt-free pieces to out[*n..cap); 0 when it does not fit */
static int jcat(char *out, size_t cap, size_t *n, const char *s) {
    size_t l = strlen(s);
    if (l >= cap - *n) return 0;
    memcpy(out + *n, s, l + 1);
    *n += l;
    return 1;
}

static int jcat_fid(char *out, size_t cap, size_t *n, const updplan_fid_t *f) {
    size_t l = jput_fid(out + *n, cap - *n, f);
    if (!l) return 0;
    *n += l;
    return 1;
}

static int jstr_ok(const char *s) {
    char tmp[UPDPLAN_JOURNAL_STR];
    return s && jstr(s, s + strlen(s), tmp, sizeof(tmp));
}

size_t updplan_journal_head(char *out, size_t cap, const char *tag, const char *from, const char *dir,
                            const char *exe, const updplan_fid_t *self, const updplan_fid_t *newexe) {
    size_t n = 0;
    if (!cap) return 0;
    out[0] = 0;
    if (!upd_tag_ok(tag) || !upd_tag_ok(from) || !jstr_ok(dir) || !jstr_ok(exe) || !jname_ok(exe)) return 0;
    if (!jcat(out, cap, &n, JHDR) || !jcat(out, cap, &n, "2\ntag ") || !jcat(out, cap, &n, tag) ||
        !jcat(out, cap, &n, "\nfrom ") || !jcat(out, cap, &n, from) || !jcat(out, cap, &n, "\ndir ") ||
        !jcat(out, cap, &n, dir) || !jcat(out, cap, &n, "\nexe ") || !jcat(out, cap, &n, exe) ||
        !jcat(out, cap, &n, "\nself ") || !jcat_fid(out, cap, &n, self) || !jcat(out, cap, &n, "\nnew ") ||
        !jcat_fid(out, cap, &n, newexe) || !jcat(out, cap, &n, "\n")) {
        out[0] = 0;
        return 0;
    }
    return n;
}

size_t updplan_journal_wd(char *out, size_t cap, int idx, const char *aside, const updplan_fid_t *newf,
                          const updplan_fid_t *oldf) {
    size_t n = 0;
    if (!cap) return 0;
    out[0] = 0;
    if (idx < 0 || idx >= UPDPLAN_NITEMS || UPDPLAN_ITEMS[idx].kind != UPDPLAN_WINDIVERT) return 0;
    if (aside && (strlen(aside) >= sizeof(((updplan_jwd_t *)0)->aside) || !jaside_of(aside, UPDPLAN_ITEMS[idx].name)))
        return 0;
    if (!jcat(out, cap, &n, "wd ") || !jcat(out, cap, &n, UPDPLAN_ITEMS[idx].name) || !jcat(out, cap, &n, " ") ||
        !jcat(out, cap, &n, aside ? aside : "-") || !jcat(out, cap, &n, " ") || !jcat_fid(out, cap, &n, newf) ||
        (aside && (!jcat(out, cap, &n, " ") || !jcat_fid(out, cap, &n, oldf))) || !jcat(out, cap, &n, "\n")) {
        out[0] = 0;
        return 0;
    }
    return n;
}

size_t updplan_journal_exeaside(char *out, size_t cap, const char *aside) {
    size_t n = 0;
    if (!cap) return 0;
    out[0] = 0;
    if (!jstr_ok(aside) || !jcat(out, cap, &n, "exeaside ") || !jcat(out, cap, &n, aside) ||
        !jcat(out, cap, &n, "\n")) {
        out[0] = 0;
        return 0;
    }
    return n;
}

static int fid_eq(const updplan_fid_t *a, const updplan_fid_t *b) {
    return a->vol == b->vol && a->id == b->id;
}

int updplan_journal_exe_is(const updplan_journal_t *j, int known, const updplan_fid_t *running) {
    int s, w;
    if (j->format != UPDPLAN_JF_V2) return UPDPLAN_JX_OTHER;
    if (!known) return UPDPLAN_JX_UNKNOWN;
    s = fid_eq(running, &j->self) && !memcmp(running->sha, j->self.sha, 32);
    w = fid_eq(running, &j->newexe) && !memcmp(running->sha, j->newexe.sha, 32);
    if (s && !w) return UPDPLAN_JX_SELF;
    if (w && !s) return UPDPLAN_JX_NEW;
    return UPDPLAN_JX_OTHER;
}

int updplan_journal_young(int age_known, int64_t age_s) {
    return age_known && age_s >= 0 && age_s < (int64_t)UPDPLAN_JOURNAL_KEEP_S;
}

int updplan_journal_action(const updplan_jfacts_t *f) {
    switch (f->format) {
    case UPDPLAN_JF_V2:
        if (f->same_place == 1 && f->exe_is == UPDPLAN_JX_SELF && f->ver_from && !f->ver_tag) return UPDPLAN_JA_ROLLBACK;
        if (f->same_place == 1 && f->exe_is == UPDPLAN_JX_NEW && f->ver_tag && !f->ver_from) return UPDPLAN_JA_COMPLETE;
        break;
    case UPDPLAN_JF_V1:
        /* Accepted limit (F4): a 2.1.0 copy that runs while such a journal
         * is kept acts on it by 2.1.0's own rules; that code cannot be
         * changed from here. */
        if (f->same_place == 1) return UPDPLAN_JA_DROP;
        break;
    case UPDPLAN_JF_LATER:
        break;
    default:
        return UPDPLAN_JA_DROP;
    }
    return updplan_journal_young(f->age_known, f->age_s) ? UPDPLAN_JA_KEEP : UPDPLAN_JA_DROP;
}

int updplan_journal_wd_step(int action, int added, int at_name, int aside) {
    if (action == UPDPLAN_JA_ROLLBACK) {
        if (added) {
            if (at_name == UPDPLAN_JS_NEW) return UPDPLAN_JW_ASIDE;
            if (at_name == UPDPLAN_JS_BUSY) return UPDPLAN_JW_RETRY;
            if (at_name == UPDPLAN_JS_ABSENT) return UPDPLAN_JW_NOTHING;
            return UPDPLAN_JW_LEAVE;
        }
        if (at_name == UPDPLAN_JS_OLD) return UPDPLAN_JW_NOTHING;
        if (at_name == UPDPLAN_JS_BUSY || aside == UPDPLAN_JS_BUSY) return UPDPLAN_JW_RETRY;
        if (aside == UPDPLAN_JS_OLD && at_name == UPDPLAN_JS_NEW) return UPDPLAN_JW_RESTORE;
        if (aside == UPDPLAN_JS_OLD && at_name == UPDPLAN_JS_ABSENT) return UPDPLAN_JW_PUT_BACK;
        return UPDPLAN_JW_LEAVE;
    }
    if (action == UPDPLAN_JA_COMPLETE) {
        if (at_name == UPDPLAN_JS_NEW) return UPDPLAN_JW_NOTHING;
        if (at_name == UPDPLAN_JS_BUSY) return UPDPLAN_JW_RETRY;
        if (at_name == UPDPLAN_JS_ABSENT) return UPDPLAN_JW_CREATE;
        return UPDPLAN_JW_LEAVE;
    }
    return UPDPLAN_JW_NOTHING;
}

/* ---------- failed tag ---------- */
int updplan_strike(int prev, int outcome) {
    if (outcome != UPDPLAN_HO_TIMEOUT) return UPDPLAN_STRIKES;
    if (prev < 0) prev = 0;
    return prev + 1 >= UPDPLAN_STRIKES ? UPDPLAN_STRIKES : prev + 1;
}

int updplan_tag_allowed(const char *tag, const char *failed, int strikes) {
    uint64_t a, b;
    if (!upd_tag_parse(tag, &a)) return 0;
    if (!failed || !failed[0] || !upd_tag_parse(failed, &b)) return 1;
    return a != b || strikes < UPDPLAN_STRIKES;
}

int updplan_failed_cleared(const char *latest, const char *failed) {
    uint64_t a, b;
    if (!failed || !failed[0]) return 0;           /* nothing to clear */
    if (!upd_tag_parse(failed, &b)) return 1;      /* garbage: forget it */
    return upd_tag_parse(latest, &a) && a > b;
}

int updplan_keep_staged(int check, const char *latest, const char *staged) {
    uint64_t a, b;
    if (!staged || !staged[0] || check < 0) return 1;
    if (check == 0) return 0;
    return upd_tag_parse(latest, &a) && upd_tag_parse(staged, &b) && a == b;
}

/* ---------- manifest ---------- */
static const char HDR[] = "TurkishDPI staged update 1\n";

static int hexval(int c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* One line [p, nl) without the "\n"; 0 if there is no "\n" before end. */
static int next_line(const char **p, const char *end, const char **ls, size_t *ll) {
    const char *nl = memchr(*p, '\n', (size_t)(end - *p));
    if (!nl) return 0;
    *ls = *p;
    *ll = (size_t)(nl - *p);
    *p = nl + 1;
    return 1;
}

int updplan_manifest_parse(const char *txt, size_t n, updplan_manifest_t *m) {
    const char *p = txt, *end = txt + n, *ls;
    size_t ll, hl = sizeof(HDR) - 1;
    int ended = 0;
    memset(m, 0, sizeof(*m));
    if (!txt || n < hl || n > UPDPLAN_MANIFEST_MAX || memcmp(txt, HDR, hl)) return 0;
    if (memchr(txt, 0, n)) return 0;
    p += hl;
    /* tag */
    if (!next_line(&p, end, &ls, &ll) || ll < 5 || ll - 4 >= sizeof(m->tag) || memcmp(ls, "tag ", 4)) return 0;
    memcpy(m->tag, ls + 4, ll - 4);
    m->tag[ll - 4] = 0;
    if (!upd_tag_ok(m->tag)) return 0;
    while (next_line(&p, end, &ls, &ll)) {
        char name[40];
        const char *q, *le = ls + ll;
        size_t nl;
        unsigned long long size = 0;
        int idx, digits = 0;
        if (ll == 3 && !memcmp(ls, "end", 3)) { ended = 1; break; }
        if (ll < 5 || memcmp(ls, "file ", 5)) return 0;
        q = ls + 5;
        nl = 0;
        while (q < le && *q != ' ') { if (nl + 1 >= sizeof(name)) return 0; name[nl++] = *q++; }
        name[nl] = 0;
        if (!nl || q >= le || *q != ' ') return 0;
        q++;
        if ((idx = updplan_item_index(name)) < 0 || strcmp(name, UPDPLAN_ITEMS[idx].name) || m->have[idx]) return 0;
        if (q < le && *q == '0') return 0;                       /* no leading zero (and not 0) */
        while (q < le && *q >= '0' && *q <= '9') {
            if (++digits > 9) return 0;
            size = size * 10 + (unsigned)(*q - '0');
            q++;
        }
        if (!digits || size == 0 || size > UPD_MAX_ENTRY || q >= le || *q != ' ') return 0;
        q++;
        if (le - q != 64) return 0;
        for (int i = 0; i < 32; i++) {
            int h = hexval((unsigned char)q[2 * i]), l = hexval((unsigned char)q[2 * i + 1]);
            if (h < 0 || l < 0) return 0;
            m->sha[idx][i] = (unsigned char)(h << 4 | l);
        }
        m->have[idx] = 1;
        m->size[idx] = (uint32_t)size;
    }
    if (!ended || p != end || !m->have[0]) {
        memset(m, 0, sizeof(*m));
        return 0;
    }
    return 1;
}

static int manifest_valid(const updplan_manifest_t *m) {
    if (!upd_tag_ok(m->tag) || !m->have[0]) return 0;
    for (int i = 0; i < UPDPLAN_NITEMS; i++)
        if (m->have[i] && (m->size[i] == 0 || m->size[i] > UPD_MAX_ENTRY)) return 0;
    return 1;
}

size_t updplan_manifest_write(const updplan_manifest_t *m, char *out, size_t cap) {
    size_t n = 0;
    int k;
    if (!manifest_valid(m) || cap == 0) return 0;
    k = snprintf(out, cap, "%stag %s\n", HDR, m->tag);
    if (k < 0 || (size_t)k >= cap) return 0;
    n = (size_t)k;
    for (int i = 0; i < UPDPLAN_NITEMS; i++) {
        if (!m->have[i]) continue;
        k = snprintf(out + n, cap - n, "file %s %lu ", UPDPLAN_ITEMS[i].name, (unsigned long)m->size[i]);
        if (k < 0 || (size_t)k >= cap - n) return 0;
        n += (size_t)k;
        if (cap - n < 64 + 1) return 0;
        for (int j = 0; j < 32; j++) {
            static const char hx[] = "0123456789abcdef";
            out[n++] = hx[m->sha[i][j] >> 4];
            out[n++] = hx[m->sha[i][j] & 15];
        }
        out[n++] = '\n';
    }
    if (cap - n < 5) return 0;
    memcpy(out + n, "end\n", 5);   /* with the terminator */
    return n + 4;
}

int updplan_manifest_equal(const updplan_manifest_t *a, const updplan_manifest_t *b) {
    if (strcmp(a->tag, b->tag)) return 0;
    for (int i = 0; i < UPDPLAN_NITEMS; i++) {
        if ((a->have[i] != 0) != (b->have[i] != 0)) return 0;
        if (a->have[i] && (a->size[i] != b->size[i] || memcmp(a->sha[i], b->sha[i], 32))) return 0;
    }
    return 1;
}

/* ---------- swap plan ---------- */
int updplan_swap_plan(const int in_zip[UPDPLAN_NITEMS], const int folder[UPDPLAN_NITEMS], int needed_sys,
                      int action[UPDPLAN_NITEMS]) {
    for (int i = 0; i < UPDPLAN_NITEMS; i++) action[i] = UPDPLAN_A_NONE;
    if (needed_sys != UPDPLAN_IDX_SYS64 && needed_sys != UPDPLAN_IDX_SYS32) return 0;
    if (!in_zip[UPDPLAN_IDX_DLL] || !in_zip[needed_sys]) return 0;
    for (int i = 0; i < UPDPLAN_NITEMS; i++) {
        if (UPDPLAN_ITEMS[i].kind != UPDPLAN_WINDIVERT) continue;
        if (!in_zip[i]) action[i] = folder[i] == UPDPLAN_F_ABSENT ? UPDPLAN_A_NONE : UPDPLAN_A_KEEP;
        else if (folder[i] == UPDPLAN_F_ABSENT) action[i] = UPDPLAN_A_ADD;
        else if (folder[i] == UPDPLAN_F_SAME) action[i] = UPDPLAN_A_KEEP;
        else action[i] = UPDPLAN_A_REPLACE;
    }
    return 1;
}
