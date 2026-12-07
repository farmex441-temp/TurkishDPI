/*
 * TurkishDPI - adaptive strategy selection ("akıllı motor"), Win32 shell.
 *
 * Every network the computer joins is identified by its default gateway's
 * MAC address (fallbacks: learn.h, learn_net_id). For each network the
 * [net_<id>] section of TurkishDPI.ini keeps, per preset, a record
 * e<N> = trials,ok,ms,day,t100,o100[,fs] (format, ageing and the order: learn.c,
 * which holds every decision; this file only finds the network and
 * reads/writes the ini). Other keys of the section: Name (adapter name), Dns
 * (chosen clean DNS), u (day the network was last used, for pruning), w (the
 * preset in use, the incumbent of the order), and app.c's bt / b0..b7.
 *
 * Every WritePrivateProfileString rewrites the whole file, so a key is only
 * written when its text really changes, and several changes at once go out
 * in one WritePrivateProfileSection. A value this version cannot parse is
 * left alone. All smart_* functions run on the controller thread (app.c),
 * like app.c's own writes to these sections.
 */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2ipdef.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sysdll.h"
#include "app.h"
#include "presets.h"
#include "learn.h"
#include "smart.h"

#define SEC_CAP 8192          /* one [net_*] section: ~15 short keys */
#define NAMES_MAX (4u << 20)  /* section names of the whole ini: up to 4M characters */

static wchar_t g_net_id[LEARN_ID_CAP] = L"unknown";
static wchar_t g_net_name[64] = L"Ağ";
static int g_net_src = LEARN_SRC_UNKNOWN;
static learn_net_memo_t g_memo;
static learn_peek_cache_t g_peek;   /* smart_network_peek's answer for its route tuple (learn.h) */
static learn_rec_t g_stats[PRESET_COUNT];
static int g_winner = -1;                    /* incumbent of the order, -1 = none */
/* the text each key has in the file right now ("" = absent) */
static wchar_t g_stored[PRESET_COUNT][LEARN_VALUE_CAP];
static wchar_t g_stored_name[64], g_stored_used[16], g_stored_dns[16], g_stored_win[16];
static int g_pruned = -1;
static wchar_t g_secbuf[SEC_CAP];
static wchar_t g_ekey[PRESET_COUNT][8];      /* "e0", "e1", ... */
static const wchar_t K_NAME[] = L"Name", K_USED[] = L"u", K_DNS[] = L"Dns", K_WIN[] = L"w";

static void init_keys(void) {
    if (g_ekey[0][0]) return;
    for (int i = 0; i < PRESET_COUNT; i++) {
        _snwprintf(g_ekey[i], 8, L"e%d", i);   /* "e": engine-2 presets; 1.x "p" keys are ignored */
        g_ekey[i][7] = 0;
    }
}

static void section(wchar_t *out, size_t cap) {
    _snwprintf(out, cap, L"net_%ls", g_net_id);
    out[cap - 1] = 0;
}

static void copy_w(wchar_t *dst, size_t cap, const wchar_t *src) {
    size_t n = wcslen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n * sizeof(wchar_t));
    dst[n] = 0;
}

static void int_text(wchar_t *out, int v) {
    _snwprintf(out, 16, L"%d", v);
    out[15] = 0;
}

static int today(void) {
    FILETIME ft;
    ULARGE_INTEGER u;
    GetSystemTimeAsFileTime(&ft);
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    if (u.QuadPart < 116444736000000000ull) return LEARN_DAY_NONE;
    return learn_day_from_unix((long long)((u.QuadPart - 116444736000000000ull) / 10000000ull));
}

/* The section as one block; returns its length (characters before the final
 * NUL), or (size_t)-1 when it did not fit (callers then use single keys). */
static size_t read_section(const wchar_t *sec, wchar_t *buf, DWORD cap) {
    DWORD n = GetPrivateProfileSectionW(sec, buf, cap, g_ini);
    if (n >= cap - 2) return (size_t)-1;
    return n;
}

