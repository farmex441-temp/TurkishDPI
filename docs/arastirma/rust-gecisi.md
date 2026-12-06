> Araştırma raporu (2026-12-06, salt okuma yapan bir ajan tarafından yazıldı). Plan: docs/GELISTIRME-PLANI-V3.md. İçindeki [E] işaretli sayılar tahmindir.

# TurkishDPI: should the next major version move to Rust for speed? (read-only assessment)

Scope: worktree `C:\Users\sallanankedi\Desktop\TurkishDPI\.claude\worktrees\integration` (dev/v3 = v2.1.0). Nothing was edited, built or started. The only commands I ran were a registry read of KnownDLLs and module lists of two System32 processes (ping.exe, timeout.exe). Line numbers are from this worktree. **[E]** marks an estimate. Anything else comes from the code, from CLAUDE.md, or from the sources at the end.

## Recommendation (10 lines)

1. **Rust will not make TurkishDPI faster in any way a user can see.** Every measured delay is network round trips, the driver, process starts, or the order the controller does things in. The per-packet cost is already lost in noise: self-test latency with/without the engine was 81/85 ms, and earlier 0–6 ms.
2. **Do C first (strategy C) as the 3.0 speed release**, about 6–9 work packages:
   - start the engine before the HTTPS link check on the fast path;
   - show "protected" as soon as the engine is up;
   - switch presets inside the running engine instead of restarting the process;
   - answer commands in about 100 ms instead of about 1 s;
   - test several presets at the same time in the full scan.
   **[E]** On a known network, "protected" would move from 567 ms to about 150–300 ms.
3. If the owner wants Rust for **safety and maintainability**, use strategy B (strangler), never A (big bang).
4. B starts with `no_std` pure crates (parsers, decision cores) linked as a staticlib into the existing C exe. Each port is proven byte-identical by differential tests against the C code, then the C version is deleted.
5. The engine process can follow in Rust. The controller and UI go last, or stay in C.
6. **Hard blocker, decided by the owner: Windows 7/8.1.** Rust's supported targets need Windows 10 or later since 1.78. Windows 7 needs tier-3 `*-win7-*` targets with no prebuilt std (`build-std`, nightly). That is not acceptable for an elevated, security-sensitive release. Note that Windows 7/8.1 is documented but has never been verified (CLAUDE.md "NOT verified").
7. **Second blocker: the static-import rule.** Rust std imports `bcryptprimitives.dll` (ProcessPrng). It is **not** a KnownDLL on this Windows 11 machine (registry checked) and is not preloaded in minimal processes. It would break the "no static imports of non-KnownDLLs" rule unless we link with `/DEPENDENTLOADFLAG:0x800` (MSVC/lld-link) or keep std out of the elevated exe.
8. Antivirus: a Rust exe is a new unsigned binary, and Rust binaries get the same `!ml` false positives. Expect the reputation history to restart. Signing (for example SignPath Foundation) is the real lever, not the language.
9. Strategy A, my estimate: about 35–50 work packages and months with nothing shipped. It would lose verified behaviour: byte-exact preset 0, updater transactions, ACL/handle rules.
10. In order: C speed work now; B (pure parsers first) only if the owner accepts Windows 10+ or keeps everything `no_std` inside the C exe; drop A.

## 1. Where the time goes today

