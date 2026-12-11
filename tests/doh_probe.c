/*
 * doh_probe - manual check of M1's encrypted-DNS requests (no admin needed,
 * writes nothing, installs nothing). docs/design/D1-SIFRELI-DNS.md 4.7.
 *
 * It runs the same requests as the app's M1 through the same functions
 * (src/app/dohreq.c, src/app/dohm.c), one request at a time, and prints for
 * each operator: TLS set-up time, whether WinHTTP accepted the chain, whether
 * the certificate was readable in SENDING_REQUEST, whether the DoH name
 * matched, and the result. Then the loopback fake: plain HTTP on 127.0.0.1,
 * once without the name check (the server receives the request) and once
 * with it (there is no certificate, the callback closes the request: the
 * server must receive 0 bytes). This is what a friend on Windows 7 / 8.1 runs.
 *
 *   doh_probe            the two real endpoints, then the fake
 *   doh_probe --fake     the loopback fake only (no traffic leaves the machine)
 *   doh_probe --wrong    also: each real endpoint with the OTHER operator's
 *                        name, which must end as "name" (aborted)
 *
 * Contacts only 1.1.1.1 and 8.8.8.8 (port 443) for "discord.com", as M1 does.
 * Build (manual tool, not in .github/scripts/build-tests.sh):
 *   x86_64-w64-mingw32-gcc -O2 -Isrc/app -Isrc/engine tests/doh_probe.c src/app/dohreq.c src/app/dohm.c \
 *       src/app/probe.c src/app/dnswire.c src/app/sysdll.c src/app/diag.c src/app/netkind.c \
 *       -lws2_32 -ladvapi32 -o doh_probe.exe
 */
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "probe.h"
#include "sysdll.h"
#include "dohreq.h"

static const char *tri(int v) {
    return v < 0 ? "n/a" : v ? "yes" : "no";
}

static void print_windows(void) {
    typedef LONG (WINAPI *rtl_version_fn)(OSVERSIONINFOW *);
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    rtl_version_fn ver = nt ? (rtl_version_fn)(void *)GetProcAddress(nt, "RtlGetVersion") : NULL;
    OSVERSIONINFOW v;
    ZeroMemory(&v, sizeof(v));
    v.dwOSVersionInfoSize = sizeof(v);
    if (ver && ver(&v) == 0)
        printf("windows: %lu.%lu.%lu\n", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber);
    else
        printf("windows: unknown\n");
#ifdef _WIN64
    printf("build: x64\n");
#else
    printf("build: x86\n");
#endif
}

static void print_result(const char *label, const dohreq_result_t *r) {
    /* "chain accepted": the handshake got to SENDING_REQUEST, which WinHTTP
     * reaches only after it accepted the chain and the dates */
    int chain = r->reached_send ? 1 : (r->why == DOHM_TRUST || r->why == DOHM_DATE) ? 0 : -1;
    printf("%s\n", label);
    printf("  TLS set-up ms:                 %d\n", r->tls_ms);
    printf("  chain accepted by WinHTTP:     %s", tri(chain));
    if (r->secflags) printf(" (flags 0x%lx)", r->secflags);
    printf("\n");
    printf("  certificate readable in SENDING_REQUEST: %s\n", tri(r->cert_read));
    printf("  DoH name matched:              %s\n", tri(r->name_ok));
    printf("  request closed in the callback: %s\n", r->aborted ? "yes" : "no");
    printf("  HTTP status:                   %lu, Content-Type dns-message: %s, body %d bytes\n", r->status,
           r->status ? (r->ctype_ok ? "yes" : "no") : "n/a", r->body_len);
    printf("  result:                        %s (WinHTTP error %lu, %d ms)\n", dohm_why_code(r->why), r->err,
           r->total_ms);
}

/* ---- the loopback fake: counts every byte it receives ---- */

typedef struct {
    SOCKET ls;
    unsigned short port;
    volatile LONG stop, accepted, bytes;
} fake_t;

static DWORD WINAPI fake_server(LPVOID p) {
    fake_t *f = (fake_t *)p;
    while (!f->stop) {
        fd_set r;
        struct timeval tv = { 0, 20000 };
        SOCKET c;
        char buf[2048];
        FD_ZERO(&r);
        FD_SET(f->ls, &r);
        if (select(0, &r, NULL, NULL, &tv) != 1) continue;
        c = accept(f->ls, NULL, NULL);
        if (c == INVALID_SOCKET) continue;
        InterlockedIncrement(&f->accepted);
        /* read for up to 1 s or until the client closes; then answer 404
         * (the content does not matter: only the byte count is reported) */
        for (int k = 0; k < 50; k++) {
            fd_set rr;
            struct timeval t2 = { 0, 20000 };
            int n;
            FD_ZERO(&rr);
            FD_SET(c, &rr);
            if (select(0, &rr, NULL, NULL, &t2) != 1) continue;
            n = recv(c, buf, (int)sizeof(buf), 0);
            if (n <= 0) break;
            InterlockedExchangeAdd(&f->bytes, n);
            if (strstr(buf, "\r\n\r\n")) {   /* headers there; the 33-byte body follows in the same or next read */
                Sleep(50);
                FD_ZERO(&rr);
                FD_SET(c, &rr);
                t2.tv_sec = 0;
                t2.tv_usec = 0;
                if (select(0, &rr, NULL, NULL, &t2) == 1 && (n = recv(c, buf, (int)sizeof(buf) - 1, 0)) > 0)
                    InterlockedExchangeAdd(&f->bytes, n);
                break;
            }
        }
        {
            static const char resp[] = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            send(c, resp, (int)sizeof(resp) - 1, 0);
        }
        shutdown(c, SD_SEND);
        Sleep(20);
        closesocket(c);
    }
    return 0;
}

