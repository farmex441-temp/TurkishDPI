/*
 * TurkishDPI - the formatter of the log's "EV" lines (pure, no Win32;
 * tests/evline_test.c). The format itself is documented in app.h.
 *
 * Guarantees, whatever the input: the line is plain printable ASCII, starts
 * with "EV ", holds only key=value pairs separated by one space, is at most
 * EV_MAX characters long and is always terminated. Keys keep [a-z0-9_]
 * (anything else becomes '_'; an empty key becomes "_"); values keep
 * [A-Za-z0-9_.,:/+-] (anything else becomes '_'; an empty value becomes
 * "-"). Keys are cut at EV_KEY_MAX, values at EV_VAL_MAX characters. A pair
 * that does not fit any more is dropped and the line ends with " cut=1".
 */
#ifndef TURKISHDPI_EVLINE_H
#define TURKISHDPI_EVLINE_H
#include <stddef.h>

#define EV_MAX 200
#define EV_KEY_MAX 12
#define EV_VAL_MAX 64

typedef struct {
    char buf[EV_MAX + 1];
    size_t len;
    int cut;
} ev_line_t;

/* "EV type=<type>" */
void ev_begin(ev_line_t *e, const char *type);
void ev_str(ev_line_t *e, const char *key, const char *val);
void ev_int(ev_line_t *e, const char *key, long v);
/* n integers joined with ',' ("1,0,1"); n <= 16 (more are left out) */
void ev_ints(ev_line_t *e, const char *key, const int *v, int n);
/* "a/b" */
void ev_frac(ev_line_t *e, const char *key, long a, long b);
/* The finished line (appends " cut=1" when a pair was dropped). */
const char *ev_end(ev_line_t *e);

#endif
