/* MSVC: /Isrc/app tests/handover_test.c src/app/handover.c */
/*
 * TurkishDPI: the hand-over to a freshly installed version
 * (src/app/handover.c) with stand-in child processes - this test exe starts
 * itself as the "new version" (no window, no elevation, nothing else):
 *   - the child confirms -> the parent sees it (the old version would exit);
 *   - the child never confirms -> no answer within the bound; it is ended;
 *   - the child exits early -> seen as "exited", not as a confirmation;
 *   - the child runs another file than the one locked -> never resumed;
 *   - only the ready event is inherited (an inheritable decoy is not), and the
 *     child drops its inherit flag at once;
 *   - the child's validation of the value: an Event of its own table only
 *     (0, misaligned, too large, closed, a mutex, a file: refused);
 *   - argument parsing (--tray, --start-paused, --updated-from, --ready-event).
 */
#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0601
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "handover.h"

static int fails, checks;
#define CHECK(c, what) do { checks++; if (!(c)) { fails++; printf("FAIL: %s\n", what); } } while (0)

/* ---------- the child ---------- */
static int child(int argc, char **argv) {
    handover_args_t a;
    const char *mode = argv[2];
    unsigned long long decoy = 0;
    HANDLE ready;
    DWORD flags = 0;
    handover_parse(argc, argv, &a);
    for (int i = 1; i + 1 < argc; i++)
        if (!strcmp(argv[i], "--decoy")) decoy = strtoull(argv[i + 1], NULL, 16);
    if (!strcmp(mode, "exit")) return 7;
    if (!a.updated || strcmp(a.from, "2.0.2") || !a.has_ready) return 20;
    ready = handover_adopt(a.ready);
    if (!ready) return 21;
    if (!GetHandleInformation(ready, &flags) || (flags & HANDLE_FLAG_INHERIT)) return 22;
    if (!strcmp(mode, "never")) { Sleep(60000); return 0; }
    if (!strcmp(mode, "decoy") && decoy && handover_adopt(decoy)) return 23;   /* the decoy came along */
    if (!strcmp(mode, "paused") && (!a.start_paused || !a.tray)) return 24;
    if (!strcmp(mode, "mutex")) {
        HANDLE m;
        if (!a.has_mutex || !(m = handover_adopt_mutex(a.mutex))) return 25;
        if (!GetHandleInformation(m, &flags) || (flags & HANDLE_FLAG_INHERIT)) return 26;
        if (handover_adopt(a.mutex)) return 27;          /* not an event */
    }
    handover_signal(ready);
    Sleep(100);
    return 0;
}

/* ---------- the parent ---------- */
static DWORD exit_code(handover_t *h) {
    DWORD c = 999;
    WaitForSingleObject(h->process, 10000);
    GetExitCodeProcess(h->process, &c);
    return c;
}

