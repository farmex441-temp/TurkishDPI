/*
 * TurkishDPI - the "Ayrıntılar" page's geometry, scrolling and texts; see
 * uidetails.h. Strings are the Turkish texts of docs/design/V3-SPEC.md
 * (sections 3 and 10), pinned by tests/uidetails_test.c.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#include <string.h>
#include "uidetails.h"

/* ---------- bounded wide string building (no C library printf) ---------- */
typedef struct { wchar_t *b; int n, len; } db_t;

static void db_init(db_t *s, wchar_t *b, int n) {
    s->b = b;
    s->n = n;
    s->len = 0;
    if (n > 0) b[0] = 0;
}

static void db_add(db_t *s, const wchar_t *t) {
    if (!t || s->n <= 0) return;
    while (s->len < s->n - 1 && *t) s->b[s->len++] = *t++;
    s->b[s->len] = 0;
}

static void db_int(db_t *s, int v) {
    wchar_t d[16], c[2];
    int k = 0;
    unsigned u;
    if (v < 0) { db_add(s, L"-"); u = 0u - (unsigned)v; } else { u = (unsigned)v; }
    do { d[k++] = (wchar_t)(L'0' + (int)(u % 10u)); u /= 10u; } while (u && k < 15);
    c[1] = 0;
    while (k > 0) {
        c[0] = d[--k];
        db_add(s, c);
    }
}

static int dlen(const wchar_t *s) {
    int n = 0;
    if (!s) return 0;
    while (s[n]) n++;
    return n;
}

/* ---------- layout ---------- */
void ud_layout(const ud_in_t *in, ud_layout_t *l) {
    int y = 0, n = in->nnotice < 0 ? 0 : in->nnotice > UH_MAX_NOTICES ? UH_MAX_NOTICES : in->nnotice;
    memset(l, 0, sizeof(*l));
    l->nnotice = n;
    for (int i = 0; i < n; i++) {
        l->notice_y[i] = y;
        l->notice_h[i] = in->notice_two[i] ? UD_NOTICE_H_TWO : UD_NOTICE_H;
        y += l->notice_h[i] + UD_NOTICE_GAP;
    }
    for (int r = 0; r < UD_ROWS; r++) {
        int two = (r == UD_ROW_NET && in->net_two) || (r == UD_ROW_METHOD && in->method_two);
        l->row_y[r] = y;
        l->row_h[r] = two ? UD_ROW_H_TWO : UD_ROW_H;
        y += l->row_h[r];
    }
    l->divider_y = y + UD_DIVIDER_GAP;
    l->rescan_y = l->divider_y + UD_HEAD_DY;
    l->sites_y = l->divider_y + UD_SITES_DY;
    l->nsite_rows = in->nsites > 0 ? in->nsites : 1;
    l->height = l->sites_y + l->nsite_rows * UD_SITE_H + UD_PAD_BOTTOM;
}

/* ---------- scrolling ---------- */
int ud_max_offset(int content_h, int view_h) {
    return content_h > view_h ? content_h - view_h : 0;
}

int ud_clamp(int off, int content_h, int view_h) {
    int max = ud_max_offset(content_h, view_h);
    return off < 0 ? 0 : off > max ? max : off;
}

int ud_reveal(int off, int top, int bottom, int content_h, int view_h) {
    if (bottom - top >= view_h) off = top;
    else if (top < off) off = top;
    else if (bottom > off + view_h) off = bottom - view_h;
    return ud_clamp(off, content_h, view_h);
}

int ud_thumb(int off, int content_h, int view_h, int track_h, int min_h, int *thumb_y, int *thumb_h) {
    int max = ud_max_offset(content_h, view_h), h;
    *thumb_y = 0;
    *thumb_h = 0;
    if (max <= 0 || track_h <= 0 || content_h <= 0) return 0;
    h = (int)(((long long)track_h * view_h + content_h / 2) / content_h);
    if (h < min_h) h = min_h;
    if (h > track_h) h = track_h;
    off = ud_clamp(off, content_h, view_h);
    *thumb_h = h;
    *thumb_y = (int)(((long long)(track_h - h) * off + max / 2) / max);
    return 1;
}