static void get_key(const wchar_t *sec, const wchar_t *blk, size_t len, const wchar_t *key,
                    wchar_t *out, DWORD cap) {
    if (len != (size_t)-1) learn_section_get(blk, len, key, out, cap);
    else GetPrivateProfileStringW(sec, key, L"", out, cap, g_ini);
}

/* Writes the changes: one key directly, several in one section rewrite (the
 * section is read again right before, so keys app.c wrote meanwhile stay). */
static void write_keys(const wchar_t *sec, const learn_kv_t *kv, int n) {
    static wchar_t merged[SEC_CAP + 512];
    if (n <= 0) return;
    if (n > 1) {
        size_t len = read_section(sec, g_secbuf, SEC_CAP);
        if (len != (size_t)-1) {
            size_t m = learn_section_merge(g_secbuf, len, kv, n, merged, sizeof(merged) / sizeof(merged[0]));
            if (m && WritePrivateProfileSectionW(sec, merged, g_ini)) return;
        }
    }
    for (int i = 0; i < n; i++) WritePrivateProfileStringW(sec, kv[i].key, kv[i].value, g_ini);
}

/* After a write: the file now holds these values. */
static void stored_now(const learn_kv_t *kv, int n) {
    for (int k = 0; k < n; k++) {
        const wchar_t *v = kv[k].value ? kv[k].value : L"";
        for (int i = 0; i < PRESET_COUNT; i++)
            if (kv[k].key == g_ekey[i]) copy_w(g_stored[i], LEARN_VALUE_CAP, v);
        if (kv[k].key == K_NAME) copy_w(g_stored_name, 64, v);
        if (kv[k].key == K_USED) copy_w(g_stored_used, 16, v);
        if (kv[k].key == K_DNS) copy_w(g_stored_dns, 16, v);
        if (kv[k].key == K_WIN) copy_w(g_stored_win, 16, v);
    }
}

/* Queues key=<text> when the stored text differs. */
static int queue_if(const wchar_t *key, const wchar_t *stored, const wchar_t *val, learn_kv_t *kv, int n) {
    if (!wcscmp(val, stored)) return n;
    kv[n].key = key;
    kv[n].value = val;
    return n + 1;
}

/* A stored day as written by int_text; 0 when it is not one. */
static int stored_day(const wchar_t *s) {
    long long v = 0;
    if (!*s) return 0;
    for (; *s; s++) {
        if (*s < L'0' || *s > L'9') return 0;
        v = v * 10 + (*s - L'0');
        if (v > LEARN_MAX_DAY) return 0;
    }
    return (int)v;
}

/* u=<today> once a day. A stored u after today (the clock is behind) stays:
 * the last-use day never moves backwards, or a corrected clock would make
 * this network look unused since the wrong date (pruning, learn.h). */
static int queue_used(int day, learn_kv_t *kv, int n, wchar_t *buf) {
    if (day == LEARN_DAY_NONE || stored_day(g_stored_used) > day) return n;
    int_text(buf, day);
    return queue_if(K_USED, g_stored_used, buf, kv, n);
}

static int queue_winner(learn_kv_t *kv, int n, wchar_t *buf) {
    if (g_winner < 0) return n;
    int_text(buf, g_winner);
    return queue_if(K_WIN, g_stored_win, buf, kv, n);
}

static void set_learned(void) {
    int n = learn_count_known(g_stats, PRESET_COUNT, today());
    EnterCriticalSection(&g_lock);
    g_ui.learned = n;
    LeaveCriticalSection(&g_lock);
}

/* ---- pruning --------------------------------------------------------------- */

