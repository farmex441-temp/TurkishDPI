/*
 * TurkishDPI - settings in the ini ([TurkishDPI] section): load/save, the
 * target and control site lists.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <limits.h>
#include "app_int.h"
#include "presets.h"
#include "ctlrules.h"

/*
 * Two kinds of target (ctl_split_targets has the rule):
 *   required  the built-in defaults that Targets= names (all of them when
 *             it names none): they alone decide whether a preset works
 *             (scan winner, watchdog, site test);
 *   user      the user's sites ("Sitelerim"): Sites= plus every other name
 *             in Targets= (learned by a site test, by a 2.1.0, or written by
 *             hand): probed and shown, never deciding.
 * The same rule reads an ini with or without Sites= (2.1.0 and older), and
 * one where a 2.1.0 learned a site into Targets= after a downgrade. The ini
 * is only written when a site is added or removed: Sites= then gets the
 * whole user list; Targets= is left as it is (a 2.1.0 started later still
 * finds its list), except that a removed site is taken out of it too.
 */
#define BUILTIN_TARGETS L"discord.com,www.roblox.com,www.wattpad.com"
static const wchar_t *const BUILTIN[] = { L"discord.com", L"www.roblox.com", L"www.wattpad.com" };
#define NBUILTIN ((int)(sizeof(BUILTIN) / sizeof(BUILTIN[0])))
/* required targets: room for 2 control sites in the fast start's round */
#define MAX_REQUIRED (PROBE_MAX_HOSTS - 2)
#define LIST_CAP 512
static wchar_t g_targets_buf[LIST_CAP] = BUILTIN_TARGETS;
static wchar_t g_sites_buf[LIST_CAP];
static wchar_t g_control_buf[256] = L"www.google.com,www.microsoft.com";
static const wchar_t *g_t_raw[PROBE_MAX_HOSTS];   /* Targets= as loaded (normalised) */
static int g_nt_raw;
const wchar_t *g_targets[PROBE_MAX_HOSTS], *g_sites[PROBE_MAX_HOSTS], *g_control[PROBE_MAX_HOSTS];
int g_ntargets, g_nsites, g_ncontrol;

/* config_save's keys and the values the ini holds (as loaded or last
 * written): only a changed value is written */
static const wchar_t *const SAVE_KEYS[] = { L"Auto", L"Preset", L"Dns", L"PaymentProtection", L"DnsHybrid",
                                            L"WatchdogMinutes", L"AutoUpdate", L"AutostartOffered" };
#define NSAVE ((int)(sizeof(SAVE_KEYS) / sizeof(SAVE_KEYS[0])))
static int g_saved[NSAVE];
static int g_autostart_offered;   /* AutostartOffered (3.0.0 home) */

/* any [net_*] section: this ini learned a network (an installation older
 * than the AutostartOffered key) */
static int ini_has_network(void) {
    static wchar_t names[8192];
    DWORD n = GetPrivateProfileSectionNamesW(names, 8192, g_ini);
    for (const wchar_t *p = names; n && p < names + n && *p; p += wcslen(p) + 1)
        if (!wcsncmp(p, L"net_", 4)) return 1;
    return 0;
}

/* ---------- config ---------- */
int ini_int(const wchar_t *key, int def) {
    return (int)GetPrivateProfileIntW(L"TurkishDPI", key, def, g_ini);
}

void ini_str(const wchar_t *key, wchar_t *out, DWORD cap) {
    if (!cap) return;
    GetPrivateProfileStringW(L"TurkishDPI", key, L"", out, cap, g_ini);
    out[cap - 1] = 0;
}

void ini_set_str(const wchar_t *key, const wchar_t *v) {
    WritePrivateProfileStringW(L"TurkishDPI", key, v, g_ini);
}

static BOOL ini_set_int(const wchar_t *key, int v) {
    wchar_t b[16];
    swprintf(b, 16, L"%d", v);
    return WritePrivateProfileStringW(L"TurkishDPI", key, b, g_ini);
}

