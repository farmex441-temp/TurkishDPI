/*
 * TurkishDPI - parser of the engine's "STATS" line (pure, no Win32;
 * tests/statsline_test.c). The engine prints (src/engine/engine.c):
 *
 *   STATS packets=N https=N http=N excluded=N dns=N maxpay=N ...
 *
 * The app shows the first five counters. Replaces an sscanf call, so the
 * scanf family is not linked into the exe.
 */
#ifndef TURKISHDPI_STATSLINE_H
#define TURKISHDPI_STATSLINE_H

#define STATS_FIELDS 5

/* s is the text after "STATS ". Accepted: exactly
 * "packets=N https=N http=N excluded=N dns=N", each N one or more decimal
 * digits with a value <= 4294967295 (the engine's counters are 32-bit),
 * fields separated by exactly one space; after dns=N the end of the text or
 * a space, then anything (the engine's further counters). On success fills
 * v[0..4] in that order and returns 1; otherwise returns 0 and leaves v
 * unchanged. */
int stats_line_parse(const char *s, unsigned long v[STATS_FIELDS]);

#endif