/* All section names, in a buffer grown until they fit (NULL on failure). */
static wchar_t *section_names(DWORD *len) {
    DWORD cap = 16384;
    for (;;) {
        wchar_t *b = (wchar_t *)malloc(cap * sizeof(wchar_t));
        DWORD got;
        if (!b) return NULL;
        got = GetPrivateProfileSectionNamesW(b, cap, g_ini);
        if (got < cap - 2) { *len = got; return b; }
        free(b);
        if (cap >= NAMES_MAX) return NULL;
        cap *= 2;
    }
}

/* Every deletion or stamp rewrites the whole file (~25 ms with 1500
 * sections): at most this many per run, so a start is never held up for
 * long; a huge ini is brought under the cap over a few starts. */
#define PRUNE_WRITES 128

static void prune(void) {
    DWORD len = 0, pos = 0;
    wchar_t *names = section_names(&len);
    int n = 0, cap_n = 0, have_current = 0, dropped = 0, writes = 0, day = today();
    const wchar_t **sec = NULL;
    int *used = NULL;
    unsigned char *keep = NULL, *drop = NULL, *stamp = NULL;

    if (!names) return;
    for (pos = 0; pos < len && names[pos]; pos += (DWORD)wcslen(names + pos) + 1) cap_n++;
    cap_n++;                                     /* room for the current network */
    sec = (const wchar_t **)malloc(cap_n * sizeof(*sec));
    used = (int *)malloc(cap_n * sizeof(*used));
    keep = (unsigned char *)malloc(cap_n);
    drop = (unsigned char *)malloc(cap_n);
    stamp = (unsigned char *)malloc(cap_n);
    if (!sec || !used || !keep || !drop || !stamp) goto out;

    for (pos = 0; pos < len && names[pos]; pos += (DWORD)wcslen(names + pos) + 1) {
        const wchar_t *s = names + pos;
        wchar_t bt[32];
        int st, cur;
        if (_wcsnicmp(s, L"net_", 4)) continue;
        cur = !_wcsicmp(s + 4, g_net_id);
        sec[n] = s;
        /* no u (v2.0.2): the day of bt=; neither, a damaged or a future u:
         * today, stamped below and not dropped in this run */
        GetPrivateProfileStringW(s, L"bt", L"", bt, 32, g_ini);
        used[n] = learn_prune_day((int)GetPrivateProfileIntW(s, K_USED, 0, g_ini),
                                  /* bt= is seconds since 1601 (app.c, now_seconds) */
                                  bt[0] ? learn_unix_from_1601(_wcstoui64(bt, NULL, 10)) : 0, day, &st);
        /* current: u is written on load; otherwise within the write budget */
        stamp[n] = (unsigned char)(st && !cur && writes < PRUNE_WRITES);
        writes += stamp[n];
        keep[n] = cur || !_wcsicmp(s + 4, L"unknown") || st;
        have_current |= cur;
        n++;
    }
    if (!have_current) {             /* the network in use gets a section soon */
        sec[n] = NULL;
        used[n] = day;
        keep[n] = 1;
        stamp[n] = 0;
        n++;
    }
    learn_prune_pick(used, keep, n, LEARN_MAX_NETWORKS, PRUNE_WRITES - writes, drop);
    for (int i = 0; i < n; i++) {
        if (!sec[i]) continue;
        if (drop[i]) {
            if (WritePrivateProfileStringW(sec[i], NULL, NULL, g_ini)) dropped++;
        } else if (stamp[i]) {
            wchar_t v[16];
            int_text(v, day);
            WritePrivateProfileStringW(sec[i], K_USED, v, g_ini);
        }
    }
    g_pruned = dropped;
out:
    free(sec); free(used); free(keep); free(drop); free(stamp);
    free(names);
}

/* ---- network identity ------------------------------------------------------ */

typedef DWORD (WINAPI *get_ipnet_t)(PMIB_IPNET_ROW2);
typedef DWORD (WINAPI *get_uniaddr_t)(PMIB_UNICASTIPADDRESS_ROW);