| Area | Measured | What the code does | Bottleneck | Language-independent speed-up |
|---|---|---|---|---|
| **Fast start** (known network) | controller up t=56 ms, engine up t=567, verified t=1054, decided t=1063 (CLAUDE.md:1012-1018) | `fast_start` (app.c:1656) first runs `start_prelude` (app.c:922-952): DNS cache flush, `network_identify`, `system_checks` (rival tools, proxy; app.c:568), then `control_ok`, a parallel HTTPS round to the control sites with a 5 s cap (app.c:242-258, 247). Only then the engine spawn (engine_proc.c:574-648, waits for "Filter activated"). Then `fast_round`, a second HTTPS round over targets + control sites (app.c:1619-1636). | Two serial network rounds (DNS + TCP + TLS each, about 150–500 ms) plus process spawn and `WinDivertOpen`. Not CPU. | **(1)** Start the engine right after `network_identify` and drop the prelude's control check on the fast path. `fast_round` already contains the control sites, and `startplan_verdict` already handles "control sites failed" (VERIFY_LINK_SUSPECT, app.c:1746). **[E]** engine up at ~150–300 ms instead of 567. **(2)** Show "active" at engine up and mark it unverified until the round ends. **[E]** perceived "protected" under 0.3 s. To split the 567 ms, read the existing `start: fast path t=` line in the 2.1.0 log first. |
| **Full scan** | 1.8–2.2 s ("decided t=1776 / 2237 ms" on the self-test path) | Presets tried one after another; each needs an engine restart plus a probe round (`scan_walk`). | Network RTT × number of presets, plus one process start each. | **(3)** Keep one engine process and switch presets over its stdin (it already reads stdin for a graceful stop, engine.c:483). Saves spawn + `WinDivertOpen` + filter compile per trial (**[E]** 30–100 ms each, unmeasured). **(4)** Run several presets in one probe round: the engine applies preset k to connections from a given probe's source port or destination. Algorithmic and the biggest gain for full scans (**[E]** 2 s → ~0.6 s). Rare after learning settles. |
| **Command response** | "within about a second" (CLAUDE.md:290) | Cancellation is polled. | Polling granularity. | **(5)** Event-driven cancel waits (one event in `WaitForMultipleObjects`). **[E]** pause/exit under 100 ms. Very visible. |
| **Per-packet path** | engine adds 0–6 ms; 81 vs 85 ms with/without engine | One `WinDivertRecv` per packet (engine.c:329), `decide_packet_ck`, `WinDivertSend`. Narrow filter: on preset 0 only ClientHellos, DNS and alerts are diverted. `WinDivertOpen(..., 0, 0)` (engine.c:593). | Two kernel/user switches per diverted packet, a handful of packets per connection. CPU time is microseconds **[E]**. Neither the language nor batching matters at this rate. | `WinDivertRecvEx` batching (the WinDivert docs say it reduces context switches) helps only at high packet rates, which this filter avoids. Low priority. Keep the filter narrow. On tlsrec presets (4, 9) every IPv4 443 segment is diverted in both directions: the only place where per-packet cost could grow. |
| **Driver load** | not separately measured | WinDivert installs its driver on the first `WinDivertOpen`; it stays loaded until reboot (WinDivert docs). | Driver/SCM, only on the first start after boot. | Nothing to do. Later opens are cheap. |
| **Probes** | TCP+TLS ~110–176 ms per site | Parallel: one thread per host under a shared deadline (probe.c:350-386); async WinHTTP; DNS cache flushed per round (app.c:1626). | Network. | Already parallel. The flush costs one DNS RTT and is needed against poisoned cache entries. |
| **UI** | no paint timings recorded. Idle repaint work was removed in U1 (2888eba). | Double-buffered GDI+/GDI (ui.c:1527, 1817, 2891); spinner timer every 50 ms (ui.c:1490); GDI+ started at window creation (ui.c:3089). | Not a bottleneck. A 400x520 GDI+ paint takes about 1–5 ms **[E]**. | **(6)** Lazy init: a `--tray` start should not load GDI+ or build the window until first shown. Saves start-up memory, not visible time. |
| **Memory** | app 16 MB working set / 7 MB private; engine 3/2 MB (v2.0.1) | Working set is mostly shared system DLL pages (GDI+, comctl32 v6, WinHTTP). | DLLs, not our code. | Lazy GDI+ (6). Rust would not change this. Direct2D/DirectComposition or a toolkit would **raise** it (**[E]** +10–30 MB). |

Ranked by expected user-visible gain: (1)+(2) fast start → (5) command response → (4) parallel preset trials → (3) persistent engine → (6) lazy UI → batching (not worth it). None depends on the language.

## 2. What Rust would buy, and what it would cost

**What it buys (real, but this project has already paid for most of it):**
- Memory safety in hostile-byte parsers: DNS (dns.c, dnswire.c), TLS/HTTP (core/proto.c), tcpdpi translation, the zip/inflate/PE reader (updpkg.c), the ini file.
  - These are already covered by 10 libFuzzer targets (tests/fuzz/), ASan/UBSan and MSVC ASan runs, CodeQL and cppcheck.
  - Rust removes a whole bug class rather than relying on sampling. It is most valuable exactly there: in pure, `no_std`-able code.
