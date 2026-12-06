/*
 * TurkishDPI - "EV" log line formatter (see evline.h).
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#include "evline.h"
#include <stdio.h>
#include <string.h>

#define EV_CUT " cut=1"
#define EV_CUT_LEN (sizeof(EV_CUT) - 1)

static int key_ok(char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
}

static int val_ok(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' ||
           c == ',' || c == ':' || c == '/' || c == '+' || c == '-';
}

void ev_begin(ev_line_t *e, const char *type) {
    memcpy(e->buf, "EV", 3);
    e->len = 2;
    e->cut = 0;
    ev_str(e, "type", type);
}

void ev_str(ev_line_t *e, const char *key, const char *val) {
    char pair[1 + EV_KEY_MAX + 1 + EV_VAL_MAX + 1];
    size_t n = 0, k = 0, v = 0;
    if (!key) key = "";
    if (!val) val = "";
    pair[n++] = ' ';
    for (; key[k] && k < EV_KEY_MAX; k++) pair[n++] = key_ok(key[k]) ? key[k] : '_';
    if (!k) pair[n++] = '_';
    pair[n++] = '=';
    for (; val[v] && v < EV_VAL_MAX; v++) pair[n++] = val_ok(val[v]) ? val[v] : '_';
    if (!v) pair[n++] = '-';
    /* room is always kept for the cut marker */
    if (e->cut || e->len + n + EV_CUT_LEN > EV_MAX) {
        e->cut = 1;
        return;
    }
    memcpy(e->buf + e->len, pair, n);
    e->len += n;
    e->buf[e->len] = 0;
}

void ev_int(ev_line_t *e, const char *key, long v) {
    char b[24];
    snprintf(b, sizeof(b), "%ld", v);
    ev_str(e, key, b);
}

void ev_ints(ev_line_t *e, const char *key, const int *v, int n) {
    char b[EV_VAL_MAX + 1];
    size_t len = 0;
    b[0] = 0;
    if (n > 16) n = 16;
    for (int i = 0; i < n; i++) {
        char one[16];
        size_t l;
        snprintf(one, sizeof(one), "%s%d", i ? "," : "", v[i]);
        l = strlen(one);
        if (len + l > EV_VAL_MAX) break;
        memcpy(b + len, one, l + 1);
        len += l;
    }
    ev_str(e, key, b);
}

void ev_frac(ev_line_t *e, const char *key, long a, long b) {
    char t[48];
    snprintf(t, sizeof(t), "%ld/%ld", a, b);
    ev_str(e, key, t);
}

const char *ev_end(ev_line_t *e) {
    if (e->cut && e->len + EV_CUT_LEN <= EV_MAX) {
        memcpy(e->buf + e->len, EV_CUT, EV_CUT_LEN + 1);
        e->len += EV_CUT_LEN;
        e->cut = 0;   /* added once */
    }
    e->buf[e->len] = 0;
    return e->buf;
}
