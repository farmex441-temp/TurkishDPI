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
#include "app_int.h"
#include "presets.h"

static wchar_t g_targets_buf[512] = L"discord.com,www.roblox.com,www.wattpad.com";
static wchar_t g_control_buf[256] = L"www.google.com,www.microsoft.com";
const wchar_t *g_targets[PROBE_MAX_HOSTS], *g_control[PROBE_MAX_HOSTS];
int g_ntargets, g_ncontrol;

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

static void ini_set_int(const wchar_t *key, int v) {
    wchar_t b[16];
    swprintf(b, 16, L"%d", v);
    WritePrivateProfileStringW(L"TurkishDPI", key, b, g_ini);
}

static int split_hosts(wchar_t *buf, const wchar_t **out) {
    /* Portable tokenizer: wcstok's signature differs between msvcrt and ucrt. */
    int n = 0;
    wchar_t *p = buf;
    while (*p && n < PROBE_MAX_HOSTS) {
        while (*p == L',' || *p == L' ' || *p == L';') *p++ = 0;
        if (!*p) break;
        out[n++] = p;
        while (*p && *p != L',' && *p != L' ' && *p != L';') p++;
    }
    return n;
}

/*
 * The list in buf (as read from the ini) with every entry in the form the
 * probes use (probe_normalize_host: lower case, punycode, no scheme/path),
 * invalid entries and duplicates (in any spelling) dropped with a log line.
 * Rewritten in place; the ini itself is not touched (targets_add writes the
 * normalised list when it adds a site). Returns the count; out[] points
 * into buf.
 */
static int load_hosts(wchar_t *buf, size_t cap, const wchar_t **out, const char *list) {
    wchar_t raw[512], host[128];
    const wchar_t *tok[PROBE_MAX_HOSTS * 2];
    size_t used = 0;
    int n, k = 0, dropped = 0, dup = 0;
    wcsncpy(raw, buf, 511);
    raw[511] = 0;
    {   /* tokens of the raw copy (more than fit, so the extras are seen) */
        wchar_t *p = raw;
        n = 0;
        while (*p && n < PROBE_MAX_HOSTS * 2) {
            while (*p == L',' || *p == L' ' || *p == L';') *p++ = 0;
            if (!*p) break;
            tok[n++] = p;
            while (*p && *p != L',' && *p != L' ' && *p != L';') p++;
        }
    }
    buf[0] = 0;
    for (int i = 0; i < n && k < PROBE_MAX_HOSTS; i++) {
        size_t len;
        int seen = 0;
        if (!probe_normalize_host(tok[i], host, 128)) { dropped++; continue; }
        for (int j = 0; j < k; j++)
            if (!wcscmp(out[j], host)) seen = 1;
        if (seen) { dup++; continue; }
        len = wcslen(host);
        if (used + len + 1 >= cap) { dropped++; continue; }
        memcpy(buf + used, host, (len + 1) * sizeof(wchar_t));
        out[k++] = buf + used;
        used += len + 1;                  /* entries stay separate strings */
    }
    if (dropped) log_line("config: %d %s entr%s dropped (not a valid site name, or no room)", dropped, list,
                          dropped == 1 ? "y" : "ies");
    if (dup) log_line("config: %d duplicate %s entr%s dropped", dup, list, dup == 1 ? "y" : "ies");
    return k;
}

static void targets_reload(void) {
    GetPrivateProfileStringW(L"TurkishDPI", L"Targets", g_targets_buf, g_targets_buf,
                             sizeof(g_targets_buf) / sizeof(wchar_t), g_ini);
    g_ntargets = load_hosts(g_targets_buf, sizeof(g_targets_buf) / sizeof(wchar_t), g_targets, "Targets");
    if (g_ntargets == 0) {   /* an empty list would make every preset "work" */
        wcscpy(g_targets_buf, L"discord.com,www.roblox.com,www.wattpad.com");
        g_ntargets = split_hosts(g_targets_buf, g_targets);
    }
    set_targets_ui(NULL, NULL);
}

void config_load(void) {
    g_auto = ini_int(L"Auto", 1) != 0;
    g_preset = ini_int(L"Preset", 0);
    if (g_preset < 0 || g_preset >= PRESET_COUNT) g_preset = 0;
    g_dns = ini_int(L"Dns", 0);
    if (g_dns < 0 || g_dns >= DNS_SERVER_COUNT) g_dns = 0;
    g_payment_protect = ini_int(L"PaymentProtection", 1) != 0;
    g_payment_shown = g_payment_protect;   /* before the UI and the controller exist */
    g_dns_hybrid = ini_int(L"DnsHybrid", 1) != 0;
    g_watchdog_min = ini_int(L"WatchdogMinutes", 10);
    if (g_watchdog_min < 1) g_watchdog_min = 1;
    if (g_watchdog_min > 240) g_watchdog_min = 240;   /* minutes * 60000 must fit a DWORD */
    GetPrivateProfileStringW(L"TurkishDPI", L"Control", g_control_buf, g_control_buf,
                             sizeof(g_control_buf) / sizeof(wchar_t), g_ini);
    g_ncontrol = load_hosts(g_control_buf, sizeof(g_control_buf) / sizeof(wchar_t), g_control, "Control");
    if (g_ncontrol == 0) {   /* no control site = "offline" forever */
        wcscpy(g_control_buf, L"www.google.com,www.microsoft.com");
        g_ncontrol = split_hosts(g_control_buf, g_control);
    }
    /* a 2.0.2 ini has no AutoUpdate: on */
    g_auto_update = ini_int(L"AutoUpdate", 1) != 0;
    g_ui.hybrid = g_dns_hybrid;
    targets_reload();
}

void config_save(void) {
    ini_set_int(L"Auto", g_auto);
    ini_set_int(L"Preset", g_preset);
    ini_set_int(L"Dns", g_dns);
    ini_set_int(L"PaymentProtection", g_payment_protect);
    ini_set_int(L"DnsHybrid", g_dns_hybrid);
    ini_set_int(L"WatchdogMinutes", g_watchdog_min);
    ini_set_int(L"AutoUpdate", g_auto_update);
}

/* host: as probe_normalize_host gives it; the list holds the same form. */
int targets_add(const wchar_t *host) {
    wchar_t buf[512];
    for (int i = 0; i < g_ntargets; i++)
        if (!wcscmp(g_targets[i], host)) return 1;
    if (g_ntargets >= PROBE_MAX_HOSTS) return 0;
    buf[0] = 0;
    {
        size_t used = 0, need;
        for (int i = 0; i < g_ntargets; i++) {
            need = wcslen(g_targets[i]) + 1;
            if (used + need >= 512) return 0;
            memcpy(buf + used, g_targets[i], (need - 1) * sizeof(wchar_t));
            buf[used + need - 1] = L',';
            used += need;
        }
        need = wcslen(host);
        if (used + need >= 512) return 0;   /* would not fit: do not save it truncated */
        memcpy(buf + used, host, need * sizeof(wchar_t));
        buf[used + need] = 0;
    }
    WritePrivateProfileStringW(L"TurkishDPI", L"Targets", buf, g_ini);
    wcscpy(g_targets_buf, buf);
    g_ntargets = split_hosts(g_targets_buf, g_targets);
    log_line("learned new target site");
    set_targets_ui(NULL, NULL);
    return 1;
}