- Concurrency: `g_lock`, `g_ui`, command tickets and reader-generation counters (engine_proc.c:567) would get compile-time help. But the controller is mostly Win32 handles and waits, so it would need `unsafe` FFI anyway.
- Tooling: `cargo test`, clippy and cargo-fuzz (nightly, works on MSVC). Miri helps only for pure code without FFI.

**Costs and risks:**
- **Windows 7/8.** All `*-pc-windows-{msvc,gnu,gnullvm}` targets say "Windows 10+" (since 1.78). The `x86_64/i686-win7-windows-{msvc,gnu}` targets are tier 3: "Rust does not ship pre-compiled artifacts for this target"; you need `build-std` or your own toolchain. There is one maintainer, tested on private infrastructure.
  - A std-using Rust binary from a tier-1 target can fail to load on Windows 7 (it imports ProcessPrng and similar APIs).
  - Exception: `#![no_std]` code (core only, no OS calls) linked into the C exe calls no newer APIs. It should run on Windows 7 in practice, but that is outside Rust's support promise. **[unsure, needs a test on a real Windows 7]**
- **x86.** `i686-pc-windows-msvc` is tier 1 (no host tools); `i686-pc-windows-gnu` is tier 2. The platform docs warn about MSVC C code aligning >4-byte types to only 4 bytes on i686. This matters for FFI structs such as `WINDIVERT_ADDRESS` (INT64 timestamp): needs layout tests.
- **Exe size.** Today 1,158,531 bytes (x64). A Rust MSVC build (static CRT, `opt-level="z"` or 3, LTO, panic=abort) is **[E]** 0.6–1.5 MB. Not a meaningful win either way.
  - Policy question: MSVC-target exes carry no COFF symbol table (symbols go to a PDB). The "keep the symbol table" AV-hygiene rule would need restating.
- **Antivirus.** History in CLAUDE.md: Elastic ML on every exe; Microsoft `Wacatac.B!ml` on v1.2.1; v2.0.0 clean on Microsoft. Rust forum and issue reports show the same `!ml` false positives on Rust exes. FP clearances are per hash.
  - A new toolchain and runtime means a new byte profile and lost per-hash reputation. The detection risk does not go down.
  - Packing/obfuscation stays forbidden. Code signing is the fix.
- **Import allowlist** (build.yml:281-313: advapi32, comctl32, gdi32, kernel32, msvcrt, ole32, shell32, user32, ws2_32).
  - A Rust std MSVC exe imports kernel32, ntdll and `bcryptprimitives.dll` (ProcessPrng, raw-dylib). It probably also imports an `api-ms-win-core-synch-*` API set (WaitOnAddress) **[unsure: confirm with dumpbin on a prototype]**, ws2_32 if `std::net` is used, and userenv only if `home_dir` is used.
  - ntdll and API sets are not searched on the path, so they are fine. **bcryptprimitives is not in KnownDLLs here** (registry read) and was not loaded in ping.exe or timeout.exe. So the exe folder (Downloads) would be searched first: a DLL-planting hole in an elevated process.
  - Fixes: `/DEPENDENTLOADFLAG:0x800` (System32-only lookup for static imports; Windows 10 1607+), or avoid std's RNG/HashMap paths and prove it with the allowlist check. GNU ld has no equivalent flag, which is one more reason for MSVC targets.
  - The `windows-sys` crate (0.101, MSRV 1.85, depends only on `windows-link`) also uses raw-dylib imports. winhttp, iphlpapi, dnsapi, bcrypt and gdiplus must still be loaded manually from System32, as `sysdll.c` / `syslib.h` do today.
