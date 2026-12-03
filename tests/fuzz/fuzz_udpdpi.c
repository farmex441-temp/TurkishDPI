/*
 * Fuzz target: src/engine/core/udpdpi.c - the UDP classifiers (QUIC Initial,
 * Discord IP discovery, STUN), the WinDivert UDP clause, the per-flow table
 * and the IPv4+UDP decoy builder.
 *
 * Input: [h0..h13] payload...
 *   h0 bit0 quic, bit1 voice, bit2 payload-prefilter (clause);  h1 clause cap
 *   h2,h3 destination port;  h4,h5 payload_len;  h6,h7 cap;  h8 ttl
 *   h9..h12 rng seed;  h13 number of flow-table operations (the first bytes
 *   of the payload drive them)
 *
 * Asserted: every classifier's "yes" really has the documented shape and never
 * reads past len; the clause fits its buffer or says so; the decoy never
 * writes past cap and carries valid IPv4 and UDP checksums; the flow table
 * lets exactly the first UDP_FLOW_FIRST_N datagrams of a flow through.
 */
#include <string.h>
#include "fuzz_common.h"
#include "core/udpdpi.h"

static uint32_t sum16(const uint8_t *p, int n, uint32_t s) {
    int i = 0;
    for (; i + 1 < n; i += 2) s += (uint32_t)((p[i] << 8) | p[i + 1]);
    if (i < n) s += (uint32_t)(p[i] << 8);
    return s;
}
static uint16_t fold(uint32_t s) {
    while (s >> 16) s = (s & 0xffff) + (s >> 16);
    return (uint16_t)s;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    enum { H = 14 };
    if (size < H) return 0;
    const uint8_t *h = data, *pay = data + H;
    int len = (int)(size - H);

    /* classifiers */
    int q = quic_is_initial(pay, len), d = discord_is_ip_discovery(pay, len);
    int s = stun_is_binding_request(pay, len), v = udp_is_discord_voice(pay, len);
    FUZZ_CHECK((q == 0 || q == 1) && (d == 0 || d == 1) && (s == 0 || s == 1));
    FUZZ_CHECK((v != 0) == (d != 0 || s != 0));
    if (q) {
        uint32_t ver = ((uint32_t)pay[1] << 24) | ((uint32_t)pay[2] << 16) | ((uint32_t)pay[3] << 8) | pay[4];
        FUZZ_CHECK(len >= 5 && (pay[0] & 0x80) && ver != 0);
        FUZZ_CHECK(ver == 1 || ver == 0x6b3343cfu || (ver >> 8) == 0xff0000u);
    }
    if (d) FUZZ_CHECK(len == UDP_DISCOVERY_LEN && pay[0] == 0 && pay[1] == 1 && pay[2] == 0 && pay[3] == 0x46);
    if (s) {
        int ml = (pay[2] << 8) | pay[3];
        FUZZ_CHECK(len >= 20 && pay[0] == 0 && pay[1] == 1 && pay[4] == 0x21 && pay[5] == 0x12 &&
                   pay[6] == 0xa4 && pay[7] == 0x42 && ml % 4 == 0 && 20 + ml <= len);
    }
    {
        int dp = (h[2] << 8) | h[3], r = discord_voice_port((uint16_t)dp);
        FUZZ_CHECK(r == (dp >= 50000 || dp == 3478 || (dp >= 19302 && dp <= 19309)));
    }

    /* the WinDivert clause */
    {
        char buf[300];
        size_t cap = h[1] % 280;                     /* includes 0 and caps that are too small */
        int how = (h[0] & 4) ? UDP_PREFILTER_PAYLOAD : UDP_PREFILTER_PORTS;
        int quic = h[0] & 1, voice = (h[0] >> 1) & 1;
        memset(buf, 'X', sizeof buf);
        int r = udp_windivert_clause(buf, cap, quic, voice, how);
        FUZZ_CHECK(r >= -1);
        if (cap > 0) {
            FUZZ_CHECK(memchr(buf, 0, cap) != NULL);                   /* always terminated inside cap */
            if (r >= 0) FUZZ_CHECK((size_t)r == strlen(buf) && (size_t)r < cap);
            else FUZZ_CHECK(buf[0] == 0);
        }
        for (size_t i = cap; i < sizeof buf; i++) FUZZ_CHECK(buf[i] == 'X');   /* nothing written past cap */
        if (cap == 0) FUZZ_CHECK(r == -1);                           /* nothing fits */
        else if (!quic && !voice) FUZZ_CHECK(r == 0 && buf[0] == 0);
    }

    /* the decoy builder, into a buffer with guard bytes after cap */
    {
        enum { MAXCAP = 1600 };
        static uint8_t guarded[MAXCAP + 16];
        int cap = ((h[6] << 8) | h[7]) % (MAXCAP + 1), plen = (int)(((h[4] << 8) | h[5]) % 1700) - 20;
        int ttl = (int)h[8] - 3;
        uint32_t saddr = 0x01020304u ^ (uint32_t)h[9], daddr = 0x0a0b0c0du ^ ((uint32_t)h[10] << 8);
        uint16_t sport = (uint16_t)(h[2] << 8 | h[11]), dport = (uint16_t)(h[3] << 8 | h[12]);
        memset(guarded, 0xEE, sizeof guarded);
        int r = udp_build_decoy(guarded, cap, saddr, daddr, sport, dport, plen, ttl, 0x1234,
                                ((uint32_t)h[9] << 24) | ((uint32_t)h[10] << 16) | ((uint32_t)h[11] << 8) | h[12]);
        for (int i = cap; i < MAXCAP + 16; i++) FUZZ_CHECK(guarded[i] == 0xEE);
        if (plen < 0 || 28 + plen > cap || 28 + plen > 1500) {
            FUZZ_CHECK(r == 0);
        } else {
            FUZZ_CHECK(r == 28 + plen);
            const uint8_t *b = guarded;
            FUZZ_CHECK(b[0] == 0x45 && b[9] == 17 && ((b[2] << 8) | b[3]) == r);
            FUZZ_CHECK(b[8] == (ttl > 0 && ttl <= 255 ? ttl : 4));
            FUZZ_CHECK(memcmp(b + 12, &saddr, 4) == 0 && memcmp(b + 16, &daddr, 4) == 0);
            FUZZ_CHECK(memcmp(b + 20, &sport, 2) == 0 && memcmp(b + 22, &dport, 2) == 0);
            FUZZ_CHECK(fold(sum16(b, 20, 0)) == 0xffff);                 /* IPv4 header checksum valid */
            uint32_t ps = sum16(b + 12, 8, 0) + 17u + (uint32_t)(8 + plen);
            FUZZ_CHECK(fold(sum16(b + 20, 8 + plen, ps)) == 0xffff);     /* UDP checksum valid */
        }
    }

    /* the flow table: the same flow, then others */
    {
        static udp_flow_table t;
        udp_flow_init(&t);
        FUZZ_CHECK(udp_flow_note(&t, 1, 2, 3, 4, 1000) == 1);
        int n = h[13] > len ? len : h[13];
        uint32_t now = 1000;
        for (int i = 0; i < n; i++) {
            now += pay[i];                              /* monotonic clock */
            int r = udp_flow_note(&t, pay[i] >> 4, (uint16_t)(pay[i] & 15), 7, 8, now);
            FUZZ_CHECK(r == 0 || r == 1);
        }
        udp_flow_init(&t);
        FUZZ_CHECK(udp_flow_note(&t, 9, 9, 9, 9, 50) == 1);
        FUZZ_CHECK(udp_flow_note(&t, 9, 9, 9, 9, 51) == (UDP_FLOW_FIRST_N >= 2));
        FUZZ_CHECK(udp_flow_note(&t, 9, 9, 9, 9, 52) == (UDP_FLOW_FIRST_N >= 3));
        FUZZ_CHECK(udp_flow_note(&t, 9, 9, 9, 9, 50 + UDP_FLOW_EXPIRE_MS + 10) == 1);   /* forgotten, starts over */
    }
    return 0;
}
