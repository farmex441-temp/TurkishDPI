> Araştırma raporu (2026-12-06, salt okuma yapan bir ajan tarafından yazıldı). Plan: docs/GELISTIRME-PLANI-V3.md. İçindeki [E] işaretli sayılar tahmindir.

TurkishDPI v2.1.0 (dev/v3 = 15ea836/bcde852): bug hunt and design for the learning system

I read the controller and learning code myself: app.c, learn.c/h, smart.c, startplan.c, config.c, plus the UI's state mapping. Two sub-reviewers covered the engine (src/engine/) and probe.c / engine_proc.c / ui.c / log.c. Every item marked "verified" was confirmed by reading the code around it. Where a test exists, it is under C:\Users\sallanankedi\Desktop\TurkishDPI\.claude\worktrees\integration\build\agent_main\ and build\agent_eng\ (untracked). Nothing in the repo was changed and TurkishDPI.exe was not run.

---------------------------------------------------------------------
# PART 1 – Bugs

## A. Controller and learning (checked by me)

**A1. Partial mode is a dead end. It never goes back to "active", and after "Çalışan profil bulunamadı" it never rescans.** User-visible, high.
- Where: app.c:1188 (`need = g_last_score` in ST_PARTIAL), app.c:1154 (`g_last_score = s`, which can be 0), app.c:1176 (`health_record` skips ST_PARTIAL). Nothing else ever sets ST_ACTIVE from ST_PARTIAL (grep of ST_PARTIAL).
- Scenario 1: every preset fails, the targets stay blocked without the engine, and the fallback runs with s=0. The state is ST_PARTIAL with g_last_score=0, so every later watchdog check passes (`score >= 0`). The app stays at "Çalışan profil bulunamadı" until the user acts or the network changes.
- Scenario 2: a scan ends partial at 2/3 because one target had a bad minute. Later all 3/3 open, but the window keeps "Kısmen aktif" and the warning tray icon. Learning is frozen too, since partial mode records nothing.
- Fix: in health_ok, when kind == ST_PARTIAL and score >= g_ntargets, re-announce (back to ACTIVE). In partial mode, rescan when the score is <= g_last_score for 3 checks in a row, or at least every N hours. Never let need be 0 (`need = max(1, g_last_score)`).

**A2. In automatic mode, the restart after an engine crash goes through manual_start, so one flaky check leaves the app stuck in partial (see A1).** User-visible, medium.
- Where: app.c:2348-2358 → manual_start → announce(p, score<n) at app.c:1256.
- Scenario: the engine crashes, it is restarted, the check gets 2/3, and the state is ST_PARTIAL with g_last_score=2. The app never rescans unless it gets worse.
- Fix: in auto mode, use the restart_redo rule (`startplan_restart_kept`: not full means auto_scan) instead of manual_start.

**A3. If the link dies during a scan, every preset tried afterwards is recorded as a failure.** Learning records the wrong thing; medium.
- Where: scan_walk app.c:1083-1090. The link is checked once in the prelude, and a score of 0 is recorded with `smart_record(p,0,…)` without asking whether the link is still there.
- Scenario: Wi-Fi drops or sleep starts in the middle of a scan. Up to 10 presets get a failure each, then the fallback runs and A1's s=0 trap follows.
- Fix: when a trial scores 0, run `control_check(1)` before recording. If the link is down, record nothing and go offline. Do the same in the site-test loop.

**A4. With 8 targets, the fast start's check round has no room for the control sites, so a dead link counts as a preset failure.** Medium (needs 5 learned sites).
- Where: fast_round app.c:1622-1624. PROBE_MAX_HOSTS is 8 (probe.h:6) and targets_add allows 8 targets. That gives ctl_n=0, so `startplan_verdict` can never return LINK_SUSPECT (startplan.c:44). With 7 targets only 1 control site fits.
- The failure is carried into scan_walk (g_carry) and recorded.
- Fix: always reserve at least 2 control slots, or run the control sites in a second parallel round.

