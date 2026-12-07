/* Manual connectivity / latency check of the auto-detector's probes (no admin needed). */
#include <winsock2.h>
#include <stdio.h>
#include "probe.h"
#include "presets.h"
#include "sysdll.h"

int main(void) {
    WSADATA w;
    const wchar_t *h[] = { L"www.google.com", L"www.microsoft.com", L"discord.com",
                           L"www.roblox.com", L"www.wattpad.com" };
    int r[5], ms[5];
    char blk[4][16];
    int nb;
    DWORD t;

    if (!sysdll_init()) return 1;
    WSAStartup(MAKEWORD(2, 2), &w);
    for (int i = 0; i < DNS_SERVER_COUNT; i++) {
        int best = 1 << 30;
        for (int k = 0; k < 3; k++) {          /* best of three = RTT without noise */
            int m = probe_dns_ms(DNS_SERVERS[i].v4, DNS_SERVERS[i].port, "www.google.com", 1500, NULL, NULL);
            if (m >= 0 && m < best) best = m;
        }
        printf("dns %-15s:%-5u -> %s", DNS_SERVERS[i].v4, DNS_SERVERS[i].port, best < (1 << 30) ? "OK" : "fail");
        if (best < (1 << 30)) printf(" %d ms", best);
        printf("\n");
    }
    t = GetTickCount();
    nb = probe_learn_block_ips(DNS_SERVERS[0].v4, DNS_SERVERS[0].port, blk, 4);
    printf("learned block-page IPs: %d", nb);
    for (int i = 0; i < nb; i++) printf(" %s", blk[i]);
    printf(" (took %lu ms)\n", GetTickCount() - t);

    /* typed names: what the site box would pass on */
    {
        static const wchar_t *typed[] = { L"https://WWW.Discord.com/x", L"\u00e7i\u00e7ek.com",
                                          L"b\u00fccher.de", L"\u00dcN\u0130VERS\u0130TE.edu.tr", L"1.2.3.4" };
        for (int i = 0; i < 5; i++) {
            wchar_t n[256];
            /* print only the ASCII result: %ls stops at the first character the console cannot convert */
            printf("typed #%d -> %ls\n", i,probe_normalize_host(typed[i], n, 256) ? n : L"(invalid)");
        }
    }

    probe_flush_dns_cache();
    t = GetTickCount();
    probe_https_many(h, 5, 5000, r, ms);
    for (int i = 0; i < 5; i++)
        printf("https %-18ls -> %s %d ms (TCP+TLS)\n", h[i], r[i] ? "OK" : "BLOCKED/fail", ms[i]);
    printf("took %lu ms\n", GetTickCount() - t);

    /* site diagnosis (what "Test et" reports when a site does not open) */
    {
        static const wchar_t *dh[] = { L"discord.com", L"www.wattpad.com", L"no-such-host.invalid" };
        for (int i = 0; i < 3; i++) {
            diag_facts_t f;
            probe_collect_facts(dh[i], DNS_SERVERS[0].v4, DNS_SERVERS[0].port,
                                (const char (*)[16])blk, nb, 4000, &f);
            printf("diag %-22ls -> %-10s (sys dns %d/%d forged, clean %d, tcp %d/%d, https %d %s cert 0x%x)\n",
                   dh[i], diag_code(diag_classify(&f)), f.sys_bogus, f.sys_n, f.clean_n,
                   f.tcp_ok, f.tcp_tried, f.https_ok, diag_https_code((diag_https_t)f.https_fail), f.cert_flags);
        }
    }

    /* network kind: the real control sites, then (to see each root class and
     * certificate reason) public test hosts with deliberately broken TLS */
    {
        static const wchar_t *ctl[] = { L"www.google.com", L"www.microsoft.com", PROBE_NETKIND_EXTRA_CTL };
        static const wchar_t *bad[] = { L"untrusted-root.badssl.com", L"self-signed.badssl.com",
                                        L"expired.badssl.com", L"wrong.host.badssl.com" };
        static const char *rootn[] = { "none", "public", "av", "foreign", "unknown" };
        netkind_facts_t nf;
        for (int round = 0; round < 2; round++) {
            const wchar_t *const *hs = round ? bad : ctl;
            int n = round ? 4 : 3;
            t = GetTickCount();
            if (probe_collect_netkind(hs, n, (const char (*)[16])blk, nb, 6000, &nf) != 0) {
                printf("netkind: cancelled\n");
                continue;
            }
            printf("netkind %s -> %s hint 0x%x (captive %d, clock %d, net_up %d, proxy auto %d pac %d manual %d "
                   "local %d unknown %d; took %lu ms)\n",
                   round ? "[broken-TLS test hosts]" : "[control sites]", netkind_code(netkind_classify(&nf)),
                   netkind_hint(&nf), nf.captive, nf.clock, nf.net_up, nf.proxy_autodetect, nf.proxy_pac,
                   nf.proxy_manual, nf.proxy_local, nf.proxy_unknown, GetTickCount() - t);
            /* only the low 16 bits of the issuer hash: enough to see which sites agree */
            for (int i = 0; i < nf.nctl; i++)
                printf("  %-26ls https %-7s cert 0x%02x root %-7s av %d dns_poison %d op %d issuer %04x\n", hs[i],
                       diag_https_code((diag_https_t)nf.ctl[i].https), nf.ctl[i].cert_flags,
                       rootn[nf.ctl[i].root], nf.ctl[i].av, nf.ctl[i].dns_poison, nf.ctl[i].op,
                       (unsigned)(nf.ctl[i].issuer_id & 0xFFFF));
        }
    }
    return 0;
}