static FARPROC iphlp_fn(const char *name) {
    HMODULE h = GetModuleHandleW(L"iphlpapi.dll");   /* loaded from System32 by sysdll_init */
    return h ? GetProcAddress(h, name) : NULL;
}

/* Gateway MAC: a neighbour-cache entry only when it is confirmed right now
 * (Reachable) or static (Permanent) - a Stale/Delay/Probe entry may still
 * be the last network's router after an SSID change on the same adapter.
 * Otherwise an active resolution, as in v2.0. gateway_mac_table is the
 * first, non-blocking half (a table read, nothing sent). */
static int gateway_mac_table(const SOCKADDR_INET *gw, NET_IFINDEX ifidx, unsigned char mac[6]) {
    static get_ipnet_t get_ipnet;
    static int looked;
    MIB_IPNET_ROW2 row;
    if (!looked) {
        get_ipnet = (get_ipnet_t)(void *)iphlp_fn("GetIpNetEntry2");
        looked = 1;
    }
    if (!get_ipnet) return 0;
    ZeroMemory(&row, sizeof(row));
    row.Address = *gw;
    row.InterfaceIndex = ifidx;
    if (get_ipnet(&row) == NO_ERROR && row.PhysicalAddressLength == 6 &&
        (row.State == NlnsReachable || row.State == NlnsPermanent)) {
        memcpy(mac, row.PhysicalAddress, 6);
        return 1;
    }
    return 0;
}

static int gateway_mac(const SOCKADDR_INET *gw, NET_IFINDEX ifidx, unsigned char mac[6]) {
    MIB_IPNET_ROW2 row;
    if (gateway_mac_table(gw, ifidx, mac)) return 1;
    ZeroMemory(&row, sizeof(row));
    row.Address = *gw;
    row.InterfaceIndex = ifidx;
    if (ResolveIpNetEntry2(&row, NULL) == NO_ERROR && row.PhysicalAddressLength == 6) {
        memcpy(mac, row.PhysicalAddress, 6);
        return 1;
    }
    return 0;
}

/* Creation time of the local address the route uses: Windows creates the
 * address object anew when the adapter (re)connects and gets its address,
 * so it tells one connection from the next. 0 when unknown. */
static unsigned long long connection_stamp(const SOCKADDR_INET *src, NET_IFINDEX ifidx) {
    static get_uniaddr_t get_uniaddr;
    static int looked;
    MIB_UNICASTIPADDRESS_ROW row;
    if (!looked) {
        get_uniaddr = (get_uniaddr_t)(void *)iphlp_fn("GetUnicastIpAddressEntry");
        looked = 1;
    }
    if (!get_uniaddr) return 0;
    ZeroMemory(&row, sizeof(row));
    row.Address = *src;
    row.InterfaceIndex = ifidx;
    if (get_uniaddr(&row) != NO_ERROR) return 0;
    return (unsigned long long)row.CreationTimeStamp.QuadPart;
}

/* The cheap part of the look-up: IPv4 default route first (exactly the v2.0
 * look-up, so ids stay the same), the IPv6 one only when there is no IPv4
 * route at all. Fills n's route fields (no MAC, no adapter), route and src. */