**A5. A site that is unreachable for good poisons everything, and site tests can then never succeed.** User-visible, high.
- Where: config.c:146-171 (targets_add is global for all networks, permanent, and there is no way to remove an entry: grep finds no remove path), app.c:1377 (a site-test hit needs `s >= g_ntargets`), app.c:1093 (a scan winner needs every target).
- Scenario: a site learned through a site test later shuts down, becomes IP-blocked, or is blocked on only one network (for example a mobile ISP). After that:
  - no preset is ever a "winner", on any network;
  - every scan trial records a failure for every preset, the working one included;
  - every scan walks all 10 presets, dropping connections each time;
  - the app ends up partial (and then hits A1);
  - every later site test reports "hiçbir profil açamadı" even when a preset opens the site.
- The default targets have the same weakness if one of them goes dead.
- Fix (short term): count success as "every target that is not classified ip_block/no_dns on this network" (see Part 2 f), and add removal for learned sites. Long term: Part 2 a.

**A6. A failed watchdog check can be recorded against the previous network.** Learning; low to medium.
- Where: watchdog_check app.c:1203-1231. During the 20 s re-check pause it waits only on quit and command, not on the network event. If the second check fails, `health_record(0)` runs on `g_net_id`, which is still the old network (the change has not been identified yet).
- Scenario: the laptop moves from home Wi-Fi to a hotspot. The first check fails because of the move. The confirmed failure is written into the home network's statistics for its incumbent.
- Fix: before recording, `if (network_change_pending()) return -1;`, and add g_net_event to the wait.

**A7. A site test right after a network change learns into the wrong network.** Learning; low to medium.
- Where: the controller loop serves the command (app.c:2199) before g_net_pending (app.c:2338). site_test_run (app.c:1292) never calls network_identify, but it does `smart_record(p,1,0)` and announce → smart_set_winner.
- Scenario: the user switches Wi-Fi and at once tests a site that does not open. The found preset and the incumbent go into the old network's section. restart_running (CMD_PAYMENT) has the same flaw.
- Fix: call network_identify (or start_prelude) at the start of site_test_run and restart_running when network_change_pending() is true.

**A8. A clock set back and then corrected wipes all learned history.** Robustness; medium on machines with a bad clock.
- Where: learn.c:155-160 (`learn_fix_loaded`: a day in the future is set to today), learn.c:184/205 (`day = today` even when today is earlier than the stored day), learn.c:31 (weight is 0 after 17 half-lives).
- Test: build\agent_main\clock_test.c.
  - A 20/20 record has score 0.954.
  - The clock is reset to 2000 (CMOS), one success is recorded, then NTP corrects the clock.
  - The record becomes trials=1, ok=1, score 0.6678, i.e. no better than a never-tried preset with one success (0.6667).
- `bt=`/`u=` have similar effects: an immediate block-page relearn, and possible pruning order changes.
- Fix: never move `day` backwards (keep max(day, today)). Treat a future day as age 0 without rewriting it. Cap the age applied in one step (for example 60 days) so that one big jump cannot erase everything.

**A9. A stale `g_ui.app_err` gives a wrong headline and can hide "Yeniden dene".** User-visible, narrow. Found by the sub-reviewer; I confirmed it.
- Where: app.c:502 sets it, and only announce clears it (app.c:546). engine_proc.c:521 clears driver_err but not app_err. ui.c:493/516/549 use it.
- Scenario: a JOB/IMAGE error is followed by a non-fatal error state ("Başlatılamadı" at app.c:1112/1250/1548, or "Çalışan profil bulunamadı" at app.c:1160). The headline stays "Motor başlatılamadı" and the action becomes A_NONE.
- Fix: clear app_err next to driver_err in engine_start.

**A10. Learning a site wipes the window's results.** Cosmetic to minor. Sub-reviewer finding, confirmed.
- Where: config.c:170 (`set_targets_ui(NULL,NULL)` inside targets_add), called from app.c:1379.
- After a site test succeeds, every row shows "denenmedi" and the speed line disappears until the next watchdog check (10 min).
- Fix: keep the rows and mark the new one ok.

