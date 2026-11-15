/*
 * Fuzz target: src/engine/dns.c - DNS message checks and the hybrid race.
 *
 * Input: [h0..h13] question answer...   (the question is h13 bytes long)
 *   h0 bit0 hybrid on, bit1 IPv6, bit2 give the answer the question's
 *      transaction id, bit3 the asked resolver is the clean one, bit4 add a
 *      block-page address (h1..h4 as text), bit5 extra tracked question
 *   h1..h4 local address word  h5,h6 local port  h7..h10 resolver address
 *   word  h11 resolver port code  h12 the order the three senders answer in
 *
 * dns.c has no reset function and keeps its question table between inputs;
 * every input tracks its own question first, so the model below still holds,
 * but a crash that depends on earlier inputs needs the whole corpus run.
 *
 * Asserted: the verdicts follow the documented rules exactly - the clean
 * resolver's first answer is REWRITE (later ones DROP), the asked resolver's
 * first answer is PASS unless it is forged (strictly), someone else's is
 * DROP when forged and PASS_OTHER otherwise, an untracked answer is
 * NOT_OURS; dns_answer_is_forged / dns_is_dns_packet agree with each other.
 * Built on Windows (MSVC or MinGW) because dns.c includes winsock/windows.h.
 */
#include <stdio.h>
#include <string.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include "fuzz_common.h"
#include "dns.h"

static void ip_of(uint32_t out[4], uint32_t w, int v6) {
    memset(out, 0, 16);
    out[0] = w;
    if (v6) { out[1] = w * 2654435761u; out[2] = w ^ 0x5a5a5a5au; out[3] = w + 17u; }
}

/* An independent restatement of "the asked resolver is itself local" (RFC 1918,
 * 169.254/16, 127/8; fc00::/7, fe80::/10, ::1; not CGNAT 100.64/10): written
 * from the documentation in dns.c, deliberately not shared with it. */