static int fake_run(const char *cert_name, LONG *accepted, LONG *bytes, dohreq_result_t *r) {
    fake_t f;
    struct sockaddr_in a;
    int l = (int)sizeof(a);
    HANDLE th;
    dohreq_ep_t ep;
    memset(&f, 0, sizeof(f));
    f.ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (f.ls == INVALID_SOCKET) return 0;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(f.ls, (struct sockaddr *)&a, sizeof(a)) != 0 || listen(f.ls, 4) != 0 ||
        getsockname(f.ls, (struct sockaddr *)&a, &l) != 0) {
        closesocket(f.ls);
        return 0;
    }
    f.port = ntohs(a.sin_port);
    th = CreateThread(NULL, 0, fake_server, &f, 0, NULL);
    if (!th) { closesocket(f.ls); return 0; }
    ep.host = L"127.0.0.1";
    ep.port = f.port;
    ep.secure = 0;
    ep.cert_name = cert_name;
    dohreq_post(&ep, 3000, r);
    Sleep(1200);                               /* the server's read window */
    InterlockedExchange(&f.stop, 1);
    WaitForSingleObject(th, 5000);
    CloseHandle(th);
    closesocket(f.ls);
    *accepted = f.accepted;
    *bytes = f.bytes;
    return 1;
}

static int fake_mode(void) {
    LONG acc = 0, bytes = 0;
    dohreq_result_t r;
    int ok = 1;
    printf("\n== loopback fake (plain HTTP on 127.0.0.1, nothing leaves the machine)\n");
    if (!fake_run(NULL, &acc, &bytes, &r)) { printf("fake: could not start the server\n"); return 0; }
    printf("without the name check: %ld connection(s), %ld bytes received by the server, result %s\n", acc, bytes,
           dohm_why_code(r.why));
    if (bytes <= 0) { printf("  UNEXPECTED: the control request did not arrive\n"); ok = 0; }
    if (!fake_run("dns.google", &acc, &bytes, &r)) { printf("fake: could not start the server\n"); return 0; }
    printf("with the name check (no certificate -> closed in SENDING_REQUEST): %ld connection(s), "
           "%ld bytes received by the server, reached SENDING_REQUEST %s, closed %s, result %s\n",
           acc, bytes, r.reached_send ? "yes" : "no", r.aborted ? "yes" : "no", dohm_why_code(r.why));
    if (bytes != 0 || !r.aborted) { printf("  FAIL: the abort did not stop the send on this system\n"); ok = 0; }
    else printf("  OK: closing the handle in the callback prevented the send\n");
    return ok;
}

int main(int argc, char **argv) {
    WSADATA w;
    int only_fake = 0, wrong = 0, ok;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--fake")) only_fake = 1;
        else if (!strcmp(argv[i], "--wrong")) wrong = 1;
        else { printf("usage: doh_probe [--fake] [--wrong]\n"); return 2; }
    }
    print_windows();
    if (!sysdll_init()) { printf("winhttp.dll / iphlpapi.dll could not be loaded from System32\n"); return 1; }
    WSAStartup(MAKEWORD(2, 2), &w);
    probe_cancel_reset();
    if (!only_fake) {
        static const char *const label[2] = { "== Cloudflare https://1.1.1.1/dns-query (name cloudflare-dns.com)",
                                              "== Google https://8.8.8.8/dns-query (name dns.google)" };
        for (int i = 0; i < 2; i++) {
            dohreq_result_t r;
            dohreq_post(&DOHREQ_EP[i], DOHM_DEADLINE_MS, &r);
            print_result(label[i], &r);
        }
        if (wrong) {
            for (int i = 0; i < 2; i++) {
                dohreq_ep_t ep = DOHREQ_EP[i];
                dohreq_result_t r;
                ep.cert_name = DOHREQ_EP[1 - i].cert_name;
                dohreq_post(&ep, DOHM_DEADLINE_MS, &r);
                print_result(i ? "== Google with the wrong expected name (must be: name)"
                               : "== Cloudflare with the wrong expected name (must be: name)", &r);
            }
        }
        {   /* the way the app runs them: both at once, one deadline */
            dohreq_result_t r[2];
            DWORD t0 = GetTickCount();
            int rc = dohreq_measure(DOHREQ_EP, 2, DOHM_DEADLINE_MS, r);
            printf("== both in parallel (as M1): cf=%s gg=%s doh_ok=%d, %lu ms%s\n", dohm_why_code(r[0].why),
                   dohm_why_code(r[1].why), dohm_fold(r[0].why, r[1].why), GetTickCount() - t0,
                   rc ? " (cancelled)" : "");
        }
    }
    ok = fake_mode();
    WSACleanup();
    return ok ? 0 : 1;
}