**A11. Minor items (verified):**
- The scan's winner and the best partial preset are announced without using the re-check (app.c:1117-1118, 1129-1130). If the re-check after restarting the winner fails, the window shows failed rows under "Koruma aktif" and the incumbent is still set. The code says this is intentional, but the state is inconsistent. Fix: if the re-check is below the trial score, fall back to the scan.
- The incumbent's failure is counted twice on a watchdog rescan: health_record(0), then the scan's first trial records it again (app.c:1229 + 1090).
- Every verified fast start records a success (app.c:1735). That includes every resume and every network change, so the incumbent's success rate is pushed towards 100%. health_record's 1-in-6 rule was meant to prevent exactly this.
- config_save writes 7 keys unconditionally on every announce (config.c:135-143). The project's own rule is "write only what changed". Whether Windows rewrites the file for an identical value is not verified.
- config.c:80: entries beyond 8 targets are dropped without a log line (sub-reviewer).

## B. Engine (sub-reviewer; B1 and B2 proven with small tests, which I did not re-run)

**B1. A retransmitted DNS question can get a second table entry.** dns.c:258-269 (`insert`, used at dns.c:457-466).
- insert() takes an expired slot that comes before the live entry for the same question. As a result the held NXDOMAIN is delivered after the real answer, and the resolver is charged a miss it did not cause. After 3 such misses VPN/split-DNS names are no longer held for 30 s.
- Proof: build\agent_eng\dup_test.c.
- Fix: look for an exact live match across the whole probe run first, then choose a slot.

**B2. The first fragment of a fragmented IPv4 UDP DNS answer goes into the DNS path.** decide.c:440 runs before the fragment guard at decide.c:454.
- In hybrid mode both answers to the question are lost (one dropped as malformed, the other rewritten in a way that breaks reassembly). In redirect-only mode, large clean answers are always lost. Only answers over about 1472 bytes are affected.
- Proof: build\agent_eng\frag_test.c.
- Fix: pass `v.frag` packets unchanged before the UDP dispatch.

**B3. With tlsrec (presets 4 and 9), the client-side "decoy hurt" check never runs.** decide.c:368-378 returns early, so `rawscope_decoy_hurt_out` at decide.c:381 never sees the client's alerts.
- Fix: call it before the tlsrec block.

**B4. STATS counters are signed 32-bit and wrap.** engine.c:80,92 (`LONG`, printed with `%ld`). After 2^31 packets (about 2-3 days at 10k pps with tlsrec) the line shows negative numbers. Cosmetic.
- Fix: unsigned with `%lu`.

## C. Suspicions (not verified)

- IPv6 forged-RST rule (tcpdpi.c:99-113, flow label 0 = forged) may drop real resets from stacks that leave the flow label at 0.
- If the app's pipe reader stalls, the engine's STATS thread blocks inside printf holding the CRT lock, and the packet loop then blocks on its next note line (engine.c:139-157). Traffic would freeze until the app dies.
- `ExitProcess` in stdin_watch (engine.c:467) while another thread holds the stdout lock might hang at exit.
- A DNS answer whose question is older than 6 s, or with more than 2048 questions in 6 s, is passed unchecked (dns.c:509), even a block page.
- probe.c:914: the diagnosis's DnsQuery_A (TCP first) is bounded only by cancel, not by its 4 s timeout.
- log.c:38: rotation fails silently while another process holds the log open, so the log grows past 1 MB.
- log.c:52: lines over about 1000 bytes may get a NUL byte, and msvcrt's `_vsnprintf` behaves differently from ucrt's here.
- On a STANDBY network the watchdog interval is 10 min plus 20 s, so a newly started block takes up to about 10 min to notice. This is design, not a bug.
- A network that has no DNS blocking re-runs block-page learning (engine stopped, up to 6 s) on every start more than 1 h after the last try (app.c:395 with startplan relearn). This is documented, but it costs time on every start on mobile ISPs.

---------------------------------------------------------------------
# PART 2 – A better learning and decision system

## What the current system does

- **Network:** the default gateway's MAC address (IPv4 ARP or IPv6 neighbour, only when the entry is Reachable or Permanent). Fallbacks in order:
  - the last id, once, if the connection is unchanged (same address creation stamp);
  - `gw<ip>` for an IPv4 gateway;
  - `if<FNV48(adapter GUID)>` for an on-link route (PPPoE/VPN);
  - `unknown`.
  At most 32 `[net_*]` sections are kept; `u=` (last-use day) decides which go first.