int main(int argc, char **argv) {
    wchar_t me[MAX_PATH];
    HANDLE lock, other;
    handover_t h;
    char msg[128];

    if (argc >= 3 && !strcmp(argv[1], "--child")) return child(argc, argv);
    GetModuleFileNameW(NULL, me, MAX_PATH);
    lock = CreateFileW(me, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(lock != INVALID_HANDLE_VALUE, "lock own exe");

    /* --- arguments --- */
    {
        handover_args_t a;
        char *v1[] = { "x", "--tray", "--updated-from", "2.0.2", "--ready-event", "0x1A4", "--start-paused",
                       "--instance-mutex", "0x2C8" };
        char *v2[] = { "x", "--updated-from", "2.0.2;x", "--ready-event", "0x1A5" };
        char *v3[] = { "x", "--ready-event", "1A4", "--updated-from" };
        char *v4[] = { "x", "--ready-event", "0x123456780" };
        char *v5[] = { "x", "--ready-event", "0x0", "--updated-from", "1234567890123456" };
        char *v6[] = { "x" };
        handover_parse(9, v1, &a);
        CHECK(a.tray && a.start_paused && a.updated && !strcmp(a.from, "2.0.2") && a.has_ready && a.ready == 0x1A4 &&
              a.has_mutex && a.mutex == 0x2C8, "all options");
        handover_parse(5, v2, &a);
        CHECK(!a.updated && !a.has_ready, "bad version text and misaligned value dropped");
        handover_parse(4, v3, &a);
        CHECK(!a.has_ready && !a.updated, "no 0x prefix; option without a value");
        handover_parse(3, v4, &a);
        CHECK(!a.has_ready, "more than 8 hex digits");
        handover_parse(5, v5, &a);
        CHECK(!a.has_ready && !a.updated, "zero value; over-long version");
        handover_parse(1, v6, &a);
        CHECK(!a.tray && !a.start_paused && !a.updated && !a.has_ready && !a.start_paused_for,
              "an old updater's start: nothing");
    }

    /* --- a timed pause handed over (3.0.0): --start-paused-for N --- */
    {
        handover_args_t a;
        char *t1[] = { "x", "--tray", "--start-paused", "--start-paused-for", "37", "--updated-from", "3.0.0" };
        char *t2[] = { "x", "--start-paused", "--start-paused-for", "0" };
        char *t3[] = { "x", "--start-paused", "--start-paused-for", "1441" };
        char *t4[] = { "x", "--start-paused-for", "--tray" };
        char *t5[] = { "x", "--start-paused-for" };
        char *t6[] = { "x", "--start-paused-for", "1440" };
        char *t7[] = { "x", "--start-paused-for", "+5", "--tray" };
        CHECK(handover_parse_minutes("1") == 1 && handover_parse_minutes("60") == 60 &&
              handover_parse_minutes("1440") == 1440 && handover_parse_minutes("0060") == 60, "minutes: valid");
        CHECK(!handover_parse_minutes("0") && !handover_parse_minutes("1441") && !handover_parse_minutes("9999") &&
              !handover_parse_minutes("01440x") && !handover_parse_minutes("10000") && !handover_parse_minutes("") &&
              !handover_parse_minutes(NULL) && !handover_parse_minutes("-5") && !handover_parse_minutes("+5") &&
              !handover_parse_minutes(" 5") && !handover_parse_minutes("5 ") && !handover_parse_minutes("6O") &&
              !handover_parse_minutes("99999999999999999999"), "minutes: malformed or out of range");
        handover_parse(7, t1, &a);
        CHECK(a.tray && a.start_paused && a.start_paused_for == 37 && a.updated, "timed pause handed over");
        handover_parse(4, t2, &a);
        CHECK(a.start_paused && a.start_paused_for == 0, "0: plain pause");
        handover_parse(4, t3, &a);
        CHECK(a.start_paused && a.start_paused_for == 0, "1441: plain pause");
        handover_parse(3, t4, &a);
        CHECK(a.start_paused && a.start_paused_for == 0 && a.tray, "missing N: plain pause, --tray kept");
        handover_parse(2, t5, &a);
        CHECK(a.start_paused && a.start_paused_for == 0, "missing N at the end: plain pause");
        handover_parse(3, t6, &a);
        CHECK(a.start_paused && a.start_paused_for == 1440, "the longest");
        handover_parse(4, t7, &a);
        CHECK(a.start_paused && a.start_paused_for == 0 && a.tray, "signed N: plain pause");
    }

    /* --- validation of the value --- */
    {
        HANDLE ev = CreateEventW(NULL, TRUE, FALSE, NULL), mx = CreateMutexW(NULL, FALSE, NULL), got;
        HANDLE f = CreateFileW(me, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        HANDLE closed = CreateEventW(NULL, TRUE, FALSE, NULL);
        unsigned long long cv = (unsigned long long)(ULONG_PTR)closed;
        CloseHandle(closed);
        CHECK(!handover_adopt((unsigned long long)(ULONG_PTR)ev), "a non-inherited event is refused (our own, the loader's)");
        SetHandleInformation(ev, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
        CHECK(!handover_adopt_mutex((unsigned long long)(ULONG_PTR)ev), "an event is not a mutex");
        got = handover_adopt((unsigned long long)(ULONG_PTR)ev);
        CHECK(got == ev, "an event is taken");
        {
            DWORD fl = 0;
            CHECK(GetHandleInformation(ev, &fl) && !(fl & HANDLE_FLAG_INHERIT), "and no longer inheritable");
        }
        CHECK(!handover_adopt((unsigned long long)(ULONG_PTR)mx), "a mutex is refused");
        CHECK(!handover_adopt_mutex((unsigned long long)(ULONG_PTR)mx), "a non-inherited mutex is refused");
        SetHandleInformation(mx, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
        CHECK(handover_adopt((unsigned long long)(ULONG_PTR)mx) == NULL, "an inherited mutex is still not an event");
        CHECK(handover_adopt_mutex((unsigned long long)(ULONG_PTR)mx) == mx, "an inherited mutex is adopted");
        {
            DWORD fl = 1;
            CHECK(GetHandleInformation(mx, &fl) && !(fl & HANDLE_FLAG_INHERIT), "and no longer inheritable");
        }
        SetHandleInformation(f, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
        CHECK(!handover_adopt((unsigned long long)(ULONG_PTR)f) && !handover_adopt_mutex((unsigned long long)(ULONG_PTR)f),
              "an inherited file is refused");
        CHECK(!handover_adopt((unsigned long long)(ULONG_PTR)f), "a file is refused");
        CHECK(!handover_adopt(0) && !handover_adopt(3) && !handover_adopt(0x100000000ull), "0 / misaligned / large");
        CHECK(!handover_adopt(cv), "a closed handle value is refused");
        handover_signal(got);
        CloseHandle(mx);
        CloseHandle(f);
    }

    /* --- confirms --- */
    CHECK(handover_start(me, L"--child confirm", "2.0.2", lock, NULL, &h) == 1, "started (image = the locked file)");
    if (h.process) {
        int r = handover_wait(&h, 15000);
        CHECK(r == 1, "confirmed");
        CHECK(exit_code(&h) == 0, "child saw a valid, non-inheritable event");
        handover_close(&h);
    }

    /* --- never confirms --- */
    CHECK(handover_start(me, L"--child never", "2.0.2", lock, NULL, &h) == 1, "started");
    if (h.process) {
        DWORD t0 = GetTickCount();
        int r = handover_wait(&h, 1500);
        CHECK(r == -1 && GetTickCount() - t0 >= 1400, "no answer within the bound");
        CHECK(handover_kill(&h) == 1, "ended");
        CHECK(WaitForSingleObject(h.process, 0) == WAIT_OBJECT_0, "really gone");
        handover_close(&h);
    }

    /* --- exits early --- */
    CHECK(handover_start(me, L"--child exit", "2.0.2", lock, NULL, &h) == 1, "started");
    if (h.process) {
        CHECK(handover_wait(&h, 15000) == 0, "exited: not a confirmation");
        CHECK(exit_code(&h) == 7, "its own exit code");
        handover_close(&h);
    }

    /* --- paused and quiet are passed on --- */
    CHECK(handover_start(me, L"--child paused --tray --start-paused", "2.0.2", lock, NULL, &h) == 1, "started");
    if (h.process) {
        CHECK(handover_wait(&h, 15000) == 1 && exit_code(&h) == 0, "--tray --start-paused arrive");
        handover_close(&h);
    }

    /* --- the single-instance mutex goes along (and the name never disappears) --- */
    {
        HANDLE m = CreateMutexW(NULL, FALSE, NULL);
        DWORD fl = 1;
        CHECK(handover_start(me, L"--child mutex", "2.0.2", lock, m, &h) == 1, "started with the mutex");
        CHECK(GetHandleInformation(m, &fl) && !(fl & HANDLE_FLAG_INHERIT), "our mutex handle is not inheritable again");
        if (h.process) {
            DWORD c;
            CHECK(handover_wait(&h, 15000) == 1, "confirmed");
            c = exit_code(&h);
            snprintf(msg, sizeof(msg), "the child adopted an inherited, non-inheritable Mutant (exit %lu)", (unsigned long)c);
            CHECK(c == 0, msg);
            handover_close(&h);
        }
        CloseHandle(m);
    }

    /* --- only the ready event is inherited --- */
    {
        SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
        HANDLE decoy = CreateEventW(&sa, TRUE, FALSE, NULL);
        wchar_t args[64];
        _snwprintf(args, 63, L"--child decoy --decoy %lX", (unsigned long)(ULONG_PTR)decoy);
        args[63] = 0;
        CHECK(handover_start(me, args, "2.0.2", lock, NULL, &h) == 1, "started");
        if (h.process) {
            DWORD c;
            CHECK(handover_wait(&h, 15000) == 1, "confirmed");
            c = exit_code(&h);
            snprintf(msg, sizeof(msg), "the inheritable decoy did not come along (child exit %lu)", (unsigned long)c);
            CHECK(c == 0, msg);
            handover_close(&h);
        }
        CloseHandle(decoy);
    }

    /* --- another file than the locked one: never resumed --- */
    {
        wchar_t tmp[MAX_PATH];
        GetTempPathW(MAX_PATH, tmp);
        wcscat(tmp, L"handover_test_other.bin");
        other = CreateFileW(tmp, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
        CHECK(other != INVALID_HANDLE_VALUE, "other file");
        CHECK(handover_start(me, L"--child confirm", "2.0.2", other, NULL, &h) == 0 && !h.process && !h.ready,
              "image differs: refused, nothing left running");
        CloseHandle(other);
    }

    /* --- a version text that could carry more arguments --- */
    CHECK(handover_start(me, L"--child confirm", "2.0.2 --tray", lock, NULL, &h) == 0, "odd version text refused");
    CHECK(handover_start(me, L"--child confirm", "1234567890123456", lock, NULL, &h) == 0, "over-long version refused");

    CloseHandle(lock);
    printf("handover_test: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