static void detect_route(learn_net_t *n, MIB_IPFORWARD_ROW2 *route_out, SOCKADDR_INET *src_out) {
    static const unsigned char google6[16] = { 0x20, 0x01, 0x48, 0x60, 0x48, 0x60, 0, 0,
                                               0, 0, 0, 0, 0, 0, 0x88, 0x88 };
    static const unsigned char zero16[16];
    MIB_IPFORWARD_ROW2 route;
    SOCKADDR_INET dst, src;
    NET_IFINDEX ifidx = 0;

    ZeroMemory(n, sizeof(*n));
    ZeroMemory(&route, sizeof(route));
    ZeroMemory(&dst, sizeof(dst));
    ZeroMemory(&src, sizeof(src));
    dst.Ipv4.sin_family = AF_INET;
    dst.Ipv4.sin_addr.s_addr = htonl(0x08080808);   /* any public address */
    if (GetBestRoute2(NULL, 0, NULL, &dst, 0, &route, &src) == NO_ERROR) {
        n->has_route = 1;
        ifidx = route.InterfaceIndex;
        if (route.NextHop.si_family == AF_INET && route.NextHop.Ipv4.sin_addr.s_addr) {
            n->gw_family = 4;
            memcpy(n->gw_addr, &route.NextHop.Ipv4.sin_addr, 4);
        }
    } else {
        ZeroMemory(&route, sizeof(route));
        ZeroMemory(&dst, sizeof(dst));
        ZeroMemory(&src, sizeof(src));
        dst.Ipv6.sin6_family = AF_INET6;
        memcpy(&dst.Ipv6.sin6_addr, google6, 16);
        if (GetBestRoute2(NULL, 0, NULL, &dst, 0, &route, &src) == NO_ERROR) {
            n->has_route = 1;
            ifidx = route.InterfaceIndex;
            if (route.NextHop.si_family == AF_INET6 &&
                memcmp(&route.NextHop.Ipv6.sin6_addr, zero16, 16)) {
                n->gw_family = 6;
                memcpy(n->gw_addr, &route.NextHop.Ipv6.sin6_addr, 16);
            }
        }
    }
    n->if_index = ifidx;
    if (n->gw_family) n->conn = connection_stamp(&src, ifidx);
    *route_out = route;
    *src_out = src;
}

/* The route tuple the peek's cache is keyed on (learn_peek_get), with the
 * gateway's MAC from the neighbour table (no resolution). */
static void route_key(const learn_net_t *n, const MIB_IPFORWARD_ROW2 *route, const SOCKADDR_INET *src,
                      learn_route_key_t *k) {
    ZeroMemory(k, sizeof(*k));
    k->has_route = n->has_route;
    k->family = n->gw_family;
    k->if_index = n->if_index;
    memcpy(k->next_hop, n->gw_addr, sizeof(k->next_hop));
    if (src->si_family == AF_INET) {
        k->src_family = 4;
        memcpy(k->src, &src->Ipv4.sin_addr, 4);
    } else if (src->si_family == AF_INET6) {
        k->src_family = 6;
        memcpy(k->src, &src->Ipv6.sin6_addr, 16);
    }
    /* the creation time even for an on-link route (conn is only read with a
     * gateway): the key must tell a reconnect */
    k->stamp = n->has_route && n->if_index ? connection_stamp(src, n->if_index) : 0;
    if (n->gw_family) k->has_mac = gateway_mac_table(&route->NextHop, n->if_index, k->mac);
}

/* The expensive part: the gateway's MAC (may resolve synchronously; not when
 * the table already gave it: known_mac) and the adapter's name and GUID. */
static void detect_rest(learn_net_t *n, const MIB_IPFORWARD_ROW2 *route, const unsigned char *known_mac,
                        wchar_t *name, size_t name_cap) {
    NET_IFINDEX ifidx = n->if_index;
    if (n->gw_family && known_mac) {
        memcpy(n->mac, known_mac, 6);
        n->has_mac = 1;
    } else if (n->gw_family) {
        n->has_mac = gateway_mac(&route->NextHop, ifidx, n->mac);
    }
    if (ifidx) {
        MIB_IF_ROW2 ifr;
        ZeroMemory(&ifr, sizeof(ifr));
        ifr.InterfaceIndex = ifidx;
        if (GetIfEntry2(&ifr) == NO_ERROR) {
            if (ifr.Alias[0]) copy_w(name, name_cap, ifr.Alias);
            memcpy(n->if_guid, &ifr.InterfaceGuid, 16);
            n->has_guid = 1;
        }
    }
}