- **Record per preset** (e0..e9): `trials,ok,ms,day,t100,o100`.
  - Weighted counts with a 14-day half-life; history capped at 20 trials (both counts halved when passed).
  - ms is a running average (0.7 old, 0.3 new) of the mean TCP+TLS set-up time of the targets that opened.
  - Per network also: `Dns`, `w` (incumbent), `bt` and `b0..b7` (block-page addresses), `Name`, `u`.
- **What counts as a result:** a preset succeeds only if every target opens. 3 fixed sites plus sites learned through site tests, a global list. Results are recorded from:
  - scan trials;
  - the verified fast start (+1 success);
  - every 6th successful watchdog check;
  - a confirmed watchdog failure;
  - a site-test hit (+1, ms 0);
  - manual start and the crash restart.
- **Order:** reliability (o+1)/(t+2) in tiers of 0.10; inside a tier, speed groups (25% apart), then index order. The incumbent keeps first place unless another preset in the first tier is more than 20% faster.
- **Scan:** walks the presets in learned order. After the first full winner it explores at most 2 presets not yet known here, stops at the first known one, and keeps the fastest (a later one must be 20% faster).
- **Fast start:** used when the network's best preset has a success, at least 2 presets are known here and a DNS choice is stored. It starts the learned preset and checks it with one probe round.
- **Rescans:** at start, on resume, after a network change whose check fails, after 2 failed watchdog checks (every 10 min, second check 20 s later), after more than 3 crashes in 10 min, on user action and on setting changes.
- **Watchdog:** an active HTTPS HEAD round on the targets through the engine. In partial mode it only compares against the last score.
- **Diagnosis** (dns_poison / tls_block / ip_block / no_dns) is used only in the site test.

## Where it is weak in practice