- **Reproducible builds and attestation.** Possible with a pinned toolchain, `--remap-path-prefix`, `/Brepro` and vendored crates. The existing `reproducible` job (build.yml:450) builds twice on Ubuntu MinGW. MSVC targets would move it to a Windows runner, or need `cargo-xwin`, which downloads the Microsoft SDK (licence and supply-chain question). Build-provenance attestation (build.yml:605) does not care about the language. The WinDivert SHA-256 pins become `env!`/`build.rs` constants.
- **Shroudly core** (MIT C, ~1.9k lines with headers, unchanged apart from marked tcpdpi additions). It can stay C behind FFI, or be ported and keep "derived from Shroudly (MIT)" headers plus NOTICE. A port must reproduce preset 0 byte for byte; desync_test, pieces_test and the 376k-case comparison show what that takes.
- **WinDivert from Rust.**
  - `windivert-sys` links WinDivert through a build script: `WINDIVERT_PATH` or a vendored build, with an optional static link. A normal import of WinDivert.dll would load before any pin check.
  - The `windivert` crate wraps that.
  - Neither fits the rules: load only from the exe folder, SHA-256 checked on a handle that denies writes/deletes, driver pinned and locked (windivert_dyn.c, 361 lines; BCrypt via GetProcAddress at windivert_dyn.c:64-143).
  - We would write our own thin loader (~300–400 lines of Rust, mostly `unsafe`).
- **UI** (ui.c, 3,964 lines: owned-drawn BUTTONs, STATIC mirror for UIA, tray, DPI, high contrast).
  - (a) Raw Win32 via `windows-sys`: same design and same accessibility model. A 1:1 port, almost all `unsafe`, so little safety gain.
  - (b) Direct2D + DirectWrite + DirectComposition: smoother animation, more memory, more DLLs to load manually; UIA stays hand-made.
  - (c) Toolkits:
    - egui (UIA via AccessKit) and Slint (an AccessKit bridge in its winit backend);
    - iced (no confirmed AccessKit support);
    - all bring winit, wgpu or femtovg, and many crates: they break the near-zero third-party policy, grow the exe to several MB and add AV/supply-chain surface. **[E]**
  - None of these is faster to the user than the current GDI UI.
- **Tests.** The 26 C unit tests stay valid as oracles: link the Rust staticlib into the same C test exes (same vectors), or call C from `cargo test` through the `cc` crate for differential tests.
  - Fuzz harnesses get cargo-fuzz twins on the same corpora.
  - The PowerShell e2e tools (`tools/e2e.ps1`, `e2e_update.ps1`, `measure.ps1`, `uia_probe`) test the exe from outside and carry over unchanged. That is the biggest asset for any port.
- **Regression risk** (high in A, controlled in B). Verified-on-real-line behaviour:
  - preset 0 byte-exact packets;
  - the updater (NtSetInformationFile renames, rollback, hand-over with an image check);
  - the ACL/handle rules (`sys_secure_dir`, `delete_object`, `owner_is_trusted`, the private-namespace mutex, job objects, UIPI filter).
  These are Win32-semantics code. In Rust they are still `unsafe` FFI, with no safety gain and full rewrite risk.

## 3. Strategies

| | A: big-bang rewrite | B: strangler | C: stay in C |
|---|---|---|---|
| Effort **[E]** | 35–50 work packages (≈20k lines of C + ≈15k lines of tests to re-establish) | 25–40 work packages across several releases; can stop after any stage | 6–9 work packages |
| Risk | Very high: every verified behaviour must be re-proven; months without a release; Windows 7 dropped or nightly toolchain | Medium, front-loaded on toolchain/CI/imports; each step proven by diff tests | Low |
| User sees | Nothing better for a long time, then a "new" exe (AV reputation reset) | Nothing changes in pure stages (same exe, same behaviour); later an engine exe | Faster start (~0.3 s), instant pause/exit, faster first scan |

**Recommendation: C now. B later and only partly, if the owner wants safety for its own sake.**

How B would work:
- **Mixed build.** A Cargo workspace `rust/` next to `src/`. Pure crates are `#![no_std]` (+`alloc` only where needed), `panic=abort`, built as a `staticlib` and linked into the existing exe by the Makefile.
  - With the MinGW toolchain that means the `*-pc-windows-gnu` targets (tier 1/2, std shipped for cross-builds from Ubuntu). That keeps the current CI, reproducible job and import check unchanged.
  - Because the crates are `no_std` with no OS calls, the Windows 10 floor and bcryptprimitives never come in; the import allowlist proves it.
- **Order** (pure first, by attack surface): updpkg (zip/inflate/PE, hostile download) → dnswire + dns.c answer parsing → core/proto (TLS/HTTP) → exclude → policy/filtercase → desync + tcpdpi + udpdpi + rawscope → decide → learn/startplan/updplan/diag (logic, less hostile).
  - Then optionally the engine process as a separate Rust exe. That is when std, MSVC, `/DEPENDENTLOADFLAG` and the Windows 10 floor arrive; it is the Windows 7 decision point.
  - Controller and UI last, or never.