static void detect(learn_net_t *n, wchar_t *name, size_t name_cap) {
    MIB_IPFORWARD_ROW2 route;
    SOCKADDR_INET src;
    detect_route(n, &route, &src);
    detect_rest(n, &route, NULL, name, name_cap);
}

/* ---- loading --------------------------------------------------------------- */

/* Reads one section into g_stats and the caches of stored text; parse[i] gets
 * learn_parse's result. Returns 1 when the section exists (holds any key). */
static int load_section(const wchar_t *sec, int *parse) {
    size_t len = read_section(sec, g_secbuf, SEC_CAP);
    wchar_t w[16];
    for (int i = 0; i < PRESET_COUNT; i++) {
        get_key(sec, g_secbuf, len, g_ekey[i], g_stored[i], LEARN_VALUE_CAP);
        parse[i] = learn_parse(g_stored[i], &g_stats[i]);
    }
    get_key(sec, g_secbuf, len, K_NAME, g_stored_name, 64);
    get_key(sec, g_secbuf, len, K_USED, g_stored_used, 16);
    get_key(sec, g_secbuf, len, K_DNS, g_stored_dns, 16);
    get_key(sec, g_secbuf, len, K_WIN, g_stored_win, 16);
    copy_w(w, 16, g_stored_win);
    g_winner = w[0] ? _wtoi(w) : -1;
    if (g_winner < 0 || g_winner >= PRESET_COUNT || g_stats[g_winner].trials == 0) g_winner = -1;
    return len != 0;
}

/* Queues every e<N> whose canonical text differs from the stored one: a
 * v2.0.x record (no day) gets today's day, an impossible one (ok > trials,
 * huge counts) is repaired; a day after today (the clock is behind) is kept.
 * Values that are not a record, or carry a later version's extra fields, are
 * left as they are. Happens once; afterwards the texts are equal. */
static int queue_records(int day, const int *parse, learn_kv_t *kv, int n, wchar_t up[][LEARN_VALUE_CAP]) {
    for (int i = 0; i < PRESET_COUNT; i++) {
        if (parse[i] != 1) continue;
        learn_fix_loaded(&g_stats[i], day);
        learn_format(&g_stats[i], up[i], LEARN_VALUE_CAP);
        if (!up[i][0] || !wcscmp(up[i], g_stored[i])) continue;
        kv[n].key = g_ekey[i];
        kv[n].value = up[i];
        n++;
    }
    return n;
}

void smart_network_changed(void) {
    static wchar_t up[PRESET_COUNT][LEARN_VALUE_CAP];
    static wchar_t dns[16], used[16], win[16];
    static int first = 1;
    learn_net_t net;
    wchar_t id[LEARN_ID_CAP];
    wchar_t name[64] = L"Ağ";
    wchar_t sec[64];
    learn_kv_t kv[PRESET_COUNT + 4];
    int parse[PRESET_COUNT];
    int nkv = 0, src, day = today(), present, is_new;

    init_keys();
    learn_peek_drop(&g_peek);   /* identified anew: the next peek looks again */
    detect(&net, name, 64);
    src = learn_net_id(&net, &g_memo, id);

    EnterCriticalSection(&g_lock);
    copy_w(g_net_id, LEARN_ID_CAP, id);
    copy_w(g_net_name, 64, name);
    copy_w(g_ui.network, sizeof(g_ui.network) / sizeof(g_ui.network[0]), name);
    LeaveCriticalSection(&g_lock);
    g_net_src = src;

    section(sec, 64);
    present = load_section(sec, parse);
    is_new = !present;
    if (present) {
        nkv = queue_records(day, parse, kv, 0, up);
    } else if (src == LEARN_SRC_IFACE ||
               ((src == LEARN_SRC_MAC || src == LEARN_SRC_PREV) && net.gw_family == 6)) {
        /* An id the v2.0 code could not find (PPPoE/VPN adapter, IPv6-only
         * router) was "unknown" there: start from what was learned under that
         * name, copied once into this network's own section. */
        load_section(L"net_unknown", parse);
        copy_w(dns, 16, g_stored_dns);
        for (int i = 0; i < PRESET_COUNT; i++) {
            g_stored[i][0] = 0;                    /* not in this section yet */
            if (parse[i] != 1) { memset(&g_stats[i], 0, sizeof(g_stats[i])); continue; }
            learn_fix_loaded(&g_stats[i], day);
            learn_format(&g_stats[i], up[i], LEARN_VALUE_CAP);
            if (!up[i][0]) continue;
            kv[nkv].key = g_ekey[i];
            kv[nkv].value = up[i];
            nkv++;
        }
        g_stored_name[0] = g_stored_used[0] = g_stored_dns[0] = g_stored_win[0] = 0;
        if (nkv && dns[0]) {
            kv[nkv].key = K_DNS;
            kv[nkv].value = dns;
            nkv++;
        }
        if (!nkv) g_winner = -1;
        nkv = queue_winner(kv, nkv, win);
        present = nkv > 0;
    }
    if (present) nkv = queue_used(day, kv, nkv, used);   /* last use, for pruning */
    write_keys(sec, kv, nkv);
    stored_now(kv, nkv);

    if (first || is_new) prune();
    first = 0;
    set_learned();
}