1. A user's own sites only enter through a site test. They then become required targets for every network, forever (A5).
2. The all-or-nothing success throws information away. Results per target are never stored.
3. Learning comes only from active probes. The engine sees every first request and every forged RST but tells the app nothing about them (it parses only 5 STATS fields).
4. Strategies are a fixed list of 10. Three of them (7-9) are copies of others that differ only in DNS mode.
5. Every new network (café, friend's home, new router) starts cold, even when it uses an ISP the app already knows.
6. The statistics are biased (fast-start and incumbent successes), clock-dependent (A8), blind to a link dropping mid-scan (A3), and frozen in partial mode (A1).
7. Blocks are detected slowly (10 min). STANDBY cannot notice a new block passively.

## Proposals (in priority order)

### f. Diagnosis feeds decisions — P0 (fixes the A5 class)

**Behaviour**
- After a scan trial, diagnose in parallel (about 4 s, `probe_collect_facts`) only the targets that fail even with the best preset.
- A target classified ip_block or no_dns is "out of reach" on this network for 7 days. It is excluded from the success criterion and shown in the window as "IP engeli – DPI ile aşılamaz".
- If every failing target is dns_poison and the TLS check with the clean DNS passes, use a DNS-only strategy (DNS redirect, `--desync none --split off`). That is the least invasive option.
- Captive portal: read Windows' NLM connectivity (INetworkListManager::GetConnectivity, local COM, no traffic of its own). Also, a certificate error on the control sites while TCP works means a portal or TLS interception. Show "Ağ girişi gerekiyor" / "TLS araya giriliyor (antivirüs/kurum)" and record nothing.

**Ini:** `[net_<id>] x<i>=<class>,<day>` for target index i (at most 8 short keys).
**Pure API:** `int plan_required(const tgt_state_t *t, int n, int today, unsigned char *req)`. Tested with table-driven unit tests and the simulator (g).

### c. Statistics — P0/P1

- **Keep it deterministic.** Thompson sampling would add randomness, and with roughly 10 arms and about 5 results a day it buys nothing measurable. It costs explainability ("why did it switch?") and connection drops from extra switches. UCB alone explores at bad moments. My recommendation:
  1. Rank by a lower confidence bound, not by the mean. Use the integer Wilson-like bound `(o+1)/(t+2) - k*sqrt(t)/(t+2)`, done with an integer square root. A preset with 1/1 then no longer ties with one at 15/16.
  2. Explore only where restarts already happen: the scans that run anyway, at most 2 extra trials, with a deterministic priority (untried first, then the bound plus an age bonus). At most one exploration per network per day.
  3. Cost term: `rank = LCB - ms/5000`. Keep the incumbent hysteresis (switch only for more than 20% speed or a higher reliability tier); it is sound.
- **Change-point rule:** 2 confirmed failures in a row (control sites fine) after a run of at least 5 successes means "DPI changed".
  - All presets on this network: counts multiplied by 1/4 (evidence kept, confidence dropped).
  - Then a full scan with extended exploration (up to 4 extra trials).
  - Reason text "ISS engelleme yöntemini değiştirdi".
  - CUSUM or Page-Hinkley would be equivalent at these sample sizes and harder to explain.
- **Fix the biases:** a fast start counts as a success at most once a day; health_record stays at one in six; nothing is recorded when the link is down (A3). Ageing never moves `day` backwards (A8). Additionally, each new result multiplies the old ones by 0.9, so the history follows the evidence and not only the calendar.
- **Ini:** unchanged format (`e<N>` with 6 fields); an optional 7th field `cp` (day of the last change-point) is appended.
- **Pure API:** extend learn.c: `learn_rank()`, `learn_changepoint()`. Tests in learn_test, plus the simulator.

### g. Offline replay simulator — P0 (needed to prove anything)

- **First move the decisions out of app.c into a pure module.** New `src/app/brain.c/.h`, an event → action state machine:
  - events: start, net(id, fingerprint), probe_result(per target ok/ms/diag), control(ok), engine(started/failed/err), passive(stats), tick(now);
  - actions: START(strategy, dns), PROBE(targets|control|diag), STOP, WAIT(ms), RECORD(...), ANNOUNCE(state, reason).
  app.c only carries the actions out. Do this behaviour-identical first, then improve.
- **Simulator** (`tests/sim/`, pure C, seeded xorshift):
  - ISP profiles as rules:
    - per host: DNS poisoning, SNI block, IP block;
    - which strategy features defeat the SNI block (e.g. TT: cut at byte 2 + disorder; a "Superonline" profile needing tlsrec; one needing a TTL decoy) — illustrative stand-ins, not measured facts;
    - latency per feature, flakiness p;
    - link outages, a DPI change at time T, clock jumps, network switches, sleep/resume.
  - Metrics per scenario:
    - time to the first full success;
    - fraction of the time the user's sites are open;
    - engine restarts (connection drops);
    - flaps per day;
    - wrong records (failures recorded during outages);
    - ini writes per day;
    - number of scans.
- **CI:** run 1000+ scenarios for the baseline (current logic, extracted) and the new logic; fail on a regression in any metric. This is how "the AI got better" is proven without a lab of ISPs.

### a. Per-site knowledge — P1

**Model**
- Separate "Kontrol siteleri" (the 3 built-in targets, which define whether a strategy works) from "Sitelerim" (sites the user typed: watched, scored separately, removable in Ayarlar, at most 16 global).
- Per network, a table of at most 16 entries: `s<i>=<host-idx>,<class>,<strategy-id>,<lastok-day>,<fails>`. The host names live only in the global list, which holds only what the user typed; passively seen names are never stored.

**Passive engine signals** (the sub-reviewer confirmed feasibility and file locations)
- Add one filter clause: inbound 443 with Payload[0]==22 && Payload[5]==2 (ServerHello). That is about one extra diverted packet per TLS connection — it widens the narrow filter, so its cost has to be measured.
- Keep a bounded 4-tuple → {sni-hash, t0} table (256 entries, 10 s) filled at decide.c:382-400. Outcomes: ServerHello within 3 s = ok; injected RST = rst; a ClientHello retransmitted with the same seq = retx; nothing = silent.
- The engine appends aggregate fields to STATS (protocol rule: only append): `tls_ok tls_rst tls_retx tls_silent`.
- It also prints at most 4 lines every 2 s from the reporter thread: `FAILHOST h=<siphash64 with a per-run random key> n=<k>` for names with at least 3 failures and 0 successes. The key goes to the app over the existing pipe at start (the engine prints it once on stdout), and these lines are never logged.
- The app hashes its own target and Sitelerim names with the same key and acts only on matches. Unmatched hashes are dropped at once.
- Privacy: no browsing history leaves engine memory; nothing new is written to disk for passively seen hosts; there is an opt-out ("Site sonuçlarını hatırla") and a 30-day expiry.

**Per-host strategy override** (P2)
- `--host-strategy <file>`, loaded like `--exclude` (exclude.c:131-167 loader, hash set with suffix match). The lookup goes at decide.c:394-421 and returns {desync_cfg, no_decoy, ttl}.
- Constraint: the WinDivert filter is built from the base options. Overrides must stay within the base filter class: no tlsrec override unless the base is tlsrec, and decoy overrides need SYN-ACK and alert diversion in the base.
- Changes apply at the next engine restart. Payment exclusion keeps precedence (policy_excluded runs first).
- Test: decide_test with an override table; property test that an excluded name never gets an override.

**Pure API:** `site_update(site_t*, outcome, today)`, `site_pick_strategy(...)`.

### b. Strategy space with a guided search — P1/P2

- **Canonical strategy id** (16-bit): dns{redirect, none} × desync{none, fake, fakedsplit, fakeddisorder} × split{off, on, disorder} × pos{2, 3, 5, name, name+1} × tlsrec{0,1} × ttl{auto, 3..8} × seqovl{0, 1}.
  - A pure generator `strat_args(id, buf)` produces the engine arguments.
  - Presets 0-9 become named ids; `e<N>` keys keep their meaning through a fixed preset → id table. New strategies use keys `g<hex id>`, with at most 16 per network kept (least useful pruned).
- **Validity:** the whole space is small (about 2000 points before pruning). CI runs every id through engine_args parsing + policy_build_filter + filtercase (presets_test extended), so the generator cannot emit a broken combination.
- **Search:** only after diagnosis says tls_block on this network and the known presets fail.
  - Coordinate moves from the best-known point (change one dimension).
  - Order by a compiled-in prior: preset 0 first with pseudo-counts Beta(4,1), then neighbours.
  - Time box: at most 6 extra trials or 60 s per scan, at most 1 search per network per day.
  - Results are cached per network like presets. The search stops at the first full success.
- Preset 0 stays the prior through its pseudo-counts, so it keeps its 20/20 standing until a network gives evidence against it.
- **Risk:** each trial drops connections; tlsrec trials divert all 443 traffic. Run searches only when a scan runs anyway.

### d. Network identity and priors — P1

- **ISP fingerprint** without external look-ups: a hash of
  - the learned block-page addresses (strongest signal, e.g. 195.175.254.2),
  - the DHCP/system DNS server /24s (GetAdaptersAddresses),
  - the first public hop's /16, from IcmpSendEcho2 with increasing TTL (iphlpapi is already loaded from System32; about 1 s, done once per new network on the deferred path).
- A small compiled-in table maps known prefixes and block IPs to an ISP label for display ("Türk Telekom" etc.), updated with releases.
- **Prior hierarchy:** network → `[isp_<fp48>]` (aggregated over all networks with the same fingerprint, at most 8 sections) → the compiled global prior. A new network starts from the ISP's records scaled down to at most 3 pseudo-trials, so it can fast-start on its first visit if the ISP prior is strong. Proposed rule: a fast start from a prior needs at least 2 networks of that ISP agreeing.
- **Other signals:**
  - Wi-Fi SSID: only hashed together with the gateway MAC, as a tie-breaker for routers that change MAC. Needs wlanapi.dll (not a KnownDLL, so `load_system_dll`).
  - Connection type: Windows' metered flag / NLM cost and the typical phone hotspot gateways (172.20.10.1, 192.168.43.1). For display and a mobile prior only.
  - VPN: the LEARN_SRC_IFACE path or a tunnel adapter as default route means "VPN etkin – TurkishDPI gerekmiyor": standby, record nothing.
- **Ini:** `[isp_<fp>]` with `e<N>`/`g<id>` records and `n=` (networks seen). `[net_*]` gets `fp=`.
- **Privacy:** these are local identifiers only (hashes), in the admin-only folder.

### e. Health checking — P1 (needs a's engine signals)

- **Passive health:** over 2-minute windows, ratio = tls_ok / (tls_ok + rst + silent + retx), counted only when there are at least 10 desynced connections.
  - Healthy and the ratio not falling: the active watchdog stretches to 60 min.
  - The ratio falls below 0.6 after being at least 0.9, or a Sitelerim/target hash shows in FAILHOST: one active round at once (with the control check), and a rescan if confirmed.
  - Blocked sites are a small share of traffic, so the per-host FAILHOST match is the main trigger and the ratio is the second.
- **Observe-only engine for STANDBY:** `--observe` diverts ClientHello, ServerHello and injected RST but modifies nothing. A new block is seen within seconds instead of up to 10 min. This needs a pure decide.c mode; the filter is as narrow as preset 0's.
- **Re-validation after resume or network change:** already fast; add "change seen during a check, so do not record" (A6/A7).
- **Pure API:** `health_eval(window_t*, const prev*)` returning {ok, suspect, failing} with a reason. Tested with synthetic windows and the simulator.

## Recommended packages

Each package is one implementer plus one reviewer. The file lists are chosen so that packages in the same wave do not conflict.

**Wave 1 (parallel)**

| Package | Content | Files |
|---|---|---|
| W1-BUGS-CTL | A1-A7, A9-A11 | app.c, config.c, engine_proc.c (1 line) |
| W1-LEARN | A8 clock safety; LCB rank; change-point; once-a-day fast-start success | learn.c/h, smart.c (1 call), tests/learn_test.c |
| W1-ENGINE-FIX | B1-B4 | dns.c, decide.c, engine.c, tests/dns_test.c, tests/decide_test.c |
| W1-STRAT | strategy-id generator + exhaustive validity test (no app wiring) | new src/app/strategy.c/h, tests/strategy_test.c, build-tests.sh line |

**Wave 2**

| Package | Content | Files |
|---|---|---|
| W2-BRAIN | extract the controller's decisions into brain.c, behaviour-identical; app.c becomes the executor | brain.c/h, app.c, tests/brain_test.c |
| W2-SIM | simulator + metrics + CI job, using brain.h's API (can start against W2-BRAIN's header once agreed) | tests/sim/*, build.yml |
| W2-ENGINE-SIG | ServerHello clause, outcome table, STATS appends, FAILHOST, `--observe` | policy.c, filtercase.c, decide.c/h, engine.c, engine_args.c, tests (decide/policy/presets) |

W2-ENGINE-SIG comes after W1-ENGINE-FIX because they share files.

**Wave 3 (on brain.c, measured with the simulator)**

| Package | Content | Files |
|---|---|---|
| W3-DIAG | targets out of reach per network, DNS-only mode, NLM captive portal / TLS interception | brain.c, probe.c, diag.c/h, smart.c (x keys) |
| W3-SITES | Sitelerim list, removal UI, per-network site table, FAILHOST matching | config.c, ui.c, uictl.h, smart.c, engine_proc.c (parsing) |
| W3-ISP | fingerprint, `[isp_*]` priors, VPN/hotspot detection | smart.c, learn.c (prior merge), new src/app/netfp.c |
| W3-SEARCH | guided strategy search wired into brain + `g<id>` records | brain.c, smart.c, strategy.c |

W3 packages touching smart.c should be ordered or split per key family. W3-SITES and W3-DIAG both touch smart.c: assign one owner for smart.c or do them in sequence.

**Wave 4:** W4-HOSTOVR — per-host strategy override file in the engine plus the app writing it (exclude.c-style loader, decide.c lookup, payment precedence test).

## To measure on the real line afterwards

These are needed because the simulator cannot confirm them:
1. **ServerHello clause cost:** extra diverted packets per second and the engine's CPU on heavy browsing, compared with 2.1.0.
2. **Passive signal accuracy:** the tls_ok ratio on a healthy line over 24 h (false-suspect rate), and time to detect a block in STANDBY with `--observe`.
3. **Starts:**
   - time to protection at start, cold and from an ISP prior on a never-seen network of the same ISP;
   - engine restarts per day;
   - scans per day;
   - ini writes per day.
4. **Per ISP** (Türk Telekom, Superonline, Turkcell/Vodafone mobile, a café): which strategy ids win and how long the search takes. This fills the compiled priors.
5. **Diagnosis timing:** how long the per-target diagnosis adds to a scan, and whether ip_block exclusion ever hides a target that a strategy could open (sample both ways).
6. **Fingerprint stability:** whether the first public hop and the resolver addresses stay the same across reconnects and DHCP renewals.