- **Proof of equivalence at each step:**
  - the existing C unit test compiled against the Rust export with the same header/ABI;
  - a differential harness running C and Rust over the fuzz corpora plus generated inputs, outputs compared byte for byte (the E5 / 376k-case method);
  - cargo-fuzz on the Rust twin;
  - the C version deleted only after a release in which both were present and diff-tested in CI.
- **CI changes:** pinned rustup toolchain (`rust-toolchain.toml`), gnu targets for x64/x86, `cargo vet`/`cargo deny` jobs, a `cargo build --locked --offline` vendored step, and the Rust staticlib in the reproducible job.
- **Where B could fail:**
  - Rust std/compiler_builtins symbols clashing with MinGW libgcc at static link;
  - unwinding: needs panic=abort plus an own `#[panic_handler]` in `no_std`;
  - i686 alignment between C and Rust structs;
  - the Windows 7 "works in practice" claim being false;
  - agents porting tcpdpi "idiomatically" and changing bytes;
  - the engine-exe step dragging in std, so Windows 10 only.

## 4. If Rust: toolchain decisions

- **Targets.** Pure staticlibs: `x86_64-pc-windows-gnu`, `i686-pc-windows-gnu` (match MinGW). A standalone Rust exe: `x86_64-pc-windows-msvc` / `i686-pc-windows-msvc` with `-C target-feature=+crt-static`, linker flags `/DEPENDENTLOADFLAG:0x800 /Brepro`, and an import allowlist check with dumpbin/llvm-objdump. Windows 7 targets only if the owner insists (tier 3, nightly `build-std`): I would refuse that for an elevated tool.
- **MSRV** pinned exactly (e.g. 1.85+, what windows-sys 0.101 needs) in `rust-toolchain.toml`, updated deliberately.
- **Profile:** `panic="abort"`, `opt-level=3` for the engine (or "s"), `lto="fat"`, `codegen-units=1`, `debug=false`, `strip=false`, `overflow-checks=true` for parser crates.
- **`no_std`** for every pure crate; tests use std.
- **Allowed crates:** `windows-sys` only (if any; raw `extern "system"` plus manual loading is also fine). Plus dev-only `libfuzzer-sys` / `arbitrary` for fuzzing. We write ourselves:
  - SHA-256: keep BCrypt via a System32 load, as today;
  - inflate: port updpkg's own;
  - HTTP: WinHTTP via FFI;
  - ini: own;
  - the WinDivert loader: own.
- **Supply chain:** `cargo vet` (or `deny` with an allowlist), `cargo vendor` committed, `--locked --offline` in CI.

## 5. Crate/module mapping (line counts include headers)

Port difficulty: S = small, M = medium, L = large.

