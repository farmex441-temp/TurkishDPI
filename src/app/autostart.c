/*
 * TurkishDPI - "start with Windows": a Task Scheduler logon task registered
 * from XML that runs the protected Program Files copy; schtasks via
 * run_hidden.
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
#include "app_int.h"
#include "system.h"

/* ---------- autostart via Task Scheduler (elevated, no UAC prompt) ---------- */
/* Runs "<System32>\\<exe> <args>" hidden; the program is always taken from
 * System32 (an elevated process must not pick up a planted copy). */
DWORD run_hidden(const wchar_t *exe, const wchar_t *args) {
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    wchar_t buf[2048], path[MAX_PATH];
    UINT n = GetSystemDirectoryW(path, MAX_PATH);
    DWORD code = 1;
    if (n == 0 || n + wcslen(exe) + 2 >= MAX_PATH) return 1;
    wcscat(path, L"\\");
    wcscat(path, exe);
    _snwprintf(buf, 2047, L"\"%ls\" %ls", path, args);
    buf[2047] = 0;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    /* bInheritHandles must stay FALSE here (and in every other CreateProcess
     * of the app): a child that inherits handles while the engine's pipe
     * ends are inheritable (engine_start, under engine_spawn_lock) would keep
     * the engine's stdout open - the reader then never ends and a stop waits
     * for its 2 s bound. A spawn that needs TRUE must hold engine_spawn_lock
     * or pass its own PROC_THREAD_ATTRIBUTE_HANDLE_LIST. */
    if (CreateProcessW(path, buf, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 15000);
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
    return code;
}

#ifndef PROC_THREAD_ATTRIBUTE_HANDLE_LIST
#define PROC_THREAD_ATTRIBUTE_HANDLE_LIST 0x00020002
#endif

/* Like run_hidden, with the program's stdout (and stderr) collected into
 * out[cap] (*got bytes). The only handle it inherits is the write end of its
 * own pipe (a handle list, made inheritable under engine_spawn_lock). At most
 * 15 s; returns the exit code, 1 on failure, STILL_ACTIVE on a timeout. */
static DWORD run_hidden_output(const wchar_t *exe, const wchar_t *args, char *out, DWORD cap, DWORD *got) {
    wchar_t buf[2048], path[MAX_PATH];
    UINT n = GetSystemDirectoryW(path, MAX_PATH);
    HANDLE rd = NULL, wr = NULL, list[1];
    STARTUPINFOEXW si;
    PROCESS_INFORMATION pi;
    LPPROC_THREAD_ATTRIBUTE_LIST attr = NULL;
    SIZE_T sz = 0;
    DWORD code = 1, t0;
    BOOL started = FALSE;
    *got = 0;
    if (n == 0 || n + wcslen(exe) + 2 >= MAX_PATH || !cap) return 1;
    wcscat(path, L"\\");
    wcscat(path, exe);
    _snwprintf(buf, 2047, L"\"%ls\" %ls", path, args);
    buf[2047] = 0;
    if (!CreatePipe(&rd, &wr, NULL, 64 * 1024)) return 1;
    InitializeProcThreadAttributeList(NULL, 1, 0, &sz);
    attr = sz ? (LPPROC_THREAD_ATTRIBUTE_LIST)HeapAlloc(GetProcessHeap(), 0, sz) : NULL;
    list[0] = wr;
    if (attr && InitializeProcThreadAttributeList(attr, 1, 0, &sz)) {
        if (UpdateProcThreadAttribute(attr, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, list, sizeof(list), NULL, NULL)) {
            ZeroMemory(&si, sizeof(si));
            si.StartupInfo.cb = sizeof(si);
            si.StartupInfo.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;
            si.StartupInfo.wShowWindow = SW_HIDE;
            si.StartupInfo.hStdOutput = wr;
            si.StartupInfo.hStdError = wr;
            si.lpAttributeList = attr;
            engine_spawn_lock();
            if (SetHandleInformation(wr, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT))
                started = CreateProcessW(path, buf, NULL, NULL, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT,
                                         NULL, NULL, &si.StartupInfo, &pi);
            CloseHandle(wr);   /* the child holds the only write end now */
            engine_spawn_unlock();
            wr = NULL;
        }
        DeleteProcThreadAttributeList(attr);
    }
    if (attr) HeapFree(GetProcessHeap(), 0, attr);
    if (wr) CloseHandle(wr);
    if (!started) { CloseHandle(rd); return 1; }
    /* read without ever blocking past the deadline */
    t0 = GetTickCount();
    for (;;) {
        DWORD avail = 0, r = 0, done = WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0;
        while (PeekNamedPipe(rd, NULL, 0, NULL, &avail, NULL) && avail && *got < cap - 1) {
            if (!ReadFile(rd, out + *got, min(avail, cap - 1 - *got), &r, NULL) || !r) break;
            *got += r;
        }
        if (done || GetTickCount() - t0 > 15000) break;
        Sleep(20);
    }
    out[*got] = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(rd);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return code;
}

/* What the existing logon task runs, compared with the protected exe. */
static int autostart_task_kind(const wchar_t *installed_exe) {
    static char xml[65536];   /* controller thread only */
    DWORD got = 0, code = run_hidden_output(L"schtasks.exe", L"/Query /TN \"TurkishDPI\" /XML", xml, sizeof(xml), &got);
    int kind = code == 0 ? sys_task_command_kind(xml, got, installed_exe) : AS_TASK_UNREADABLE;
    log_line("autostart: the logon task %s", kind == AS_TASK_PROTECTED ? "runs the Program Files copy"
                                             : kind == AS_TASK_ELSEWHERE ? "runs something else"
                                             : "could not be read");
    return kind;
}

/* Known from the controller thread (schtasks can take seconds): the UI only
 * reads the cached value. -1 = not known yet. */
static volatile LONG g_autostart_cache = -1;

/* 1 the task exists, 0 it does not, -1 not known yet: callers that mean
 * "exists" compare with == 1. */
int autostart_enabled(void) {
    return (int)g_autostart_cache;
}

void autostart_query(void) {
    LONG v = run_hidden(L"schtasks.exe", L"/Query /TN \"TurkishDPI\"") == 0;
    InterlockedExchange(&g_autostart_cache, v);
    EnterCriticalSection(&g_lock);
    g_ui.autostart = (int)v;
    LeaveCriticalSection(&g_lock);
    ui_refresh();
}

static void xml_escape(const wchar_t *in, wchar_t *out, size_t cap) {
    size_t o = 0;
    for (; *in && o + 7 < cap; in++) {
        const wchar_t *r = NULL;
        if (*in == L'&') r = L"&amp;";
        else if (*in == L'<') r = L"&lt;";
        else if (*in == L'>') r = L"&gt;";
        else if (*in == L'"') r = L"&quot;";
        if (r) { wcscpy(out + o, r); o += wcslen(r); }
        else out[o++] = *in;
    }
    out[o] = 0;
}

/*
 * Logon task defined in XML: schtasks' command-line form inherits the
 * defaults "only on AC power", "stop on battery" and "stop after 3 days",
 * which silently turn protection off on laptops.
 */
static int autostart_register(int on, int quiet) {
    int ok = 0, plan = AS_PLAN_NONE, created = 0;
    if (on) {
        wchar_t xml_path[MAX_PATH], exe[MAX_PATH * 2], args[MAX_PATH + 64];
        wchar_t xml[4096], installed[MAX_PATH];
        HANDLE f;
        DWORD w;
        /* The task runs elevated without a UAC prompt, so it must never point
         * at a folder ordinary programs can write to (see sys_install_copy). */
        /* existing: the verdict on the copy that was already there (e.g.
         * started from a folder without the driver file: that copy may
         * still be complete), from the same single check */
        int existing = 0, task = g_autostart_cache == 1 ? AS_TASK_UNREADABLE : AS_TASK_NONE;
        unsigned long long ver = 0;
        int copied = sys_install_copy(g_self_exe, g_exe, installed, MAX_PATH, &existing, &ver);
        if (!copied) log_line("autostart: could not install into Program Files (%lu)", GetLastError());
        /* only "cannot tell" needs to know what the task runs */
        if (!copied && existing < 0 && task != AS_TASK_NONE) task = autostart_task_kind(installed);
        plan = sys_autostart_plan(copied, existing, ver, task);
        if (plan == AS_PLAN_KEEP) {
            /* a file held open says nothing about the copy, and the task
             * already runs it */
            log_line("autostart: the Program Files copy could not be checked (a file is in use); "
                     "the logon task runs it: left unchanged");
            autostart_query();
            return 0;
        }
        if (!copied && existing < 0)
            log_line("autostart: the Program Files copy could not be checked (a file is in use); "
                     "the logon task does not provably run it (%d)", task);
        if (plan == AS_PLAN_REGISTER_EXISTING) {
            log_line("autostart: keeping the protected copy already in Program Files (version %u.%u.%u)",
                     (unsigned)(ver >> 48), (unsigned)(ver >> 32 & 0xFFFF), (unsigned)(ver >> 16 & 0xFFFF));
        } else if (plan != AS_PLAN_REGISTER) {
            /* Never keep a task that may still point at an unprotected copy
             * (e.g. one made by v1.1.0 in the extraction folder), or at a
             * protected one that is incomplete: no autostart is safer than an
             * elevated start from a writable folder. */
            if (plan == AS_PLAN_DELETE) {
                run_hidden(L"schtasks.exe", L"/Delete /F /TN \"TurkishDPI\"");
                log_line("autostart: existing logon task removed (could not be made safe)");
            }
            notify(L"Windows ile başlat kapatıldı",
                   L"TurkishDPI, Program Files\\TurkishDPI klasörüne kopyalanamadı. Güvenlik nedeniyle "
                   L"başlangıç görevi başka bir klasörden çalıştırılmaz. Ayarlar'dan tekrar açabilirsiniz.");
            autostart_query();
            return 0;
        }
        xml_escape(installed, exe, MAX_PATH * 2);
        {
            /* the account of the token's own SID (not USERDOMAIN/USERNAME
             * from the environment, which the user's programs can change) */
            wchar_t esc[600] = L"";
            HANDLE tok;
            /* a few tries: the lookup can fail for a moment (e.g. a domain
             * account while the network comes up at logon) */
            for (int tries = 0; tries < 3 && !esc[0]; tries++) {
                if (tries) Sleep(500);
                if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
                    BYTE tbuf[256];
                    DWORD tl = 0;
                    if (GetTokenInformation(tok, TokenUser, tbuf, sizeof(tbuf), &tl)) {
                        /* DOMAIN\user resolved from the token SID (Task Scheduler
                         * rejects a bare SID string in this XML form) */
                        wchar_t acct[256], dom[256], uq[520];
                        DWORD al = 256, dl = 256;
                        SID_NAME_USE use;
                        if (LookupAccountSidW(NULL, ((TOKEN_USER *)tbuf)->User.Sid, acct, &al, dom, &dl, &use)) {
                            _snwprintf(uq, 519, L"%ls\\%ls", dom, acct);
                            uq[519] = 0;
                            xml_escape(uq, esc, 600);
                        }
                    }
                    CloseHandle(tok);
                }
            }
            xml[0] = 0;
            /* no XML then: nothing was touched, the task stays as it is */
            if (!esc[0]) log_line("autostart: could not read the user account (%lu)", GetLastError());
            else _snwprintf(xml, 4095,
                L"<?xml version=\"1.0\" encoding=\"UTF-16\"?>\r\n"
                L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\r\n"
                L"  <RegistrationInfo><Description>TurkishDPI</Description></RegistrationInfo>\r\n"
                L"  <Triggers><LogonTrigger><Enabled>true</Enabled><UserId>%ls</UserId>"
                L"<Delay>PT10S</Delay></LogonTrigger></Triggers>\r\n"
                L"  <Principals><Principal id=\"Author\"><UserId>%ls</UserId>"
                L"<LogonType>InteractiveToken</LogonType><RunLevel>HighestAvailable</RunLevel>"
                L"</Principal></Principals>\r\n"
                L"  <Settings><MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>"
                L"<DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>"
                L"<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>"
                L"<AllowHardTerminate>true</AllowHardTerminate><StartWhenAvailable>true</StartWhenAvailable>"
                L"<RunOnlyIfNetworkAvailable>false</RunOnlyIfNetworkAvailable>"
                L"<IdleSettings><StopOnIdleEnd>false</StopOnIdleEnd><RestartOnIdle>false</RestartOnIdle></IdleSettings>"
                L"<AllowStartOnDemand>true</AllowStartOnDemand><Enabled>true</Enabled><Hidden>false</Hidden>"
                L"<RunOnlyIfIdle>false</RunOnlyIfIdle><WakeToRun>false</WakeToRun>"
                L"<ExecutionTimeLimit>PT0S</ExecutionTimeLimit><Priority>7</Priority></Settings>\r\n"
                L"  <Actions Context=\"Author\"><Exec><Command>%ls</Command><Arguments>--tray</Arguments>"
                L"</Exec></Actions>\r\n"
                L"</Task>\r\n", esc, esc, exe);
            xml[4095] = 0;
        }
        /* written to the admin-only data folder, removed right after use */
        swprintf(xml_path, MAX_PATH, L"%ls\\autostart.xml", g_dir);
        /* Written and closed before schtasks runs: schtasks opens the file
         * without FILE_SHARE_WRITE, so any handle of ours with write access
         * makes it fail with a sharing violation (exit code 1). Nobody else
         * can touch the file in between: g_dir is admin-only (protected DACL,
         * Administrators owner, verified by sys_secure_dir at start). */
        f = xml[0] ? CreateFileW(xml_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL)
                   : INVALID_HANDLE_VALUE;
        if (!xml[0]) {
            /* logged above */
        } else if (f == INVALID_HANDLE_VALUE) {
            log_line("autostart: could not write the task XML (%lu)", GetLastError());
        } else {
            static const WCHAR bom = 0xFEFF;
            DWORD code;
            BOOL wr = WriteFile(f, &bom, sizeof(bom), &w, NULL) &&
                      WriteFile(f, xml, (DWORD)(wcslen(xml) * sizeof(wchar_t)), &w, NULL);
            CloseHandle(f);
            if (wr) {
                _snwprintf(args, MAX_PATH + 63, L"/Create /F /TN \"TurkishDPI\" /XML \"%ls\"", xml_path);
                args[MAX_PATH + 63] = 0;
                created = 1;
                code = run_hidden(L"schtasks.exe", args);
                ok = code == 0;
                if (!ok) log_line("autostart: schtasks /Create exit code %lu", code);
            } else {
                log_line("autostart: could not write the task XML (%lu)", GetLastError());
            }
            DeleteFileW(xml_path);
        }
    } else {
        ok = run_hidden(L"schtasks.exe", L"/Delete /F /TN \"TurkishDPI\"") == 0;
    }
    if (!ok && on && !created) {
        /* failed before /Create (account lookup, XML file): the task, if
         * any, was not touched - it stays as it is */
        if (g_autostart_cache == 1) log_line("autostart: logon task left unchanged");
        if (!quiet) notify(L"TurkishDPI", L"Başlangıç görevi ayarlanamadı.");
        autostart_query();
        return 0;
    }
    if (!ok) {
        log_line("autostart: schtasks failed (on=%d)", on);
        if (on && g_autostart_cache == 1) {
            /* the old task (possibly pointing at a user-writable copy) must
             * not survive a failed re-registration */
            run_hidden(L"schtasks.exe", L"/Delete /F /TN \"TurkishDPI\"");
            log_line("autostart: existing logon task removed (re-registration failed)");
            notify(L"Windows ile başlat kapatıldı",
                   L"Başlangıç görevi güvenli kopyaya taşınamadı ve kaldırıldı. Ayarlar'dan tekrar açabilirsiniz.");
        } else if (!quiet) {
            /* a balloon, not a message box: this runs on the controller thread */
            notify(L"TurkishDPI", L"Başlangıç görevi ayarlanamadı.");
        }
    } else if (on) {
        log_line("autostart: logon task runs the Program Files copy");
        if (plan == AS_PLAN_REGISTER_EXISTING && !quiet)
            notify(L"TurkishDPI", L"Program Files\\TurkishDPI güncellenemedi; başlangıç görevi oradaki "
                                  L"mevcut kopyayı çalıştıracak.");
    }
    autostart_query();
    return ok;
}

void autostart_set(int on) {
    autostart_register(on, 0);
}

/* Started from somewhere else while the logon task exists (a newer zip, or a
 * task made by v1.1.0 that still points at the extraction folder): refresh
 * the protected copy and point the task at it. The user just approved this
 * exe through UAC, so it is trusted as much as running it is. */
void autostart_migrate(void) {
    /* An existing task may point anywhere (e.g. a v1.1.0 task at the
     * extraction folder): re-register it every start. Cheap when nothing
     * changed - files with identical contents are not copied again. */
    if (g_autostart_cache != 1) return;
    log_line("autostart: re-registering the logon task for the protected copy");
    autostart_register(1, 1);
}
