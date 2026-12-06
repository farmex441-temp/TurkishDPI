/*
 * TurkishDPI - the packet engine (TurkishDPI.exe --engine ...).
 */
#ifndef TURKISHDPI_ENGINE_H
#define TURKISHDPI_ENGINE_H

/* Runs the engine with its own command line (argv[0] is ignored); returns
 * the process exit code. Prints "Filter activated" once the filter is open,
 * "Error opening filter: <code>" when it cannot be, and - when
 * engine_report_stats is set - "STATS ..." counter lines for the app
 * (packets= https= http= excluded= dns= maxpay= in= dropped= lenmis= held=
 * heldsent= xfull=; readers must ignore fields they do not know). Plain lines
 * the app logs: "Large first segment: ...", "Length field differs: captured
 * N, IP field M, port P (IPv4|IPv6)" (first 5 per run), "Translation table
 * full: new connections are not record-split" (once per run), "Reset
 * distance: blocker_hops=<n|?> server_hops=<m|?>" (a dropped forged reset:
 * estimated hops to its sender and, when known, to the server; at most 4 per
 * run, only when the pair changes; no addresses), "Engine note: N note lines
 * dropped (output stalled)", "Engine stopping: ...", "Engine stopped".
 * Counters are unsigned 32-bit (%lu), counting modulo 2^32.
 * The packet loop never writes to stdout: its lines (Large first segment,
 * Length field differs, Translation table full, Reset distance) go into a
 * 16-line queue printed by a writer thread, so a stalled reader of the pipe
 * cannot stop packet handling; a full queue drops lines and says so.
 *
 * --check-args: parse, build the filter, check it with WinDivert.dll
 * (compile + the synthetic packets of filtercase.c) and exit - 0 valid,
 * 1 filter too long, 2 bad options, 3 filter rejected, 4 WinDivert.dll not
 * usable, 5 a packet class diverted wrongly. Never opens the driver.
 *
 * Graceful stop (--stop-on-stdin-eof), the contract for the app:
 *   - create an anonymous pipe (CreatePipe, default security), make ONLY its
 *     read end inheritable (SetHandleInformation(write, HANDLE_FLAG_INHERIT,
 *     0)), pass it as STARTUPINFO.hStdInput together with the option, close
 *     the read end in the app after CreateProcess and keep the write end;
 *     never write to it (bytes are ignored);
 *   - to stop: close the write end, then wait for the process (a healthy
 *     engine exits within a few ms; the app gives it 1 s,
 *     ENGINE_STOP_GRACE_MS in src/app/engine_proc.c), TerminateProcess as
 *     before if it has not;
 *   - the engine then prints "Engine stopping: stdin closed", stops
 *     receiving (WinDivertShutdown RECV), decides and re-injects what was
 *     already queued, prints a final STATS line (with engine_report_stats)
 *     and "Engine stopped", and exits with 0; if the queue does not drain in
 *     5 s it exits with 1;
 *   - if the app dies, its handles close: the same end-of-file;
 *   - the watcher starts once the filter is open and BEFORE "Filter
 *     activated" is printed; it confirms with "Engine: stdin watch active"
 *     (also printed before "Filter activated"), so the app knows at
 *     activation whether the engine will stop by itself. When it cannot be
 *     started although the option was given, "Engine note:
 *     --stop-on-stdin-eof unavailable (<why>)" is printed instead;
 *   - without the option, or when stdin is not a pipe ("Engine note: ...
 *     ignored" is printed), the engine behaves as before (killed by the app's
 *     job object / TerminateProcess). */
int engine_main(int argc, char *argv[]);
extern int engine_report_stats;

#endif