const wchar_t *smart_network_id(void) {
    return g_net_id;
}

void smart_network_peek_drop(void) {
    learn_peek_drop(&g_peek);
}

int smart_network_peek(wchar_t *out, size_t cap) {
    learn_net_t net;
    learn_net_memo_t memo = g_memo;   /* a copy: the real memo is identify's alone */
    learn_route_key_t key;
    MIB_IPFORWARD_ROW2 route;
    SOCKADDR_INET srca;
    wchar_t id[LEARN_ID_CAP];
    wchar_t name[64] = L"";
    int src;
    ULONGLONG now = GetTickCount64();
    if (!out || !cap) return 0;
    out[0] = 0;
    detect_route(&net, &route, &srca);            /* cheap: no neighbour resolution */
    route_key(&net, &route, &srca, &key);         /* the table's MAC: a read, nothing sent */
    if (learn_peek_get(&g_peek, &key, now, out, cap) == 1)
        return 1;                                 /* same route, connection and router: no resolution */
    /* the table's MAC is used as it is (the id then matches the key); without
     * one the full look-up runs, and its answer is not cached */
    detect_rest(&net, &route, key.has_mac ? key.mac : NULL, name, 64);
    src = learn_net_id(&net, &memo, id);
    learn_peek_put(&g_peek, &key, src, id, now);
    if (src == LEARN_SRC_UNKNOWN) return 0;
    copy_w(out, cap, id);
    return 1;
}

const wchar_t *smart_network_name(void) {
    return g_net_name;
}

const char *smart_network_source(void) {
    switch (g_net_src) {
    case LEARN_SRC_MAC:   return "mac";
    case LEARN_SRC_PREV:  return "prev";
    case LEARN_SRC_GW:    return "gw";
    case LEARN_SRC_IFACE: return "iface";
    default:              return "unknown";
    }
}

int smart_pruned(void) {
    return g_pruned;
}

void smart_order(int *order, int n) {
    if (n > PRESET_COUNT) n = PRESET_COUNT;
    learn_order(g_stats, n, today(), g_winner, order);
}

/* Writes what changed after g_stats[preset] was updated: the record, the
 * adapter name, the incumbent, the day of last use. The incumbent is never
 * set here: only the controller names it (smart_set_winner), so neither an
 * explored preset nor a manual choice that works becomes it. */
