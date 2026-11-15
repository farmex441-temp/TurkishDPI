/*
 * TurkishDPI - adaptive strategy selection ("akıllı motor"), Win32 shell.
 *
 * Every network the computer joins is identified by its default gateway's
 * MAC address (fallbacks: learn.h, learn_net_id). For each network the
 * [net_<id>] section of TurkishDPI.ini keeps, per preset, a record
 * e<N> = trials,ok,ms,day (format, ageing and the order: learn.c, which holds
 * every decision; this file only finds the network and reads/writes the ini).
 * Other keys of the section: Name (adapter name), Dns (chosen clean DNS),
 * u (day the network was last used, for pruning), and app.c's bt / b0..b7.
 *
 * Every WritePrivateProfileString rewrites the whole file, so a key is only
 * written when its text really changes, and several changes at once go out
 * in one WritePrivateProfileSection. All smart_* functions run on the
 * controller thread (app.c), like app.c's own writes to these sections.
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
#define NAMES_CAP 16384       /* section names of the whole ini */
#define MAX_SECTIONS 256      /* [net_*] sections looked at per pruning run */

static wchar_t g_net_id[LEARN_ID_CAP] = L"unknown";
static wchar_t g_net_name[64] = L"Ağ";
static int g_net_src = LEARN_SRC_UNKNOWN;
static learn_net_memo_t g_memo;
static learn_rec_t g_stats[PRESET_COUNT];
/* the text each key has in the file right now ("" = absent) */
static wchar_t g_stored[PRESET_COUNT][LEARN_VALUE_CAP];
static wchar_t g_stored_name[64], g_stored_used[16], g_stored_dns[16];
static int g_pruned = -1;
static wchar_t g_secbuf[SEC_CAP];
static wchar_t g_ekey[PRESET_COUNT][8];      /* "e0", "e1", ... */
static const wchar_t K_NAME[] = L"Name", K_USED[] = L"u", K_DNS[] = L"Dns";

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
    }
}

/* Queues u=<today> when the stored day of last use differs (once a day). */
static int queue_used(int day, learn_kv_t *kv, int n, wchar_t *buf) {
    _snwprintf(buf, 16, L"%d", day);
    buf[15] = 0;
    if (day == LEARN_DAY_NONE || !wcscmp(buf, g_stored_used)) return n;
    kv[n].key = K_USED;
    kv[n].value = buf;
    return n + 1;
}

static void set_learned(void) {
    int n = learn_count_known(g_stats, PRESET_COUNT, today());
    EnterCriticalSection(&g_lock);
    g_ui.learned = n;
    LeaveCriticalSection(&g_lock);
}

/* ---- pruning --------------------------------------------------------------- */

static void prune(void) {
    static wchar_t names[NAMES_CAP];
    const wchar_t *sec[MAX_SECTIONS + 1];
    int used[MAX_SECTIONS + 1], n = 0, have_current = 0, dropped = 0;
    unsigned char cur[MAX_SECTIONS + 1], drop[MAX_SECTIONS + 1];
    DWORD got = GetPrivateProfileSectionNamesW(names, NAMES_CAP, g_ini);
    size_t pos = 0;

    while (pos < got && names[pos] && n < MAX_SECTIONS) {
        const wchar_t *s = names + pos;
        pos += wcslen(s) + 1;
        if (_wcsnicmp(s, L"net_", 4)) continue;
        sec[n] = s;
        used[n] = (int)GetPrivateProfileIntW(s, K_USED, LEARN_DAY_NONE, g_ini);
        if (used[n] < 0 || used[n] > LEARN_MAX_DAY) used[n] = LEARN_DAY_NONE;
        cur[n] = !_wcsicmp(s + 4, g_net_id);
        have_current |= cur[n];
        n++;
    }
    if (!have_current) {             /* the network in use gets a section soon */
        sec[n] = NULL;
        used[n] = today();
        cur[n] = 1;
        n++;
    }
    learn_prune_pick(used, cur, n, LEARN_MAX_NETWORKS, drop);
    for (int i = 0; i < n; i++)
        if (drop[i] && sec[i] && WritePrivateProfileStringW(sec[i], NULL, NULL, g_ini)) dropped++;
    g_pruned = dropped;
}