/*
 * The list in buf (as read from the ini) with every entry in the form the
 * probes use (probe_normalize_host: lower case, punycode, no scheme/path),
 * invalid entries, duplicates (in any spelling) and entries beyond max
 * dropped with a log line. Rewritten in place; the ini itself is not
 * touched. Returns the count; out[] points into buf.
 */
static int load_hosts(wchar_t *buf, size_t cap, const wchar_t **out, int max, const char *list) {
    wchar_t raw[LIST_CAP], host[CTL_HOST_CAP];   /* the longest list entry (ctlrules.h) */
    size_t used = 0;
    int k = 0, invalid = 0, full = 0, dup = 0;
    wchar_t *p = raw;
    wcsncpy(raw, buf, LIST_CAP - 1);
    raw[LIST_CAP - 1] = 0;
    buf[0] = 0;
    /* Portable tokenizer (wcstok's signature differs between msvcrt and
     * ucrt); every token is looked at, so the extras are counted too. */
    while (*p) {
        const wchar_t *tok;
        size_t len;
        int seen = 0;
        while (*p == L',' || *p == L' ' || *p == L';') *p++ = 0;
        if (!*p) break;
        tok = p;
        while (*p && *p != L',' && *p != L' ' && *p != L';') p++;
        if (*p) *p++ = 0;
        if (!probe_normalize_host(tok, host, CTL_HOST_CAP)) { invalid++; continue; }
        for (int j = 0; j < k; j++)
            if (!wcscmp(out[j], host)) seen = 1;
        if (seen) { dup++; continue; }
        len = wcslen(host);
        if (k >= max || used + len + 1 >= cap) { full++; continue; }
        memcpy(buf + used, host, (len + 1) * sizeof(wchar_t));
        out[k++] = buf + used;
        used += len + 1;                  /* entries stay separate strings */
    }
    if (invalid) log_line("config: %d %s entr%s dropped (not a valid site name)", invalid, list,
                          invalid == 1 ? "y" : "ies");
    if (full) log_line("config: %d %s entr%s dropped (no room: at most %d)", full, list, full == 1 ? "y" : "ies",
                       max);
    if (dup) log_line("config: %d duplicate %s entr%s dropped", dup, list, dup == 1 ? "y" : "ies");
    return k;
}

/* Reads Targets= and Sites= and splits them (ctl_split_targets). keep: the
 * window's rows keep their results (a site was added or removed; mark: the
 * row to show as opening), else they start unknown. */
static void targets_reload(int keep, const wchar_t *mark) {
    const wchar_t *s_raw[PROBE_MAX_HOSTS];
    int ns = 0, has_sites;
    ctl_split_t o;
    wcscpy(g_targets_buf, BUILTIN_TARGETS);
    GetPrivateProfileStringW(L"TurkishDPI", L"Targets", g_targets_buf, g_targets_buf, LIST_CAP, g_ini);
    g_nt_raw = load_hosts(g_targets_buf, LIST_CAP, g_t_raw, PROBE_MAX_HOSTS, "Targets");
    /* a missing key reads as the default \x01, an empty one as "" */
    GetPrivateProfileStringW(L"TurkishDPI", L"Sites", L"\x01", g_sites_buf, LIST_CAP, g_ini);
    has_sites = !(g_sites_buf[0] == 1 && g_sites_buf[1] == 0);
    if (has_sites) ns = load_hosts(g_sites_buf, LIST_CAP, s_raw, PROBE_MAX_HOSTS, "Sites");
    else g_sites_buf[0] = 0;
    ctl_split_targets(g_t_raw, g_nt_raw, s_raw, ns, has_sites, BUILTIN, NBUILTIN, MAX_REQUIRED, PROBE_MAX_HOSTS,
                      g_targets, g_sites, &o);
    g_ntargets = o.nreq;
    g_nsites = o.nuser;
    if (o.fallback) log_line("config: no built-in target left in Targets, the defaults are used");
    if (o.dropped_req) log_line("config: %d Targets entr%s dropped (at most %d)", o.dropped_req,
                                o.dropped_req == 1 ? "y" : "ies", MAX_REQUIRED);
    if (o.dropped_user) log_line("config: %d user site%s dropped (at most %d sites in all)", o.dropped_user,
                                 o.dropped_user == 1 ? "" : "s", PROBE_MAX_HOSTS);
    log_line("config: %d built-in target(s), %d user site(s)%s", g_ntargets, g_nsites,
             has_sites ? "" : " (no Sites key yet)");
    if (keep) targets_ui_keep(mark);
    else set_targets_ui(NULL, NULL);
}