static void store_record(int preset, int day) {
    static wchar_t val[LEARN_VALUE_CAP], used[16], win[16];
    wchar_t sec[64];
    learn_kv_t kv[4];
    int n = 0;

    section(sec, 64);
    learn_format(&g_stats[preset], val, LEARN_VALUE_CAP);
    n = queue_if(g_ekey[preset], g_stored[preset], val, kv, n);
    n = queue_if(K_NAME, g_stored_name, g_net_name, kv, n);
    n = queue_winner(kv, n, win);
    n = queue_used(day, kv, n, used);
    write_keys(sec, kv, n);
    stored_now(kv, n);
    set_learned();
}

void smart_record(int preset, int ok, int avg_ms) {
    int day = today();
    if (preset < 0 || preset >= PRESET_COUNT) return;
    init_keys();
    learn_update(&g_stats[preset], ok, avg_ms, day);
    store_record(preset, day);
}

/* A verified fast start's success: at most one per day, preset and network
 * (learn_update_fast; the day is kept in the record). Returns 1 when it
 * counted, 0 when it was skipped (nothing written). */
int smart_record_fast(int preset, int avg_ms) {
    int day = today();
    if (preset < 0 || preset >= PRESET_COUNT) return 0;
    init_keys();
    if (!learn_update_fast(&g_stats[preset], avg_ms, day)) return 0;
    store_record(preset, day);
    return 1;
}

/* "The provider changed its method" (ctl_method_changed): this network's
 * record of preset cut to ~4 effective results (learn_reduce). *t_before /
 * *t_after (may be NULL): its weight in 1/100 of a result. Returns 1 when it
 * was reduced (and written), 0 when it was already that light. */
int smart_reduce(int preset, int *t_before, int *t_after) {
    int day = today();
    if (t_before) *t_before = 0;
    if (t_after) *t_after = 0;
    if (preset < 0 || preset >= PRESET_COUNT) return 0;
    init_keys();
    if (t_before) {   /* aged to today first, as learn_reduce does: the pair shows only the cut */
        learn_rec_t aged = g_stats[preset];
        learn_age(&aged, day);
        *t_before = aged.t100;
    }
    if (!learn_reduce(&g_stats[preset], LEARN_REDUCE_T100, day)) return 0;
    if (t_after) *t_after = g_stats[preset].t100;
    store_record(preset, day);
    return 1;
}

void smart_set_winner(int preset) {
    static wchar_t win[16];
    wchar_t sec[64];
    learn_kv_t kv[1];
    int n;
    if (preset < 0 || preset >= PRESET_COUNT) return;
    g_winner = preset;
    section(sec, 64);
    n = queue_winner(kv, 0, win);
    write_keys(sec, kv, n);
    stored_now(kv, n);
}

int smart_known(int preset) {
    return preset >= 0 && preset < PRESET_COUNT && learn_known(&g_stats[preset], today());
}

int smart_learned_count(void) {
    return learn_count_known(g_stats, PRESET_COUNT, today());
}

int smart_best(void) {
    return learn_best(g_stats, PRESET_COUNT, today(), g_winner);
}

long smart_score(int preset) { return preset >= 0 && preset < PRESET_COUNT ? learn_score_q(&g_stats[preset], today()) : 0; }
int smart_rec(int preset, int *cls, int *trials, int *ok, int *ms) { if (preset < 0 || preset >= PRESET_COUNT) return 0; *cls = learn_class(&g_stats[preset], today()); *trials = g_stats[preset].trials; *ok = g_stats[preset].ok; *ms = g_stats[preset].ms; return 1; }

int smart_get_dns(int def) {
    wchar_t sec[64];
    section(sec, 64);
    return (int)GetPrivateProfileIntW(sec, K_DNS, def, g_ini);
}

void smart_set_dns(int dns) {
    static wchar_t v[16], used[16];
    wchar_t sec[64];
    learn_kv_t kv[2];
    int n = 0;
    section(sec, 64);
    int_text(v, dns);
    n = queue_if(K_DNS, g_stored_dns, v, kv, n);
    n = queue_used(today(), kv, n, used);
    write_keys(sec, kv, n);
    stored_now(kv, n);
}