int ud_wheel(int *acc, int delta, int lines, int line_px, int page_px) {
    long long step, total, px;
    if (delta == 0 || lines == 0) return 0;
    step = lines < 0 ? page_px : (long long)lines * line_px;
    if (step <= 0) return 0;
    if ((*acc > 0 && delta < 0) || (*acc < 0 && delta > 0)) *acc = 0;   /* the other way: start afresh */
    total = (long long)*acc + (long long)delta * step;   /* in 1/120 px */
    px = total / 120;
    *acc = (int)(total - px * 120);
    if (px > 1000000) px = 1000000;
    if (px < -1000000) px = -1000000;
    return (int)px;
}

int ud_key(int key, int off, int content_h, int view_h, int page_px) {
    switch (key) {
    case UD_KEY_PAGE_UP:   off -= page_px; break;
    case UD_KEY_PAGE_DOWN: off += page_px; break;
    case UD_KEY_HOME:      off = 0; break;
    case UD_KEY_END:       off = ud_max_offset(content_h, view_h); break;
    default:               break;
    }
    return ud_clamp(off, content_h, view_h);
}

/* ---------- texts ---------- */
int ud_speed(int ms) {
    if (ms <= 0) return UD_SPEED_NONE;
    if (ms < UD_SPEED_GOOD_BELOW) return UD_SPEED_GOOD;
    if (ms <= UD_SPEED_FAIR_MAX) return UD_SPEED_FAIR;
    return UD_SPEED_SLOW;
}

const wchar_t *ud_speed_word(int speed) {
    switch (speed) {
    case UD_SPEED_GOOD: return L"iyi";
    case UD_SPEED_FAIR: return L"orta";
    case UD_SPEED_SLOW: return L"yavaş";
    default:            return L"";
    }
}

void ud_speed_text(int ms, wchar_t *out, int n) {
    db_t s;
    db_init(&s, out, n);
    if (ud_speed(ms) == UD_SPEED_NONE) {
        db_add(&s, UD_UNKNOWN);
        return;
    }
    db_int(&s, ms);
    db_add(&s, L" ms · ");
    db_add(&s, ud_speed_word(ud_speed(ms)));
}

void ud_dns_text(const wchar_t *name, int ms, wchar_t *out, int n) {
    db_t s;
    db_init(&s, out, n);
    if (!name || !name[0]) {
        db_add(&s, UD_UNKNOWN);
        return;
    }
    db_add(&s, name);
    if (ms > 0) {
        db_add(&s, L" · ");
        db_int(&s, ms);
        db_add(&s, L" ms");
    }
}

void ud_learned_text(int learned, int total, wchar_t *out, int n) {
    db_t s;
    db_init(&s, out, n);
    db_int(&s, learned < 0 ? 0 : learned);
    db_add(&s, L" / ");
    db_int(&s, total < 0 ? 0 : total);
    db_add(&s, L" yöntem bu ağda denendi");
}

void ud_site_value(int ok, int ms, wchar_t *out, int n) {
    db_t s;
    db_init(&s, out, n);
    if (ok < 0) db_add(&s, UD_UNKNOWN);
    else if (!ok) db_add(&s, L"engelli");
    else if (ms > 0) { db_int(&s, ms); db_add(&s, L" ms"); }
    else db_add(&s, L"açık");
}

void ud_site_mirror(const wchar_t *host, int ok, int ms, wchar_t *out, int n) {
    db_t s;
    wchar_t v[32];
    db_init(&s, out, n);
    db_add(&s, host);
    db_add(&s, L": ");
    if (ok < 0) {
        db_add(&s, L"denenmedi");
    } else {
        ud_site_value(ok, ms, v, 32);
        db_add(&s, v);
    }
}

const wchar_t *ud_mode_label(int automatic) {
    return automatic ? L"Otomatik" : L"Elle";
}