void config_load(void) {
    g_saved[0] = ini_int(L"Auto", 1);
    g_auto = g_saved[0] != 0;
    g_saved[1] = g_preset = ini_int(L"Preset", 0);
    if (g_preset < 0 || g_preset >= PRESET_COUNT) g_preset = 0;
    g_saved[2] = g_dns = ini_int(L"Dns", 0);
    if (g_dns < 0 || g_dns >= DNS_SERVER_COUNT) g_dns = 0;
    g_saved[3] = ini_int(L"PaymentProtection", 1);
    g_payment_protect = g_saved[3] != 0;
    g_payment_shown = g_payment_protect;   /* before the UI and the controller exist */
    g_saved[4] = ini_int(L"DnsHybrid", 1);
    g_dns_hybrid = g_saved[4] != 0;
    g_saved[5] = g_watchdog_min = ini_int(L"WatchdogMinutes", 10);
    if (g_watchdog_min < 1) g_watchdog_min = 1;
    if (g_watchdog_min > 240) g_watchdog_min = 240;   /* minutes * 60000 must fit a DWORD */
    GetPrivateProfileStringW(L"TurkishDPI", L"Control", g_control_buf, g_control_buf,
                             sizeof(g_control_buf) / sizeof(wchar_t), g_ini);
    g_ncontrol = load_hosts(g_control_buf, sizeof(g_control_buf) / sizeof(wchar_t), g_control, PROBE_MAX_HOSTS,
                            "Control");
    if (g_ncontrol == 0) {   /* no control site = "offline" forever */
        wcscpy(g_control_buf, L"www.google.com,www.microsoft.com");
        g_ncontrol = load_hosts(g_control_buf, sizeof(g_control_buf) / sizeof(wchar_t), g_control, PROBE_MAX_HOSTS,
                                "Control");
    }
    /* a 2.0.2 ini has no AutoUpdate: on */
    g_saved[6] = ini_int(L"AutoUpdate", 1);
    g_auto_update = g_saved[6] != 0;
    g_saved[7] = ini_int(L"AutostartOffered", -1);
    if (g_saved[7] < 0) g_saved[7] = ini_has_network();   /* the key is missing (or negative) */
    g_autostart_offered = g_saved[7] != 0;
    g_ui.autostart_offered = g_autostart_offered;
    /* a key the ini does not have yet is written by the first save (as
     * before: the file shows every setting), then only when it changes */
    for (int i = 0; i < NSAVE; i++) {
        wchar_t v[4];
        GetPrivateProfileStringW(L"TurkishDPI", SAVE_KEYS[i], L"\x01", v, 4, g_ini);
        if (v[0] == 1 && v[1] == 0) g_saved[i] = INT_MIN;   /* never a real value */
    }
    g_ui.hybrid = g_dns_hybrid;
    targets_reload(0, NULL);
}

/* Writes the settings that differ from what the ini holds (as loaded or
 * last written) and the ones it does not have yet: nothing when nothing
 * changed. */
void config_save(void) {
    int now[NSAVE];
    unsigned mask;
    now[0] = g_auto;
    now[1] = g_preset;
    now[2] = g_dns;
    now[3] = g_payment_protect;
    now[4] = g_dns_hybrid;
    now[5] = g_watchdog_min;
    now[6] = g_auto_update;
    now[7] = g_autostart_offered;
    mask = ctl_changed_mask(g_saved, now, NSAVE);
    for (int i = 0; i < NSAVE; i++)
        if ((mask >> i) & 1u) {
            if (ini_set_int(SAVE_KEYS[i], now[i])) g_saved[i] = now[i];   /* a failed write is tried again */
        }
}

/* Lists are joined with ctl_join_hosts (0 when it would not fit: never
 * saved truncated); names compare with ctl_host_eq. */
