/*
 * TurkishDPI - handing over from the running (old) process to a freshly
 * installed version, with confirmation (tests/handover_test.c).
 *
 * The old process starts the new exe suspended, checks that the process runs
 * exactly the file it installed and still holds locked (volume + file ID),
 * resumes it and waits. The new process gets ONE inherited handle - an
 * unnamed event, passed by value on its command line
 * ("--updated-from X.Y.Z --ready-event 0x1A4", explicit handle list, no named
 * objects) - and sets it once its controller runs and its window exists. If
 * it exits or stays silent past the bound, the old process ends it and rolls
 * back (update.c).
 *
 * The child never trusts the value blindly: it must be a handle in its own
 * table to an Event object; anything else is left alone. Its inherit flag is
 * cleared at once, so it is never passed on (to the engine).
 *
 * Copyright 2026 TurkishDPI contributors. Apache License 2.0.
 */
#ifndef TURKISHDPI_HANDOVER_H
#define TURKISHDPI_HANDOVER_H
#include <windows.h>

/* How long the old process waits for the new one's confirmation: generous,
 * the likeliest moment for a slow start is logon (an antivirus scanning a
 * new, unsigned exe; a cloud lookup; a loaded disk). */
#define HANDOVER_WAIT_MS 90000

typedef struct {
    HANDLE process;      /* the new process (NULL: none) */
    HANDLE ready;        /* the event it sets            */
    DWORD pid;
} handover_t;

/*
 * Starts exe with: "<exe>"[ args] --updated-from <from> --ready-event 0x<H>.
 * args: extra arguments ("--tray", "--start-paused", "--start-paused-for N"),
 * or NULL. mutex: the
 * single-instance mutex, inherited too ("--instance-mutex 0x<H>"; NULL:
 * none): the name never disappears during the hand-over - the old process
 * keeps its own handle until it exits, the new one adopts the copy instead
 * of creating the mutex. image_lock: a
 * handle to the file the process must run (compared by volume and file ID);
 * NULL / INVALID_HANDLE_VALUE skips that check (tests only). 1 started and
 * resumed; 0 not (anything started was ended).
 */
int  handover_start(const wchar_t *exe, const wchar_t *args, const char *from, HANDLE image_lock, HANDLE mutex,
                    handover_t *h);
/* 1 the new process confirmed, 0 it exited first, -1 no answer within
 * timeout_ms. */
int  handover_wait(handover_t *h, DWORD timeout_ms);
/* Ends the new process and waits for it (up to 5 s); 1 gone. */
int  handover_kill(handover_t *h);
void handover_close(handover_t *h);

/* ---------- the new process ---------- */
typedef struct {
    int tray;               /* --tray: quiet start                          */
    int start_paused;       /* --start-paused: come up paused               */
    int updated;            /* --updated-from given                         */
    char from[16];          /* the version it was updated from (X.Y.Z)      */
    int has_ready;          /* --ready-event given                          */
    unsigned long long ready;   /* its value                                */
    int has_mutex;          /* --instance-mutex given                       */
    unsigned long long mutex;   /* its value                                */
    /* appended (3.0.0): */
    int start_paused_for;   /* --start-paused-for N: a timed pause with N
                             * minutes left (1..HANDOVER_PAUSE_MAX_MIN), 0
                             * none; any --start-paused-for also sets
                             * start_paused, so a malformed N is a plain pause */
} handover_args_t;
/* The longest timed pause (ctlrules.h CTL_PAUSE_MAX_MINUTES; app.c checks
 * they are equal). */
#define HANDOVER_PAUSE_MAX_MIN 1440
/* N of --start-paused-for: 1..HANDOVER_PAUSE_MAX_MIN written as 1-4 plain
 * decimal digits, else 0 (malformed / out of range). Pure. */
int  handover_parse_minutes(const char *s);
/* Reads the app's own arguments (argv[1..]): --tray, --start-paused,
 * --start-paused-for N (3.0.0; the old process passes it together with
 * --start-paused, during a timed pause),
 * --updated-from X.Y.Z (digits and dots, up to 15 characters),
 * --ready-event 0x<hex> and --instance-mutex 0x<hex> (non-zero, a multiple of
 * 4, below 2^32). Unknown or
 * malformed ones are ignored (a value that does not parse drops its
 * option). */
void handover_parse(int argc, char **argv, handover_args_t *a);
/* The ready event from value, validated (an INHERITED handle of ours to an
 * Event), no longer inheritable; NULL when it is not one. */
HANDLE handover_adopt(unsigned long long value);
/* The single-instance mutex from value: an INHERITED handle to a Mutant
 * object, no longer inheritable; NULL when it is not one. (Both adopt
 * functions require HANDLE_FLAG_INHERIT: the loader's and the app's own
 * handles never carry it.) */
HANDLE handover_adopt_mutex(unsigned long long value);
/* Sets and closes it (NULL: nothing). */
void handover_signal(HANDLE ready);

#endif