void ud_mode_name(int automatic, wchar_t *out, int n) {
    db_t s;
    db_init(&s, out, n);
    db_add(&s, L"Yöntem: ");
    db_add(&s, ud_mode_label(automatic));
    db_add(&s, L", değiştir");
}

int ud_network_known(const wchar_t *name) {
    return name && name[0] && wcscmp(name, L"Ağ") != 0;
}

/* ---------- fitting ---------- */
static void copy_w(const wchar_t *s, wchar_t *out, int n) {
    db_t b;
    db_init(&b, out, n);
    db_add(&b, s);
}

/* s fits on one line of maxw */
static int one_fits(const wchar_t *s, int maxw, uh_measure_fn m, void *ctx) {
    int len = dlen(s);
    return len == 0 || m(ctx, s, len) <= maxw;
}

/* every line of s, broken by uh_wrap into at most two, fits maxw; *lines, *brk */
static int two_fit(const wchar_t *s, int maxw, uh_measure_fn m, void *ctx, int *lines, int *brk) {
    int b[1] = { 0 }, len = dlen(s), k;
    k = uh_wrap(s, maxw, m, ctx, b, 1);
    *lines = k;
    *brk = b[0];
    if (k < 2) return one_fits(s, maxw, m, ctx);
    if (b[0] <= 0 || b[0] >= len) return 0;
    return m(ctx, s, b[0]) <= maxw && m(ctx, s + b[0] + 1, len - b[0] - 1) <= maxw;
}

/* The longest shortened form of s (uh_middle_ellipsis, 3 .. len - 1
 * characters) that passes fits(); a binary search - a longer form is never
 * narrower - so a long name costs about log2(len) measurements, not len.
 * Leaves that form in out; returns 0 when not even 3 characters fit (out then
 * holds the 3-character form). */
typedef int (*ud_fits_fn)(const wchar_t *s, int maxw, uh_measure_fn m, void *ctx, int *lines, int *brk);

static int fits_one(const wchar_t *s, int maxw, uh_measure_fn m, void *ctx, int *lines, int *brk) {
    *lines = 1;
    *brk = 0;
    return one_fits(s, maxw, m, ctx);
}

static int middle_search(const wchar_t *s, int len, int maxw, uh_measure_fn m, void *ctx, ud_fits_fn fits,
                         wchar_t *out, int n, int *lines, int *brk) {
    int lo = 3, hi = len - 1, best = 0;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        uh_middle_ellipsis(s, mid, out, n);
        if (fits(out, maxw, m, ctx, lines, brk)) { best = mid; lo = mid + 1; }
        else hi = mid - 1;
    }
    uh_middle_ellipsis(s, best ? best : 3, out, n);
    fits(out, maxw, m, ctx, lines, brk);   /* the lines and break of the form kept */
    return best != 0;
}

int ud_fit_middle(const wchar_t *s, int maxw, uh_measure_fn m, void *ctx, wchar_t *out, int n) {
    int len = dlen(s), lines, brk;
    if (n <= 0) return 0;
    copy_w(s, out, n);
    if (dlen(out) == len && one_fits(out, maxw, m, ctx)) return 0;
    /* not even 3 characters fit: the shortest form (it overflows) */
    middle_search(s, len, maxw, m, ctx, fits_one, out, n, &lines, &brk);
    return 1;
}

int ud_fit_two(const wchar_t *s, int maxw, uh_measure_fn m, void *ctx, int middle, wchar_t *out, int n, int *brk) {
    int lines = 1, len = dlen(s);
    *brk = 0;
    if (n <= 0) return 1;
    copy_w(s, out, n);
    if (dlen(out) == len && two_fit(out, maxw, m, ctx, &lines, brk)) return lines;
    if (!middle) {
        uh_fit_words(s, maxw, m, ctx, 1, out, n);
        two_fit(out, maxw, m, ctx, &lines, brk);
        return lines;
    }
    middle_search(s, len, maxw, m, ctx, two_fit, out, n, &lines, brk);
    return lines;
}