static int host_in(const wchar_t *const *list, int n, const wchar_t *host) {
    return ctl_host_find(list, n, host) >= 0;
}

/* host: as probe_normalize_host gives it; the lists hold the same form.
 * Adds it to the user's sites (Sites=). 1 added or already watched (as a
 * built-in target or a site), 0 no room / not saved. */
int targets_add(const wchar_t *host) {
    wchar_t buf[LIST_CAP];
    if (host_in(g_targets, g_ntargets, host) || host_in(g_sites, g_nsites, host)) return 1;
    if (g_ntargets + g_nsites >= PROBE_MAX_HOSTS) return 0;
    if (!ctl_join_hosts(buf, LIST_CAP, g_sites, g_nsites, NULL, host)) return 0;
    if (!WritePrivateProfileStringW(L"TurkishDPI", L"Sites", buf, g_ini)) {
        log_line("config: the new site could not be saved (error %lu)", GetLastError());
        return 0;
    }
    targets_reload(1, host);
    if (!host_in(g_sites, g_nsites, host)) return 0;
    log_line("learned new user site (%d site(s) now)", g_nsites);
    return 1;
}

/*
 * Removes one of the user's sites (from Sites= and, when an older ini still
 * lists it there, from Targets=). host: the name the UI sent, normalised by
 * the caller (ctl_site_remove_kind: the exact name, case-insensitive; the
 * window's rows hold whole names, CTL_HOST_CAP). Only these two
 * keys are written, and only when the site is a user site. The window's rows
 * are refreshed (targets_reload keeps the other rows' results). removed (cap
 * characters, may be NULL): the full name of the removed site.
 * Returns TARGETS_RM_* (app_int.h). Built-in targets are never removed.
 */
int targets_remove(const wchar_t *host, wchar_t *removed, size_t cap) {
    wchar_t buf[LIST_CAP], name[CTL_HOST_CAP];
    int idx;
    if (removed && cap) removed[0] = 0;
    switch (ctl_site_remove_kind(host, g_targets, g_ntargets, g_sites, g_nsites, &idx)) {
    case CTL_RM_BUILTIN:
        log_line("config: a built-in target cannot be removed");
        return TARGETS_RM_BUILTIN;
    case CTL_RM_ABSENT:
        log_line("config: site to remove is not a watched site (nothing changed)");
        return TARGETS_RM_ABSENT;
    default:
        break;
    }
    /* the name as the list holds it (the request may differ in case); g_sites changes
     * with the reload below */
    wcsncpy(name, g_sites[idx], CTL_HOST_CAP - 1);
    name[CTL_HOST_CAP - 1] = 0;
    /* Targets= first: an entry left there would make it a user site again
     * (ctl_split_targets reads every other name in Targets= as one). The
     * other way round a failure leaves it a user site. */
    if (host_in(g_t_raw, g_nt_raw, name) &&
        (!ctl_join_hosts(buf, LIST_CAP, g_t_raw, g_nt_raw, name, NULL) ||
         !WritePrivateProfileStringW(L"TurkishDPI", L"Targets", buf, g_ini))) {
        log_line("config: the site could not be removed (Targets not saved)");
        return TARGETS_RM_FAILED;
    }
    if (!ctl_join_hosts(buf, LIST_CAP, g_sites, g_nsites, name, NULL) ||
        !WritePrivateProfileStringW(L"TurkishDPI", L"Sites", buf, g_ini))
        log_line("config: Sites could not be saved");
    targets_reload(1, NULL);
    if (host_in(g_sites, g_nsites, name) || host_in(g_targets, g_ntargets, name)) return TARGETS_RM_FAILED;
    log_line("removed a user site (%d site(s) now)", g_nsites);
    if (removed && cap) {
        wcsncpy(removed, name, cap - 1);
        removed[cap - 1] = 0;
    }
    return TARGETS_RM_DONE;
}

void config_autostart_offered(void) {
    if (g_autostart_offered) return;
    g_autostart_offered = 1;
    config_save();
    EnterCriticalSection(&g_lock);
    g_ui.autostart_offered = 1;
    LeaveCriticalSection(&g_lock);
    ui_refresh();
    log_line("autostart: first-run offer answered, not offered again");
}