static int resolver_local_model(const uint32_t ip[4], int v6) {
    unsigned char a[16];
    memcpy(a, ip, 16);
    if (!v6)
        return a[0] == 10 || a[0] == 127 || (a[0] == 192 && a[1] == 168) ||
               (a[0] == 172 && a[1] >= 16 && a[1] <= 31) || (a[0] == 169 && a[1] == 254);
    if ((a[0] & 0xFE) == 0xFC) return 1;
    if (a[0] == 0xFE && (a[1] & 0xC0) == 0x80) return 1;
    for (int i = 0; i < 15; i++) if (a[i]) return 0;
    return a[15] == 1;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    enum { H = 14 };
    if (size < H) return 0;
    const uint8_t *h = data;
    size_t qlen = h[13];
    if (size < H + qlen) return 0;
    const char *q = (const char *)data + H;
    const char *a0 = q + qlen;
    unsigned alen = (unsigned)(size - H - qlen);
    int hybrid = h[0] & 1, v6 = (h[0] >> 1) & 1;
    uint8_t is6 = (uint8_t)v6;
    char abuf[1024];
    unsigned an = alen > sizeof abuf ? (unsigned)sizeof abuf : alen;
    char *a = abuf;
    memcpy(abuf, a0, an);
    alen = an;

    /* message checks that need no state */
    int forged = dns_answer_is_forged(a, alen);
    FUZZ_CHECK(forged == 0 || forged == 1);
    /* (dns_answer_is_forged does not look at the QR bit: a *question* is "not forged"
     * too; every caller gates on dns_is_dns_packet first, as the model below does) */
    if (alen < 12) FUZZ_CHECK(forged == 1 && !dns_is_dns_packet(a, alen, 0));
    FUZZ_CHECK(dns_is_dns_packet(NULL, 0, 0) == 0 && dns_is_dns_packet(a, alen < 12 ? alen : 11, 1) == 0);
    FUZZ_CHECK(dns_answer_is_forged(NULL, 0) == 1);

    uint32_t local[4], resolver[4], clean[4], clean6[4], other[4];
    ip_of(local, ((uint32_t)h[1] << 24) | ((uint32_t)h[2] << 16) | ((uint32_t)h[3] << 8) | h[4], v6);
    ip_of(resolver, ((uint32_t)h[7] << 24) | ((uint32_t)h[8] << 16) | ((uint32_t)h[9] << 8) | h[10], v6);
    uint16_t lport = (uint16_t)((h[5] << 8) | h[6]), rport = (uint16_t)(h[11] ? h[11] : 53), cport = 5353;
    ip_of(clean, 0x01010101u, v6);
    ip_of(clean6, 0x01010101u, 1);
    ip_of(other, 0x09090909u, v6);
    uint32_t c4 = clean[0];
    dns_set_clean(c4, cport, clean6, cport);
    dns_set_hybrid(hybrid);
    FUZZ_CHECK(dns_hybrid_enabled() == hybrid);
    if (h[0] & 16) {
        char t[32];
        snprintf(t, sizeof t, "%u.%u.%u.%u", h[1], h[2], h[3], h[4]);
        FUZZ_CHECK(dns_add_block_ip(t) == 1);
        forged = dns_answer_is_forged(a, alen);          /* the block list may have grown */
    }
    if (h[0] & 8) memcpy(resolver, clean, sizeof resolver), rport = cport;

    if (alen >= 2 && qlen >= 2 && (h[0] & 4)) { a[0] = q[0]; a[1] = q[1]; forged = dns_answer_is_forged(a, alen); }

    /* the question */
    int tracked = dns_handle_outgoing(local, lport, resolver, rport, q, (unsigned)qlen, is6);
    FUZZ_CHECK(tracked == (dns_is_dns_packet(q, (unsigned)qlen, 1) ? 1 : 0));
    if (!tracked) return 0;
    int same_id = alen >= 2 && (uint8_t)a[0] == (uint8_t)q[0] && (uint8_t)a[1] == (uint8_t)q[1];
    int answer_ok = dns_is_dns_packet(a, alen, 0);
    int ours = same_id && answer_ok;
    /* The table outlives the input: with another transaction id an older input's
     * question may still match, so the exact model below is checked only for
     * the id of the question this input tracked (and not-an-answer is never ours). */

    {
        int m = dns_answer_matches(local, lport, resolver, rport, a, alen, is6);
        if (same_id) FUZZ_CHECK(m == answer_ok);
        else if (!answer_ok) FUZZ_CHECK(m == 0);
    }

    conntrack_info_t ci;
    if (!hybrid) {
        memset(&ci, 0xCC, sizeof ci);
        int r = dns_handle_incoming(local, lport, a, alen, &ci, is6);
        if (same_id) FUZZ_CHECK(r == ours);
        else if (!answer_ok) FUZZ_CHECK(r == 0);
        if (r && same_id) {
            FUZZ_CHECK(ci.is_ipv6 == is6 && ci.srcport == lport && ci.dstport == rport);
            FUZZ_CHECK(ci.srcip[0] == local[0] && ci.dstip[0] == resolver[0]);
            if (v6) FUZZ_CHECK(!memcmp(ci.srcip, local, 16) && !memcmp(ci.dstip, resolver, 16));
        }
        return 0;
    }

    /* the race: three possible senders, in the order h12 says */
    int order[3] = { 0, 1, 2 };                       /* 0 clean, 1 asked resolver, 2 someone else */
    switch (h[12] % 6) {
        case 1: order[0] = 1; order[1] = 0; break;
        case 2: order[0] = 2; order[1] = 0; order[2] = 1; break;
        case 3: order[0] = 1; order[1] = 2; order[2] = 0; break;
        case 4: order[0] = 2; order[1] = 1; order[2] = 0; break;
        case 5: order[0] = 0; order[1] = 2; order[2] = 1; break;
        default: break;
    }
    int answered = 0;                                  /* the first answer of either ends the race */
    int asked_is_clean = (h[0] & 8) != 0;
    for (int k = 0; k < 3; k++) {
        int who = order[k], r;
        const uint32_t *rip = who == 0 ? clean : who == 1 ? resolver : other;
        uint16_t rp = who == 0 ? cport : who == 1 ? rport : 53;
        memset(&ci, 0xCC, sizeof ci);
        r = dns_handle_incoming_hybrid(local, lport, rip, rp, a, alen, &ci, is6);
        FUZZ_CHECK(r >= DNS_IN_NOT_OURS && r <= DNS_IN_PASS_OTHER);
        if (!answer_ok) FUZZ_CHECK(r == DNS_IN_NOT_OURS);
        if (!ours) continue;
        int from_clean = who == 0 || (who == 1 && asked_is_clean);
        int is_asked = who == 1 || (who == 2 && rp == rport && rip[0] == resolver[0]);
        if (from_clean) {
            FUZZ_CHECK(r == (answered ? DNS_IN_DROP : DNS_IN_REWRITE));
            if (r == DNS_IN_REWRITE) {
                FUZZ_CHECK(ci.is_ipv6 == is6 && ci.srcport == lport && ci.dstport == rport && ci.srcip[0] == local[0]);
                if (v6) FUZZ_CHECK(!memcmp(ci.srcip, local, 16) && !memcmp(ci.dstip, resolver, 16));
                answered = 1;
            }
        } else if (is_asked) {
            /* LAN addresses are allowed from a local resolver, so a strictly
             * forged answer may still pass there; an unforged first one always */
            if (answered) FUZZ_CHECK(r == DNS_IN_DROP);
            else if (!forged) FUZZ_CHECK(r == DNS_IN_PASS);
            else if (resolver_local_model(resolver, v6)) FUZZ_CHECK(r == DNS_IN_PASS || r == DNS_IN_DROP);
            else FUZZ_CHECK(r == DNS_IN_DROP);          /* a forged answer from a non-local resolver never passes */
            if (r == DNS_IN_PASS) { FUZZ_CHECK(dns_is_dns_packet(a, alen, 0)); answered = 1; }
        } else {
            FUZZ_CHECK(r == (forged ? DNS_IN_DROP : DNS_IN_PASS_OTHER));
        }
    }
    return 0;
}