| C file(s) | Lines | Pure? | Guarding test | Rust crate::module | Difficulty | Order |
|---|---|---|---|---|---|---|
| app/updpkg.c/.h | 496 | yes | updpkg_test, fuzz_updpkg, vectors | `tdpi_updpkg` | M (inflate) | 1 |
| app/dnswire.c/.h | 347 | yes | dnswire_test | `tdpi_dnswire` | S | 2 |
| engine/dns.c/.h | 699 | mostly (winsock types) | dns_test, fuzz_dns | `tdpi_dns` | M | 3 |
| engine/core/proto.c/.h | 257 | yes (Shroudly) | test_proto, fuzz_proto | `tdpi_core::proto` | S | 4 |
| engine/exclude.c/.h | 309 | mostly (file loader) | exclude_test, fuzz_exclude | `tdpi_exclude` | M | 5 |
| engine/policy.c/.h + filtercase.c/.h | 573 | yes | policy_test, presets_test | `tdpi_policy` | S | 6 |
| engine/core/tcpdpi.c/.h | 1,222 | yes (Shroudly + TurkishDPI parts) | test_tcpdpi, xlate_test, pieces_test, fuzz_xlate | `tdpi_core::tcpdpi` | L (byte-exact) | 7 |
| engine/core/udpdpi, rawscope, raw_desync.h | 739 | yes | test_udpdpi, test_rawscope, fuzz | `tdpi_core::{udpdpi,rawscope}` | M | 7 |
| engine/desync.c/.h | 268 | yes | desync_test, fuzz_desync | `tdpi_engine::desync` | M | 8 |
| engine/decide.c/.h | 571 | yes | decide_test, presets_test | `tdpi_engine::decide` | M | 9 |
| engine/engine_args.c/.h | 202 | yes | presets_test, `--check-args` | `tdpi_engine::args` | S | 10 |
| app/diag, startplan, learn, updplan, traypolicy.h | 62+148+642+451+154 | yes | diag/startplan/learn/updplan/tray tests | `tdpi_logic::*` | S–M | 11 |
| engine/engine.c, windivert_dyn.c, syslib.h | 993 | no (WinDivert, threads) | smoke, selftest, e2e | `tdpi_engine` bin + own `wd` loader | L | 12 (Windows 7 decision) |
| app/app.c, app.h, app_int.h, engine_proc.c, config, log, selftest, smart | ~4,500 | no | engproc_test, e2e, measure.ps1 | `tdpi_app::controller` | L | 13 |
| app/system.c, autostart.c, update.c, handover.c, sysdll.c, probe.c | ~5,000 | no (ACLs, NtSetInformationFile, WinHTTP) | upd_swap/upd_stage/pfcopy/handover/probe_loop tests, e2e_update | `tdpi_app::{sys,update,probe}` | L (security-critical) | 14 |
| app/ui.c, uictl.h, rc/manifest | ~4,030 | no | uia_probe, ui_shots, e2e | `tdpi_ui` (raw Win32) | L | 15 / never |

Pure total ≈ 7,100 lines: a good Rust target for safety. Non-pure ≈ 14,500 lines: little safety gain, high regression risk.

## What I am unsure of

- How the 567 ms splits: the `start: fast path t=` value was not recorded in CLAUDE.md; read it from a 2.1.0 log.
- The exact import table of a current Rust std exe (API-set names, whether bcryptprimitives is avoidable without `/DEPENDENTLOADFLAG`).
- Whether `no_std` gnu staticlibs link cleanly into MinGW GCC/msvcrt on both architectures, and run on a real Windows 7.
- Whether Rust's windows-gnu targets currently use msvcrt or ucrt.
- The Rust exe size.
- Any AV numbers for a Rust build. Only a prototype plus VirusTotal can answer that.

## Sources

- Rust platform support (Windows targets, "Windows 10+", the win7 targets at tier 3, the i686 alignment footnote): https://doc.rust-lang.org/nightly/rustc/platform-support.html
- win7 targets ("Rust does not ship pre-compiled artifacts", build-std, maintainer): https://doc.rust-lang.org/nightly/rustc/platform-support/win7-windows-msvc.html
- Windows 10 minimum from 1.78: https://blog.rust-lang.org/2024/02/26/Windows-7.html and https://blog.rust-lang.org/2024/05/02/Rust-1.78.0/
- std uses ProcessPrng (bcryptprimitives, raw-dylib): https://docs.rs/crate/getrandom/0.3.3/source/src/backends/windows.rs and https://learn.microsoft.com/windows/win32/seccng/processprng
- DLL search-order risk: https://learn.microsoft.com/windows/win32/dlls/dynamic-link-library-security
- windows-sys 0.101 / MSRV 1.85: https://github.com/microsoft/windows-rs/blob/master/crates/libs/sys/Cargo.toml
- windivert-sys build model: https://lib.rs/crates/windivert-sys and https://docs.rs/crate/windivert-sys/latest/source/build/main.rs
- WinDivert batching and on-demand driver install: https://reqrypt.org/windivert-doc.html
- Rust exes and ML false positives: https://users.rust-lang.org/t/why-my-windows-defender-think-my-rust-file-is-trojan/111832 and https://users.rust-lang.org/t/trojan-win32-bearfoos-a-ml/137445
- AccessKit (UIA adapter, egui/Slint): https://github.com/AccessKit/accesskit
- KnownDLLs list: read locally from `HKLM\SYSTEM\CurrentControlSet\Control\Session Manager\KnownDLLs` on this Windows 11 machine (no bcryptprimitives, no winhttp/iphlpapi/dnsapi/bcrypt; gdiplus is present on Windows 11).