/* ---- network identity ------------------------------------------------------ */

typedef DWORD (WINAPI *get_ipnet_t)(PMIB_IPNET_ROW2);

/* Gateway MAC: the neighbour cache first (ResolveIpNetEntry2 flushes the
 * entry and asks again, which fails while ARP/ND is not answered for a
 * moment, e.g. at logon), then an active resolution. */
static int gateway_mac(const SOCKADDR_INET *gw, NET_IFINDEX ifidx, unsigned char mac[6]) {
    static get_ipnet_t get_ipnet;
    static int looked;
    MIB_IPNET_ROW2 row;
    if (!looked) {
        HMODULE h = GetModuleHandleW(L"iphlpapi.dll");   /* loaded from System32 by sysdll_init */
        get_ipnet = h ? (get_ipnet_t)(void *)GetProcAddress(h, "GetIpNetEntry2") : NULL;
        looked = 1;
    }
    if (get_ipnet) {
        ZeroMemory(&row, sizeof(row));
        row.Address = *gw;
        row.InterfaceIndex = ifidx;
        if (get_ipnet(&row) == NO_ERROR && row.PhysicalAddressLength == 6 &&
            row.State != NlnsUnreachable && row.State != NlnsIncomplete) {
            memcpy(mac, row.PhysicalAddress, 6);
            return 1;
        }
    }
    ZeroMemory(&row, sizeof(row));
    row.Address = *gw;
    row.InterfaceIndex = ifidx;
    if (ResolveIpNetEntry2(&row, NULL) == NO_ERROR && row.PhysicalAddressLength == 6) {
        memcpy(mac, row.PhysicalAddress, 6);
        return 1;
    }
    return 0;
}

/* IPv4 default route first (exactly the v2.0 look-up, so ids stay the same);
 * the IPv6 one only when there is no IPv4 route at all. */
