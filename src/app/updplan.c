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

int updplan_keep_foreign_journal(int age_known, int64_t age_s) {
    return age_known && age_s >= 0 && age_s < (int64_t)UPDPLAN_FOREIGN_JOURNAL_S;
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
