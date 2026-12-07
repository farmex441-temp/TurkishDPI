/*
 * TurkishDPI - "STATS" line parser (see statsline.h).
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#include "statsline.h"
#include <string.h>

int stats_line_parse(const char *s, unsigned long v[STATS_FIELDS]) {
    static const char *const keys[STATS_FIELDS] = { "packets=", "https=", "http=", "excluded=", "dns=" };
    unsigned long out[STATS_FIELDS];
    if (!s) return 0;
    for (int f = 0; f < STATS_FIELDS; f++) {
        size_t kl = strlen(keys[f]);
        unsigned long long n = 0;
        int digits = 0;
        if (f > 0) {
            if (*s != ' ') return 0;
            s++;
        }
        if (strncmp(s, keys[f], kl) != 0) return 0;
        s += kl;
        while (*s >= '0' && *s <= '9') {
            n = n * 10 + (unsigned)(*s - '0');
            if (n > 0xFFFFFFFFull) return 0;   /* the counters are 32-bit */
            digits++;
            s++;
        }
        if (!digits) return 0;
        out[f] = (unsigned long)n;
    }
    if (*s != '\0' && *s != ' ') return 0;
    memcpy(v, out, sizeof(out));
    return 1;
}