static void detect(learn_net_t *n, wchar_t *name, size_t name_cap) {
    static const unsigned char google6[16] = { 0x20, 0x01, 0x48, 0x60, 0x48, 0x60, 0, 0,
                                               0, 0, 0, 0, 0, 0, 0x88, 0x88 };
    static const unsigned char zero16[16];
    MIB_IPFORWARD_ROW2 route;
    SOCKADDR_INET dst, src;
    NET_IFINDEX ifidx = 0;

    ZeroMemory(n, sizeof(*n));
    ZeroMemory(&route, sizeof(route));
    ZeroMemory(&dst, sizeof(dst));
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
    if (n->gw_family)
        n->has_mac = gateway_mac(&route.NextHop, ifidx, n->mac);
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

/* ---- loading --------------------------------------------------------------- */

/* Reads one section into g_stats and the caches of stored text. Returns 1
 * when the section exists (holds any key). */
static int load_section(const wchar_t *sec) {
    size_t len = read_section(sec, g_secbuf, SEC_CAP);
    for (int i = 0; i < PRESET_COUNT; i++) {
        get_key(sec, g_secbuf, len, g_ekey[i], g_stored[i], LEARN_VALUE_CAP);
        learn_parse(g_stored[i], &g_stats[i]);
    }
    get_key(sec, g_secbuf, len, K_NAME, g_stored_name, 64);
    get_key(sec, g_secbuf, len, K_USED, g_stored_used, 16);
    get_key(sec, g_secbuf, len, K_DNS, g_stored_dns, 16);
    return len != 0;
}

/* Queues every e<N> whose canonical text differs from the stored one: a
 * v2.0.x record (no day) gets today's day, a damaged one is rewritten in its
 * safe form or removed. Happens once; afterwards the texts are equal. */
static int queue_records(int day, learn_kv_t *kv, int n, wchar_t up[][LEARN_VALUE_CAP]) {
    for (int i = 0; i < PRESET_COUNT; i++) {
        if (!g_stored[i][0]) continue;
        if (g_stats[i].day == LEARN_DAY_NONE) g_stats[i].day = day;
        learn_format(&g_stats[i], up[i], LEARN_VALUE_CAP);
        if (!wcscmp(up[i], g_stored[i])) continue;
        kv[n].key = g_ekey[i];
        kv[n].value = up[i][0] ? up[i] : NULL;
        n++;
    }
    return n;
}

void smart_network_changed(void) {
    static wchar_t up[PRESET_COUNT][LEARN_VALUE_CAP];
    static wchar_t dns[16], used[16];
    static int first = 1;
    learn_net_t net;
    wchar_t id[LEARN_ID_CAP];
    wchar_t name[64] = L"Ağ";
    wchar_t sec[64];
    learn_kv_t kv[PRESET_COUNT + 3];
    int nkv = 0, src, day = today(), present, is_new;

    init_keys();
    detect(&net, name, 64);
    src = learn_net_id(&net, &g_memo, id);

    EnterCriticalSection(&g_lock);
    copy_w(g_net_id, LEARN_ID_CAP, id);
    copy_w(g_net_name, 64, name);
    copy_w(g_ui.network, sizeof(g_ui.network) / sizeof(g_ui.network[0]), name);
    LeaveCriticalSection(&g_lock);
    g_net_src = src;

    section(sec, 64);
    present = load_section(sec);
    is_new = !present;
    if (present) {
        nkv = queue_records(day, kv, 0, up);
    } else if (src == LEARN_SRC_IFACE ||
               ((src == LEARN_SRC_MAC || src == LEARN_SRC_PREV) && net.gw_family == 6)) {
        /* An id the v2.0 code could not find (PPPoE/VPN adapter, IPv6-only
         * router) was "unknown" there: start from what was learned under that
         * name, copied once into this network's own section. */
        load_section(L"net_unknown");
        copy_w(dns, 16, g_stored_dns);
        for (int i = 0; i < PRESET_COUNT; i++) {
            if (g_stats[i].day == LEARN_DAY_NONE) g_stats[i].day = day;
            learn_format(&g_stats[i], up[i], LEARN_VALUE_CAP);
            g_stored[i][0] = 0;                    /* not in this section yet */
            if (!up[i][0]) continue;
            kv[nkv].key = g_ekey[i];
            kv[nkv].value = up[i];
            nkv++;
        }
        g_stored_name[0] = g_stored_used[0] = g_stored_dns[0] = 0;
        if (nkv && dns[0]) {
            kv[nkv].key = K_DNS;
            kv[nkv].value = dns;
            nkv++;
        }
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
    learn_order(g_stats, n, today(), order);
}

void smart_record(int preset, int ok, int avg_ms) {
    static wchar_t val[LEARN_VALUE_CAP], used[16];
    wchar_t sec[64];
    learn_kv_t kv[3];
    int n = 0, day = today();

    if (preset < 0 || preset >= PRESET_COUNT) return;
    init_keys();
    learn_update(&g_stats[preset], ok, avg_ms, day);
    /* what changed: the record, the adapter name, the day of last use */
    section(sec, 64);
    learn_format(&g_stats[preset], val, LEARN_VALUE_CAP);
    if (wcscmp(val, g_stored[preset])) {
        kv[n].key = g_ekey[preset];
        kv[n].value = val[0] ? val : NULL;
        n++;
    }
    if (wcscmp(g_net_name, g_stored_name)) {
        kv[n].key = K_NAME;
        kv[n].value = g_net_name;
        n++;
    }
    n = queue_used(day, kv, n, used);
    write_keys(sec, kv, n);
    stored_now(kv, n);
    set_learned();
}

int smart_known(int preset) {
    return preset >= 0 && preset < PRESET_COUNT && learn_known(&g_stats[preset], today());
}

int smart_learned_count(void) {
    return learn_count_known(g_stats, PRESET_COUNT, today());
}

int smart_best(void) {
    return learn_best(g_stats, PRESET_COUNT, today());
}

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
    _snwprintf(v, 16, L"%d", dns);
    v[15] = 0;
    if (wcscmp(v, g_stored_dns)) {
        kv[n].key = K_DNS;
        kv[n].value = v;
        n++;
    }
    n = queue_used(today(), kv, n, used);
    write_keys(sec, kv, n);
    stored_now(kv, n);
}
