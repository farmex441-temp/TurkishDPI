# D1 - Encrypted DNS for TurkishDPI 3.1.0 (design, no code)

Date: 2026-12-06. Base: `fe701a1` (`dev/v3`). Package D1 of `docs/GELISTIRME-PLANI-V3.md`
(section 2.6, "Şifreli DNS (v3.1.0)"). Revision 2 follows an independent critique, adopted
by the coordinator, and the claims below were re-checked against the code at `fe701a1`. Every
claim about the code cites `file:line` at that commit. Public facts carry a URL and the date
read (all read 2026-12-06). "[unconfirmed]" marks what I could not confirm.

Contents:
- 0 Decision after critique
- 1 Problem
- 2 Options
- 3 Recommendation
- 4 M1: the measurement that ships in 3.1.0
- 5 The deferred DoH leg (reduced design)
- 6 Threat model delta
- 7 Test plan
- 8 Work packages
- 9 Open questions
- Appendix A: sources
- Appendix B: what was cut or deferred from revision 1, and why
- Appendix C: dissent notes

---

## 0. Decision after critique (2026-12-06)

**3.1.0 ships measurement only (package M1). No DoH leg runs in 3.1.0.**

- **What ships.** Where `pick_dns` already runs (`src/app/app.c:514-549`), the app records two
  things:
  - whether any clean UDP resolver answered truthfully;
  - at most once per network per 24 h, whether one DoH POST each to Cloudflare and to Google
    works: a fixed name, a strict certificate check against the DoH name, and a total deadline.

  The results go only into three diagnostic-report fields (`udp_clean_ok`, `doh_ok`,
  `dns_forged`) and one `EV` line. Nothing is sent anywhere else. A stand-alone, non-elevated
  `doh_probe` tool lets friends on Windows 7/8.1 check the certificate path.
- **What is deferred.** The DoH leg itself: packages L1-L4 in section 8, reduced design in
  section 5. They are built only after evidence.
- **The exact evidence that un-defers it.** Diagnostic reports from real networks with
  `udp_clean_ok=no` **and** `doh_ok=yes`. That combination says the UDP clean leg fails there
  while DoH works, so the leg would change what the user sees. I propose a threshold of at least
  3 such reports from at least 2 different providers, or 1 report from
  a network type the owner wants to support (e.g. KYK) (Q1). (Note 2026-12-08: the report's
  `provider` label planned here was never filled and was removed from the report on dev/v30
  on 2026-12-07; the report does not name the provider, so "different providers" has to come
  from what the sender says, not from the report text.) Reports with `udp_clean_ok=yes`
  are evidence *against* building it.
- **Why.** The gain is unmeasured. On the one measured line (Türk Telekom) it is zero: the UDP
  clean leg works there (self-test PASS 3/3, CLAUDE.md Status v2.0.2), and in hybrid mode the
  ISP's resolver sees every name anyway (section 1.2, W6). Building about 11 agent-days of
  elevated network code as unobserved insurance is not justified while one small measurement can
  tell whether it is ever needed.
- **Default** stays `SecureDns=0` whenever the leg exists. If it is ever on by default, the
  settings caption must name the change of resolver operator explicitly (5.9).

---

## 1. Problem statement

### 1.1 What the program does with DNS today

- The engine diverts every outbound UDP 53 question and the answers to it
  (`src/engine/policy.c:100-112`).
- In hybrid mode (the default, `DnsHybrid=1`) it sends the question unchanged to the system
  resolver **and** a rewritten copy to one clean resolver on a non-standard UDP port
  (`src/engine/engine.c:351-376`). The first trustworthy answer wins (`src/engine/dns.c:515-581`).
- The clean resolvers are plain UDP on ports 1253 / 5353 / 443: Yandex, AdGuard unfiltered,
  OpenDNS (`src/app/presets.h:63-70`). The app measures all of them with two `discord.com`
  queries each and keeps the fastest truthful one (`src/app/app.c:494-549`; no truthful answer
  at all: `app.c:534-537` logs and keeps the old choice).
- A system answer is dropped as forged in these cases (`src/engine/dns.c:73-82`, `200-226`):
  - an error rcode;
  - a block-page address: the built-in `195.175.254.2` / `2a01:358:4014:a00::3`, plus learned
    ones;
  - a bogon;
  - a malformed message.
- The clean answer is delivered as it is, with no address check, except that its NXDOMAIN may
  be held for a bounded time (`dns.c:524-550`).
- Payment protection learns bank addresses from DNS answers judged trustworthy
  (`engine.c:431-433`, `src/engine/exclude.c:255-292`). Those addresses only count when the
  connection carries no name or an ECH public name (`policy.c:154-161`).

### 1.2 What plain-DNS redirection cannot do (facts vs assumptions)

| # | Weakness of the UDP clean leg | Status |
|---|---|---|
| W1 | Visible to the ISP | Fact. |
| W2 | Forgeable by an on-path ISP: an injected answer with a plausible public address is delivered unchecked (`dns.c:524-550`) | Capability fact. **Not observed** in Turkey. |
| W3 | Blockable: UDP to 6 known address:port pairs; networks that allow only 53/80/443 break it (`docs/arastirma/okul-aglari.md:67`, "fails silently") | Plausible, **not measured**. Works on Türk Telekom. |
| W4 | Port 53 interception in Turkey: 2014 route hijack of 8.8.8.8 with fake servers [S1, S2]; 2018: UDP 53 queries for blocked names to 1.1.1.1 "silently dropped", DoT unaffected [S3] | Fact (historic). Already avoided by the alternate ports (`presets.h:55`). |
| W5 | A truncated clean answer makes the client retry over TCP 53 to the ISP, which is not diverted (`policy.c:103`) | Code fact. Rare for A/AAAA. |
| W6 | In hybrid mode the ISP's resolver is asked every question anyway (`engine.c:368`) | Fact. Encrypted DNS in hybrid mode hides nothing from the ISP. |

### 1.3 What encrypted DNS would add

- **Availability** where W3 happens, using TCP 443 to large anycast resolvers with no SNI
  (IP-literal URL).
- **Integrity** against W2, which has not been observed.
- **No privacy gain** in hybrid mode (W6). With the leg on, the set of third parties that see
  every name actually *grows* (5.9).
- On Türk Telekom today: **zero**. This is why section 0 defers the leg behind measurement.

---

## 2. Options (unchanged comparison from revision 1)

Legend: ++ good, + acceptable, - weak, -- disqualifying.

| | (a) DoH via WinHTTP, engine leg over a private pipe | (b) DoT via own Schannel (SSPI) | (c) Windows' own DoH | (d) Harden plain UDP only | (e1) Loopback stub socket | (e2) `DnsQueryEx` + `DNS_CUSTOM_SERVER` | (e3) Bundled TLS/QUIC/crypto lib |
|---|---|---|---|---|---|---|---|
| Coverage | ++ 7 SP1-11 (TLS 1.2 on 7: `sysdll.c:90-104`); 7/8.1 may end up "off" (5.4) | ++ | -- Win11 / Server 2022 only [S4, S5] | ++ | ++ | -- build 22000+ [S6] | + |
| Blockability | + 443, IP literal, no SNI | - port 853 | + | -- | as (a) | as (a) | DoQ: UDP 853 |
| Integrity (W2) | ++ only if the UDP copy cannot win; see 5.2 | ++ | ++ | -- | ++ | ++ | ++ |
| Footprint | + about 1.2 kLOC (reduced), no new DLL | - own TLS loop, about 2.5 kLOC | ++ 0 code, but persistent system settings | ++ | + plus a socket server | + plus a `DNS_RECORD` → wire encoder | -- 300 KB-1 MB, licences, AV |
| New attack surface | pure frame parser (engine), response validator (app); HTTP parsed by Windows | own TLS state machine, elevated | we would change the user's DNS | none | a squattable listening socket | encoder | a whole library |
| Fit with the race / payment learning / LAN names | ++ | ++ | -- engine blind, LAN/VPN/portal break [S5] | ++ | + | + | + |
| Testability | ++ pure parts + fake transport | + | - | ++ | + | - | - |

The discussion is in Appendix B.1 (kept from revision 1). Short version:
- (c) changes persistent system settings and blinds the race and payment learning;
- (b) needs an own TLS loop on a blockable port;
- (e1) adds a listening socket that a same-user process can squat;
- (e2) is Windows 11 only;
- (e3) means bundled crypto;
- (d) cannot fix W2 or W3.

---

## 3. Recommendation

1. **3.1.0: M1 only** (section 4), plus the `doh_probe` tool.
2. **Later, only on the section 0 evidence:** option (a) in its reduced form (section 5),
   packages L1-L4, default `SecureDns=0`.

**Do not build** (any version):
- Windows' own DoH configuration, or any adapter / hosts / NRPT / registry DNS change.
- DoT, DoQ, DNSCrypt, ODoH; any bundled TLS / HTTP / QUIC / crypto library.
- A listening socket; a local DoH proxy for browsers.
- An own DNS cache.
- A user-editable resolver URL or address.
- Rotation through little-known endpoints (`GELISTIRME-PLANI-V3.md:105`).
- A strict "encrypted only" mode.
- DNSSEC validation, ECH/HTTPS-record synthesis, answer rewriting.
- Encrypted DNS (or M1) on a managed, pending, captive or clock-wrong network.
- DoH GET; HTTP/2-only paths.
- A fallback timer in the engine (Appendix B.3).
- A multi-state health machine (Appendix B.4).
- Quad9 (Appendix B.5).
- `SecureDns=2` (Appendix B.6).
- An own checksum code path (Appendix B.7).

---

## 4. M1: the measurement that ships in 3.1.0

### 4.1 What it records

| Field | Values | Source |
|---|---|---|
| `udp_clean_ok` | tri-state: 0 unknown, 1 no, 2 yes | the last `pick_dns` round: `best >= 0` (`app.c:531-534`); `probe_dns_ms` only counts an answer that `dnsw_check_answer` accepts, i.e. not bogus or block page (`dnswire.c:93-104`, `157`). Recorded every time `pick_dns` completes (not cancelled) |
| `doh_ok` | tri-state: 0 unknown/not run, 1 no, 2 yes | yes = at least one of the two DoH contacts returned a valid answer (4.3) |
| `dns_forged` | tri-state, already in the report struct (`src/app/report.h:142`), left 0 by `report_fill` today (CLAUDE.md, Diagnostic report) | yes when the network has learned block-page addresses or the system resolver's answer to the M1 name is forged |

These three fields are the whole report delta. No per-operator detail goes into the report.
The `EV` line (4.6) carries per-operator codes and times for the log only.

### 4.2 When it runs

All of the following must hold:
- `pick_dns` just completed in `auto_scan` (`app.c:1798`) or in the deferred DNS re-measure
  (`app.c:3192`), not cancelled. M1 runs right after it, on the controller thread's existing
  cancellable path, under the same cancel signal (`probe.c:90-96`).
- The gate state, through a new pure predicate `m1_allowed(const netgate_t*)` in
  `netgate.c` (`netgate_t`: `netgate.h:54-61`):
  - `phase == NG_IDLE` (never NG_PENDING, never NG_MANAGED);
  - `!override_on`;
  - `note == NET_UNKNOWN` (no captive or clock note).

  `netgate_allowed` cannot be used: it returns `NK_ALLOW_ALL` for NG_PENDING, for an
  overridden managed state and for every non-managed kind (`netgate.c:105-109`).
- If a network-kind run in this session on this network said INTERCEPT_LOCAL_AV and the vendor
  is a parental-control or filtering product (`qustodio`, `netnanny`, `adguard`:
  `netkind.c:154-156`), M1 is skipped. A family filter is the household's own policy.
- `[net_<id>] dm=` (time of the last M1 DoH contact, seconds since 1601) is older than 24 h,
  or absent. The UDP part (`udp_clean_ok`) costs nothing extra and is always updated.
- `[TurkishDPI] DohMeasure` is not `0` (default `1`).
- The network id is known (not `unknown`), and the prelude found a route (`route_up`).
- The ini values `dm`, `du`, `dd` (last tri-states) are written only when `NK_ALLOW_LEARN`
  is set, like `bt` today (`app.c:1799`).

**Revised after review (2026-12-07).** The DoH contact no longer runs right after `pick_dns`:
- `pick_dns` (in a scan or in the deferred re-measure) only records `udp_clean_ok` and marks the
  DoH contact as *pending* for the current network id (`m1_note` in `app.c`).
- The contact itself (`dohm_deferred` -> `m1_doh_contact`) runs from the controller loop once the
  scan has ended - after the other deferred work, with no command and no network change
  queued - and only while the chosen preset's engine runs (not paused, `engine_alive`). Without an
  engine (standby, a driver error, paused) it stays pending and is not made; a pending contact
  for a network id that is no longer the current one is dropped without traffic. Every gate above
  is evaluated at contact time, not at scan time.
- Why: inside the scan the two requests (up to 3 s) delayed the first preset trial, i.e. the
  moment protection starts; and they went out before the engine ran, so on a line that blocks
  DoH by SNI they measured the bare line, not what the user gets. After the scan they go
  through the running engine (its first-request desync applies to their TLS handshakes like to
  any other connection; they need no DNS, the hosts are IP literals), which is the path the user's own traffic takes. The EV line says so
  (`eng=1`).
- The network id is fixed when the contact starts. If it is different when the requests end, or
  a network change is pending, the result is discarded: no ini write, no EV line, one log line.
- `--selftest` makes no DoH contact and writes nothing M1-related to the ini (no `du`, `dd`,
  `dm`, `dt`); `udp_clean_ok` is kept in memory only.
- Re-check (2026-12-07): once the requests have started, `dm` is always written - a cancelled
  contact (a command came) or a discarded one (network changed) stores no result (`dd`/`dt`
  untouched) but `dm = now - 23 h` (`dohm_retry_stamp`), so it is not repeated within the hour:
  a cancel after the TLS handshake may already have sent the query. The pending flag is not
  re-armed; the next scan marks it again. A contact does not start while a start (`g_start_due`)
  or a network change is pending. Every failure before `WinHttpSendRequest` (WinHttpOpen,
  Connect, OpenRequest, an option) is `local`. Wording for users: "ağ başına günde bir kez;
  zaman aşımında ya da yarıda kesilirse bir saat sonra yeniden denenir".

### 4.3 What is sent, exactly

Two HTTPS requests, in parallel, under one total deadline of **3000 ms**:

| Operator | URL | TLS name checked |
|---|---|---|
| Cloudflare | `https://1.1.1.1/dns-query` | `cloudflare-dns.com` |
| Google | `https://8.8.8.8/dns-query` | `dns.google` |

- Method `POST`, `Content-Type: application/dns-message`, `Accept: application/dns-message`
  [S7], and the probes' generic user agent (`probe.c:461`). Body: one DNS query built by the
  existing `dnsw_build_query(q, cap, "discord.com", 0)` (`dnswire.h:15-18`; id 0 as RFC 8484
  recommends): QTYPE A, RD set, no EDNS, no client data of any kind.
- Why `discord.com`: it is the name `pick_dns` already asks every clean resolver
  (`app.c:501`). It is blocked by name in Turkey, so a truthful answer proves the path gets
  around the block (a block page fails `dnsw_check_answer`). It is a fixed constant, and it
  tells the operator nothing about the user except "a TurkishDPI install".
- Request flags exactly as `req_run` (`probe.c:461-505`):
  - `WINHTTP_ACCESS_TYPE_NO_PROXY`;
  - `WINHTTP_DISABLE_REDIRECTS`;
  - `WINHTTP_DISABLE_COOKIES`;
  - `WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH`;
  - `WINHTTP_FLAG_REFRESH`;
  - `sysdll_winhttp_tls`.
  
  One difference: keep-alive stays disabled. It is a single request per operator, so this
  matches `req_run`.
- Certificate check: section 5.4, the same code the deferred leg would use. WinHTTP checks
  chain trust and dates. `SECURITY_FLAG_IGNORE_CERT_CN_INVALID` is set, because the host is an
  IP literal. In the `WINHTTP_CALLBACK_STATUS_SENDING_REQUEST` callback, the app reads
  `WINHTTP_OPTION_SERVER_CERT_CONTEXT`, checks the DoH **name**, and closes the request handle on
  failure before the query leaves.
- Response:
  - status 200;
  - body read with a hard cap of 4096 bytes (a 4097th byte = failure, whatever
    `Content-Length` or chunking said);
  - `dnsw_check_answer(body, len, 0, "discord.com", …) == DNSW_OK` (`dnswire.h:52-53`).
  
  `Content-Type` is checked but is not decisive on its own (5.6).
- Frequency: at most once per network per 24 h, i.e. at most two HTTPS requests a day for a
  user on one network.
- Nothing is stored about the answer except the tri-state and the time.

### 4.4 Switching it off

`[TurkishDPI] DohMeasure=0` in `%ProgramData%\TurkishDPI\TurkishDPI.ini` (read by `config.c` like
`CheckUpdates`). With 0, no DoH contact is ever made and `doh_ok` stays 0 (unknown);
`udp_clean_ok` is still recorded because it costs no new contact. A settings row is not added
in 3.1.0 (Q8).

### 4.5 What README / BENIOKU must say (Turkish, draft)

> **Şifreli DNS ölçümü.** TurkishDPI bir ağda ilk kez (ve en çok günde bir kez) DNS ölçümü
> yaparken Cloudflare (1.1.1.1) ve Google'ın (8.8.8.8) şifreli DNS hizmetine birer sorgu
> gönderir. Sorulan ad her zaman `discord.com`'dur; senin ziyaret ettiğin sitelerle ilgili hiçbir
> bilgi gönderilmez. Bu iki şirket bilgisayarının genel IP adresini ve bu tek sorguyu görür.
> Sonuç ("şifreli DNS bu ağda çalışıyor mu") yalnızca bilgisayarında, tanı raporunda durur;
> sen kopyalayıp göndermedikçe hiçbir yere gitmez. Kapatmak için `TurkishDPI.ini` dosyasına
> `DohMeasure=0` yaz.

The release notes carry the same paragraph.

### 4.6 Log and EV

- `EV type=dohm udp=<0|1|2> cf=<0|1|2> gg=<0|1|2> cfms=<n> ggms=<n> cfwhy=<code> ggwhy=<code>`.
  Codes: `ok connect timeout trust name date http size malformed forged cancel`.

**Revised after review (2026-12-07).**
- Final line: `EV type=dohm udp=<0|1|2> eng=<0|1> cf=<0|1|2> gg=<0|1|2> doh=<0|1|2> cfms=<n>
  ggms=<n> cfwhy=<code> ggwhy=<code>`; `eng` = the engine ran during the contact (always 1 with
  the deferred contact of 4.2), `doh` = what was stored as `doh_ok`. Written only when the result
  was stored (not when cancelled or discarded).
- New code `local`: the measurement could not be made on this computer - `winhttp.dll` or
  `crypt32.dll` not loadable, out of memory, or the server certificate could not be read in
  `SENDING_REQUEST` (the Windows 7/8.1 case of 5.4). It says nothing about the network: per
  operator `cf`/`gg` = 0, and with neither request OK the stored `doh_ok` is 0 (unknown); `dm` is
  still stamped, so it is tried again a day later.
- Time-outs (`dohm_outcome`, pure): with neither request OK and at least one timed out, the first
  such contact stores `doh_ok` 0 and stamps `dm` an hour from due (`now - 23 h`, the `bt=`
  pattern); only the second such contact in a row stores 1 (no). Both requests failing
  definitely (`connect trust name date http size malformed forged`) store 1 at once. The count
  is `[net_<id>] dt=` (0/1, written with the other M1 keys, same permission); an OK or a
  definite failure resets it, a local failure leaves it.

- Append the type to the format block (`app.h:41-65`) and to `evline.c`.
- No address, no name. The operators are identified only by the keys `cf`/`gg`.

### 4.7 `doh_probe` (manual tool, not elevated)

`tests/doh_probe.c`, built like `tests/probe_test.c` (not in `build-tests.sh`). It runs the
same requests as M1 through the same functions, one request at a time, and prints for each
operator:
- the Windows version;
- TLS set-up ms;
- whether WinHTTP accepted the chain;
- whether the certificate was readable in `SENDING_REQUEST`;
- whether the DoH name matched;
- whether closing the handle in the callback prevented the send. The tool's own fake mode
  (plain HTTP on loopback) counts the bytes the server received;
- the final result.

It writes nothing, needs no admin, and installs nothing. This is what a friend on Windows 7/8.1
runs (Q7).

---

## 5. The deferred DoH leg (reduced design)

Built only after the section 0 evidence. Each package is inert on its own (section 8).

### 5.1 Trigger (replaces revision 1's "poisoning evidence")

The leg is turned on for a network only when `SecureDns=1` and **all** of these hold:
1. **The UDP clean leg is broken on this network.** Either:
   - the last `pick_dns` round found no clean UDP resolver that answered truthfully
     (`best < 0`, `app.c:534-537`); or
   - the engine reports that the UDP clean leg delivers forged-looking answers. That needs a new
     STATS counter `cleanbad`: clean answers with rcode 0 that contain a block-list address.
     Private addresses do not count; see 5.6 and Q5.

   "The ISP poisons" is not used. It is true for every Turkish ISP, and on a network that blocks
   the clean UDP leg the block-page learning cannot succeed: `dnsw_pick_block_ips` needs
   usable clean answers for at least two sites (`dnswire.c:189-195`), and a failed clean query
   gives `nclean = -1` (`probe.c:933-935`). Appendix C, D-1 notes one nuance in this argument.
2. **DoH works there:** M1's `doh_ok=yes` within the last 24 h on this network, or a fresh
   M1 run says so.
3. **The gate grants `NK_ALLOW_SECURE_DNS` (0x10).** This bit is not part of `NK_ALLOW_ALL`
   (`netkind.h:164-168`) and is computed by a new pure function, `sdns_allowed(gate, last_kind,
   last_vendor, age)`. Granted **only** when all of these hold:
   - `phase == NG_IDLE` and `!override_on`;
   - no captive/clock note;
   - a network-kind run on *this* network, not older than 30 min, said **NET_OPEN**.

   netkind does not run on the healthy path (CLAUDE.md, network-kind diagnosis), so the app runs
   one (source `sdns`, at most 5 connections, existing cost) right before turning the leg on;
   condition 1 means the network is already unhealthy for DNS. Never granted for:
   - NG_PENDING;
   - MANAGED_* (also not under the "Yine de çalıştır" override: the override covers the engine,
     not DoH);
   - CAPTIVE, CLOCK;
   - **UNKNOWN**;
   - INTERCEPT_LOCAL_AV. This includes ordinary antivirus HTTPS scanning, so the parental-filter
     vendors are excluded automatically. Allowing non-parental AV is a possible later relaxation;
     then the `trusted_root=0` consequence of 5.7 applies.
4. **After a network change** the app sends `S off` at once. Nothing starts again until the new
   network's id, gate state and netkind verdict are in.

**Off switch (automatic, per network):** 5 consecutive DoH failures (connect, timeout, trust,
name, date, HTTP, size, malformed) turn the leg off for this network for 1 h. The app sends
`S off`, writes `[net_<id>] sdt=`, and logs `sdns: off why=<code>` plus `EV type=sdns act=off`.
**Kill switch:** `SecureDns=0`, the default, means the leg is never on. There is no other state.

### 5.2 Data flow (no fallback timer)

When the leg is on, the engine sends **both** at the same moment:
- the old rewritten UDP copy to the clean resolver, unchanged (`engine.c:369-373`);
- a `Q` frame to the app.

The existing race picks the first trustworthy answer. DoH helps exactly where the UDP copy
never answers (trigger 1).

What is given up compared with revision 1: **integrity against on-path forging of the UDP
copy** (W2). A forged UDP answer that arrives first still wins, as today. One mitigation is cheap
and needed for the second trigger to mean anything: while the leg is on, a clean answer
(either leg) with rcode 0 that contains a block-list address gets the DROP verdict instead of
REWRITE. The other leg's answer can then win. W2 protection beyond block-list addresses was
unobserved insurance and is dropped.

```
 program ─UDP q─► engine dns_outbound (engine.c:351)
                    ├─ original → system resolver            (unchanged)
                    ├─ rewritten copy → UDP clean resolver    (unchanged)
                    └─ leg on: pending[seq] = {IP/UDP header, WINDIVERT_ADDRESS, txid, qname bytes,
                       qtype, qclass, gen}; Q frame → writer queue (≤ 64; full: skipped)
 app reader ─► queue ≤ 128 ─► ≤ 2 workers ─► transport.post (WinHTTP, 5.4) ─► dohwire checks (5.6)
          └─► A frame (seq, gen, flags{trusted_root}, answer) ─► engine reader thread
 engine reader thread:  EnterCriticalSection(&dns_cs)
          pending lookup (seq, gen) ; question equal? (qname case-insensitive, qtype, qclass)
          synthesize UDP answer from the stored header (txid, client qname bytes)
          v = dns_handle_doh_answer(...)   (same clean-answer rules as dns.c:524-550)
          REWRITE → WinDivertHelperCalcChecksums + send ; HOLD → dns_hold_put ; DROP → count
          hold_send_due(now) ; LeaveCriticalSection(&dns_cs)
          payment learning outside the lock (as engine.c:431-433)
 pending entries expire with the question table (DNS_TTL_MS = 6000, dns.c:21); no deadlines,
 no timer, no late-answer counter: an A frame for an answered question gets DROP from the race.
```

### 5.3 The engine ↔ app channel

- **A second pipe pair**, separate from stdout/stdin:
  - stdout lines are copied into the log (`engine_proc.c:133-136`) through a 514-byte line buffer
    (`engine_proc.c:119-129`), so names must never travel there;
  - stdout is written with `printf` from several threads.
- **Protection: explicit security attributes, not "no name".** Anonymous pipes *are* named pipes
  with a generated name in the named-pipe file system [unconfirmed exact name format; the
  mechanism is documented behaviour of `CreatePipe`]. What protects them today is the default
  DACL of the elevated token that `CreatePipe(…, NULL, 0)` uses (`engine_proc.c:587-588`). The
  new pair gets explicit `SECURITY_ATTRIBUTES`:
  - DACL protected: SYSTEM and BUILTIN\Administrators full access, nothing else;
  - owner BUILTIN\Administrators;
  - `bInheritHandle = FALSE`.

  The two child ends are made inheritable only inside the spawn lock and handed over through
  the existing `PROC_THREAD_ATTRIBUTE_HANDLE_LIST` (`engine_proc.c:180-189`, `382-431`), so the
  list grows from 2 to 4 handles.
- **The same wrong claim exists in code.** `engine.c:567-568` ("Nothing is named: no other process
  can open the pipe") argues the same way. That comment is to be corrected in package L2, and the
  stdin pair should get the same explicit attributes there.
- **Handle values** go on the engine's command line as `--dns-doh <in>,<out>`, added in
  `create_engine` like `--stop-on-stdin-eof` (`engine_proc.c:422`). They **never enter `args` or
  `g_running_args`** (`engine_proc.c:45`, `695`); otherwise "keep the engine when the arguments are
  identical" (`engine_proc.c:555-561`) would never match. The engine checks
  `GetFileType == FILE_TYPE_PIPE` on both, else prints `DoH leg: unavailable (no pipe)`.
- **Frames:** 8-byte header `u16 len (≤ 1400), u8 type, u8 flags, u32 seq`.
  - `Q`: `u32 gen`, qtype, qclass, `u16 client_edns_size`, flags `{v6, do, cd}`, qname in wire
    form (≤ 255, validated with the `dns.c:130-139` rules).
  - `A`: `u32 gen`, flags `{trusted_root}`, answer ≤ 1232 bytes.
  - `S`: flags `{on}`. **The engine starts with the leg off** until `S on`.
- **Generations.** The app binds every in-flight request to the engine generation
  (`reader_ctx.gen`, `engine_proc.c:108-110`; `g_engine_gen`) and the pipe pair it came from.
  An answer finished after the engine was replaced is discarded, never written to the new
  engine's pipe. The engine checks `gen` too, as defence in depth.
- **The engine trusts nothing in an `A` frame beyond its bytes.** It needs a live pending entry
  for `seq`/`gen` and an equal question (qname case-insensitively, qtype, qclass) before it
  synthesizes anything. A malformed frame closes the leg for this engine run
  (`DoH leg: bad frame`); the UDP leg continues.

### 5.4 Certificate check (one design for every Windows version)

- **Endpoints:** two operators only.

  | Addresses | TLS name |
  |---|---|
  | Cloudflare 1.1.1.1 / 1.0.0.1 | `cloudflare-dns.com` |
  | Google 8.8.8.8 / 8.8.4.4 | `dns.google` |

  IP literals, so there is no bootstrap lookup.
- **WinHTTP:**
  - never `IGNORE_UNKNOWN_CA` or `IGNORE_CERT_DATE_INVALID`;
  - always `SECURITY_FLAG_IGNORE_CERT_CN_INVALID` [S11], because the host is an IP literal and
    iPAddress-SAN handling before Windows 10 is unreliable [S10]. The *name* decision is ours, on
    every version.
- **In `WINHTTP_CALLBACK_STATUS_SENDING_REQUEST`:** query `WINHTTP_OPTION_SERVER_CERT_CONTEXT`
  [S11] and run the name check (below). On failure, close the request handle; the request is
  then aborted before the question is sent.
  - Prior art: .NET's WinHttpHandler does exactly this. `OnRequestSendingRequest` queries
    `WINHTTP_OPTION_SERVER_CERT_CONTEXT`, builds and verifies the chain with the request host
    as the name, and on failure throws; the caller disposes the request handle, which aborts
    the pending operation [S13].
  - Whether *no* request bytes leave when the handle is closed in that callback is
    [unconfirmed]. `doh_probe`'s loopback fake measures it, and on real servers it is inferred
    from the .NET behaviour.
  - Revision 1's identification of connections by local port is dropped: with the check in this
  callback every request is checked.
- **Name check** `dohcert_name_ok(cert, name)`:
  - `CertGetCertificateChain`, then `CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL)`
    with `HTTPSPolicyCallbackData{ dwAuthType = AUTHTYPE_SERVER, pwszServerName = name,
    fdwChecks = SECURITY_FLAG_IGNORE_UNKNOWN_CA }`.
  - Ignoring the CA here is correct in production and is not a test switch: trust is enforced by
    WinHTTP itself (never relaxed) before the callback. This function decides only the name. That
    also makes it testable with fixed certificate blobs (7.1).
  - `CertVerifyCertificateChainPolicy` must be added to the crypt32 functions `sysdll` resolves
    (`sysdll.c:32-38`, `110-127`; today: `CertGetCertificateChain`, `CertFreeCertificateChain`,
    `CertFreeCertificateContext`, `CertGetNameStringW`, and the three CTL functions). Also add
    `CertCreateCertificateContext` if the blob tests use the wrapper.
- **Windows 7 / 8.1:** if `doh_probe` shows that the certificate cannot be read in the callback,
  or that the abort does not prevent the send, the leg and M1's DoH contacts are **off** on
  those versions: `doh_ok` stays unknown there. That is an acceptable outcome.

### 5.5 Endpoint use

Order is measured by M1 (lower ms first), with the second address of the same operator as the
retry. No rotation beyond these four addresses. No HTTP/2. HTTP/1.1 keep-alive is allowed on the
leg's session. No keep-warm requests: a cold first lookup is simply won by the UDP copy, if that
works, or waits (5.2).

### 5.6 Wire handling (`dohwire.c`, pure)

- **Query:**
  - id 0, RD, CD/DO copied;
  - the client's qname lower-cased, qtype, qclass;
  - one OPT with UDP size 1232 and a Padding option (RFC 7830) to a multiple of 128 [S7-related,
    from memory: RFC 8467 block size];
  - nothing else copied from the client.
- **Response validation:**
  - QR=1, opcode 0, id 0, TC=0;
  - QDCOUNT=1 and the question equal to ours;
  - all four sections parse: backward-only pointers, ≤ 16 jumps, names ≤ 255 bytes, RDLENGTH
    inside the message;
  - at most one OPT; no trailing bytes;
  - rcode NOERROR/NXDOMAIN usable; others mean no answer for this question;
  - malformed counts as forged.
- **HTTP body:**
  - read with a cap of 4096 bytes. Reading continues to one byte past the cap whatever
    `Content-Length` says; WinHTTP removes chunked framing, and the cap applies to the decoded
    body;
  - a body longer than the cap, or shorter than a valid message, fails;
  - `Content-Length` is never used to size a buffer;
  - `Content-Type` must be `application/dns-message`, but passing it proves nothing: the DNS
    validation decides.
- **Fit to the client:**
  1. Strip the padding option (and every other OPT option) from the answer's OPT first.
  2. If the client sent no OPT, remove the OPT RR; the limit is 512.
  3. Otherwise the limit is `max(512, min(client_size, 1232))`.
  4. If the answer is too big: drop additional records (except OPT), then authority.
  5. If it still does not fit, give no answer. The UDP copy decides as today. The TC fix (W5) is
     deferred (Appendix B.8).
- **Block-list check:** an A/AAAA record equal to a known block-page address (built-in + the
  network's learned list) means no answer, and counts as a failure (`filtered`). Private addresses
  are delivered as from the UDP clean leg today (Q5).

### 5.7 Payment learning

- **DoH answers** feed `exclude_learn_dns` when not forged **and** `trusted_root=1`, i.e. the
  chain ends in a root in Microsoft's root program (the root classification of
  `probe.c:280-370`).
  - "In Microsoft's root list" is not "currently trusted by this machine". Windows' disallowed
    list or a policy-restricted root are not consulted by that classification. That is acceptable
    for a *learning* gate: WinHTTP already required a chain trusted on this machine before the
    answer existed. The root-program test only separates public roots from locally added ones,
    such as AV scanners or interceptors.
  - **Consequence for machines with AV HTTPS scanning:** the AV re-signs with its local root, so
    `trusted_root=0` and DoH answers teach payment learning nothing. Under 5.1 such networks do
    not get the leg at all (INTERCEPT_LOCAL_AV), so the case only arises if that rule is relaxed
    later.
- **System-leg answers that lose the race** (new, only while the leg is on). Today a DROP returns
  before learning (`engine.c:393-397`), and a late system answer gets DROP as "a late duplicate"
  (`dns.c:569-570`). While the leg is on, a system answer that `dns_answer_matches` the question
  (server and port as asked, `dns.c:583-590`) and is not forged is passed to `exclude_learn_dns`
  before it is dropped. Bank names are not blocked, so the ISP's honest answer is the best local
  (CDN-near) source. This keeps learning complete when DoH wins the race.
- Browsers with their own DoH remain the known S6 gap (`docs/SECURITY-REVIEW.md:28`), unchanged.

### 5.8 Settings, UI, report

- One switch: `[TurkishDPI] SecureDns=0|1`, default 0. Ayarlar row "Şifreli DNS"
  (*Otomatik* / *Kapalı*).
- Ayrıntılar DNS line while on: *"Yandex + Cloudflare (şifreli)"*; while off after failures:
  *"Yandex · şifreli DNS bu ağda çalışmadı"*.
- Report fields: only M1's three (4.1) plus, once the leg exists, no new ones. The leg's state
  is visible in the log, `EV type=sdns`, and STATS `doh=<injected> dohbad=<bad frames>`
  (appended after the five fields `engine_proc.c:140` parses).

### 5.9 Privacy (must be stated if the leg ships)

- With the leg on, **two clean resolver operators see every name** this computer looks up: the
  UDP clean resolver (Yandex/AdGuard/OpenDNS, as today) **and** the DoH operator
  (Cloudflare/Google). The ISP still sees every name through its resolver and in SNI. Which
  outside operators learn the user's names therefore changes, and grows, for every name.
- If `SecureDns` is ever on by default, the settings caption must say so in plain words, e.g.:
  *"Açıkken, baktığın sitelerin adları Cloudflare veya Google'a da şifreli olarak sorulur."*
- Nothing is stored: no name in the log, EV lines, report or ini.

---

## 6. Threat model delta

| Attacker | Today | M1 (3.1.0) | Deferred leg (reduced) |
|---|---|---|---|
| On-path ISP: read | all names (system leg + clean UDP copy) | + sees two TLS connections to 1.1.1.1 / 8.8.8.8 per network per day | unchanged (the UDP copy still goes out) |
| On-path ISP: forge | can forge the UDP clean answer (`dns.c:524-550`) | n/a | still can, unless the forgery carries a block-list address (5.2) |
| On-path ISP: block | blocking the alternate UDP ports breaks blocked names | — | DoH answers where the UDP copy is blocked; blocking DoH as well = today |
| IP hijack + public cert (2014-style) | n/a | name check in `SENDING_REQUEST`: no query leaves; result `trust`/`name` | same |
| Malicious resolver operator | Yandex/AdGuard/OpenDNS can lie | sees one fixed query a day | Cloudflare/Google can lie too; their answers feed payment learning only with a root-program chain |
| Local unprivileged process (same user) | engine pipes protected by the default DACL | — | new pair with an explicit SY/BA-only DACL; no socket; no user-writable input |
| Hostile bytes | dns.c, dnswire | M1 reuses `dnsw_check_answer` only (already tested/fuzzed via `dnswire_test`); HTTP is parsed by WinHTTP | + `dohwire` validator, `dohipc` frame parser (fuzzed, threaded) |
| Exhaustion | bounded | 2 requests, 3 s deadline, 4 KB cap | queues 64/128, 2 workers, 4 KB cap |

---

## 7. Test plan

### 7.1 Unit tests

**M1 (3.1.0):**
- `m1_test` (pure):
  - `m1_allowed` over every netgate phase/note/override combination;
  - the 24 h rule with clock jumps: a stored time in the future (clock set back) counts as due,
    so a wrong clock can never suppress the measurement for good;
  - tri-state encoding;
  - the parental-vendor skip.
- `dohm` response handling against an **in-process fake transport**: the transport is the
  interface `doh_post(ep, body, len, out, cap, *outlen, deadline, *why)`, implemented by WinHTTP
  in production and by a table-driven fake in tests. Cases:
  - status ≠ 200;
  - body 4097 bytes;
  - a body that claims less than it sends;
  - block-page answer → `forged`;
  - id ≠ 0, wrong question;
  - timeout → `timeout`;
  - cancel → nothing recorded.
- WinHTTP plumbing (session, flags, deadline, body cap) against **plain HTTP on loopback**
  (the probe_loop pattern; no TLS, no certificate, nothing installed).
- `dohcert_name_ok` with **fixed certificate blobs** in the test tree: a leaf for `dns.google`,
  one for another name, one with only an IP SAN, an expired one (the name check must not care).
  No root is installed, and production code has no test switch: the function ignores the CA by
  design (5.4).
- `report_test` / `evline_test`: new fields and type, anonymity self-check.

**Deferred leg:**
- `dohwire_test`: query bytes, padding, every validation case, padding stripped before fitting,
  fit ordering.
- `dohipc_test`: frames, truncation, length lies, `gen` mismatch, question mismatch.
- `dns_test`: DoH/UDP/system interleavings, block-list DROP while on, at most one clean answer
  delivered per question.
- `sdns_test`: trigger rule, gate predicate incl. UNKNOWN/override/pending, 5-failure off, 1 h,
  network-change reset.
- Byte-identical engine behaviour without `--dns-doh`.

### 7.2 Fuzzing

- M1 adds no new parser, but it feeds a third party's bytes into `dnsw_check_answer`, which
  today has unit tests (`dnswire_test`) and **no fuzz target** (`tests/fuzz/` has none for
  dnswire at `fe701a1`). M1 adds `fuzz_dnswire` (`dnsw_check_answer`, `dnsw_read_name`; invariant:
  OK implies every returned address is not bogus) to `targets.txt`.
- Deferred leg: `fuzz_dohwire` (validator + fit; invariants: output ≤ limit, output
  re-validates, question unchanged), `fuzz_dohipc` (stream split at arbitrary points), and a
  **threaded** harness: a reader thread feeding `A` frames under `dns_cs` while a second thread
  drives `dns_handle_outgoing` / UDP answers / `hold_send_due`, run under ThreadSanitizer on
  Linux (clang) with a lock-order check. Invariants: no data race, at most one delivered clean
  answer per question.

### 7.3 Real-line checks

**M1, before 3.1.0, developer's machine.** Non-elevated parts through `doh_probe`; the
elevated part with the owner's OK.

| Step | Pass |
|---|---|
| `doh_probe` on Türk Telekom, Windows 11 | both operators: chain accepted, cert readable in `SENDING_REQUEST`, name OK, answer valid; with a wrong expected name the loopback fake receives 0 request bytes |
| Elevated app, fresh network id | exactly one `EV type=dohm` with `udp=2 cf=2 gg=2`; a second start within 24 h makes no DoH contact (no `dohm` line; packet capture or the Windows firewall log shows no 443 to 1.1.1.1/8.8.8.8 from the app) |
| `DohMeasure=0` | no DoH contact, `cf=`/`gg=` absent, report `doh_ok` unknown |
| Report | shows the three fields; `report_selfcheck` passes |

**Cannot be tested by the developer alone:**
- Windows 7/8.1 (friends with `doh_probe`);
- other ISPs, KYK, mobile networks: these are exactly the networks whose reports decide
  section 0;
- managed networks (M1 must not run there; covered by `m1_test`).

---

## 8. Work packages

| Pkg | Release | Scope | Files | Depends | Est. | Acceptance |
|---|---|---|---|---|---|---|
| **M1** | 3.1.0 | section 4 + `doh_probe` | see the M1 brief below | — | 2.5 | see the brief |
| **L1** pure wire + frames | deferred | `dohwire.c/.h`, `dohipc.c/.h`, tests, fuzz | new files, `build-tests.sh`, `tests/fuzz/*` | evidence | 2 | 7.1/7.2 green under ASan/UBSan; nothing linked into the exe |
| **L2** engine leg | deferred | `dns.c` clean-answer refactor + `dns_handle_doh_answer` + block-list DROP while on; reader/writer threads (reader under `dns_cs`); `--dns-doh`; payment learning of losing system answers; STATS; fix the `engine.c:562-570` comment, explicit SA on both pipe pairs | `src/engine/*`, `engine_proc.c` | L1 | 3 | without the flag byte-identical (existing tests, filtercase unchanged); threaded fuzz clean; MSVC ASan `dns_test` |
| **L3** app client | deferred | `dohsvc.c` on the M1 transport, `sdns.c` (trigger, gate predicate, 5-failure off), spawn with 4 handles outside `g_running_args`, generations | `src/app/*` | L1, L2, M1 | 3 | `sdns_test`, `engproc_test` green; fake transport end to end; no name in log/EV; import table unchanged |
| **L4** UI, docs, real line | deferred | the switch, Ayrıntılar text, privacy caption (5.9), README/BENIOKU; elevated checks M2-M6 of revision 1 (Appendix B.9) on a network where the trigger holds | `ui*.c`, docs | L3 | 1.5 + owner | trigger fires only where `udp_clean_ok=no`; leg turns itself off after 5 failures; `SecureDns=0` = byte-identical behaviour |

Total for 3.1.0: about 2.5 agent-days plus 1 review. Deferred: about 9.5 plus about 4 reviews.

**Rollback / kill switch** for the deferred leg:
- `SecureDns=0` (the default) → the app never sends `S on`, and the engine is byte-identical to
  today;
- the automatic per-network off after 5 failures (5.1);
- the engine starts every run with the leg off.

For M1: `DohMeasure=0`.

### M1 brief (as handed to an implementer)

**Goal.** Record, per network, whether the UDP clean leg works and whether DoH to Cloudflare
and Google works, for the diagnostic report only. No behaviour changes; no DoH leg.

**Scope.**
1. After every completed `pick_dns` (`app.c:1798`, `app.c:3192`), set `udp_clean_ok` from the
   round (`best >= 0`). Store `[net_<id>] du=` only with `NK_ALLOW_LEARN`.
2. If `DohMeasure != 0`, `m1_allowed(&g_gate)` (NG_IDLE, no override, no captive/clock note),
   no parental-vendor LOCAL_AV verdict this session, a route out, a known network id, and
   `dm=` older than 24 h (age < 0 counts as due): run the two DoH contacts of 4.3 in parallel
   under one 3000 ms deadline and the cancel signal. Store `dm=` (now) and `dd=` (tri-state)
   with `NK_ALLOW_LEARN`.
3. Transport `doh_post()` (new `src/app/dohm.c/.h`): WinHTTP exactly as `req_run`
   (`probe.c:446-594`):
   - flags no proxy / no redirects / no cookies / autologon high / refresh / TLS 1.2 helper,
     keep-alive off, async with the callback context pattern;
   - `SECURITY_FLAG_IGNORE_CERT_CN_INVALID` only;
   - `SENDING_REQUEST` callback with `WINHTTP_OPTION_SERVER_CERT_CONTEXT` → `dohcert_name_ok`
     → on failure close the request handle (why=`name`/`trust`);
   - body cap 4096 (+1 detection);
   - status 200; `dnsw_check_answer(..., id 0, "discord.com", ...)`.
4. `dohcert_name_ok` in its own file (`src/app/dohcert.c/.h`).
   `sysdll`: add `CertVerifyCertificateChainPolicy` (+ `CertCreateCertificateContext` for
   tests) to the crypt32 set (`sysdll.c:32-38`, `110-127`, `sysdll.h:60+`).
5. Report: fill `dns_forged` (block list non-empty for the network, or the system answer to the
   M1 name forged), add `udp_clean_ok`, `doh_ok` (tri-state, 0 = unknown) to `report_in_t`,
   `report_build`, `report_fill`. No text fields.
6. `EV type=dohm …` (4.6); app.h format block; evline.
7. `config.c`: read `DohMeasure` (default 1).
8. `tests/doh_probe.c` (manual, not elevated, prints the 4.7 facts; loopback fake mode counts
   the request bytes received after an aborted send).
9. Fuzz: `tests/fuzz/fuzz_dnswire.c` + `targets.txt` entry (7.2).
10. Docs: README / BENIOKU paragraph 4.5, release notes, CLAUDE.md (keys `DohMeasure`, `du`,
   `dd`, `dm`; EV type; report fields).

**As built (note 2026-12-08, dev/v31).** The brief below was not followed file for file:
- the certificate name check is `dohm_cert_name_ok` in the pure `src/app/dohm.c/.h` (no
  `dohcert.c/.h`); its tests are in `tests/m1_test.c` against the 11 OpenSSL-made
  certificates embedded in `tests/dohcert_vectors.h` (no `tests/dohcert_test.c`, no `.der`
  files under `tests/data/`);
- the WinHTTP transport is `src/app/dohreq.c/.h` (`dohreq_post`, `dohreq_measure`), tested by
  `tests/dohreq_test.c` against a loopback HTTP server; the glue to the app (gates, ini,
  report, EV line) is `src/app/m1.c/.h`;
- crypt32 is loaded through `sysdll_crypt32()` (`sysdll.c/.h`); `tests/doh_probe.c` and
  `tests/fuzz/fuzz_dnswire.c` (with `src/app/dnswire.c`) exist as planned.
The unit-test list therefore gained `m1_test` and `dohreq_test` (39 tests on dev/v31).

**Files** (as planned).
- New: `src/app/dohm.c/.h`, `src/app/dohcert.c/.h`, `tests/m1_test.c`, `tests/dohcert_test.c`
  (+ fixed `.der` blobs under `tests/data/`), `tests/doh_probe.c`, `tests/fuzz/fuzz_dnswire.c`.
- Changed: `src/app/app.c` (two call sites, report_fill), `config.c`, `netgate.c/.h`
  (`m1_allowed`), `sysdll.c/.h`, `report.c/.h`, `evline.c`, `app.h`, `Makefile`,
  `.github/scripts/build-tests.sh`, README.md, docs/BENIOKU.txt, CLAUDE.md.

**Acceptance.**
- `m1_test`, `dohcert_test`, `report_test`, `evline_test` and every existing test pass on native,
  x64/x86 cross and the sanitizer jobs; x64 and x86 build warning-free.
- The fake-transport tests cover every `why` code; nothing is recorded on cancel.
- The CI "Check imports" step: the import table is unchanged (crypt32 only through `sysdll`).
- No DoH contact when:
  - `DohMeasure=0`;
  - phase is NG_PENDING or NG_MANAGED;
  - the override is on;
  - a captive/clock note is shown;
  - the last contact was within 24 h.

  Each is a unit test on the pure decision.
- With a wrong expected name, the loopback fake shows that the request was aborted before any
  request byte arrived (`doh_probe`). If that fails on a version, DoH contacts are disabled on
  that version.
- Grep of the log and report after an M1 run: no address and no `discord.com`; the EV line only
  has codes and numbers.
- Exe growth ≤ 20 KB (x64); no new thread lives beyond the measurement.
- Elevated check on the developer's line (owner's OK): one `EV type=dohm udp=2 cf=2 gg=2`, none
  on the next start the same day.

---

## 9. Open questions for the owner (with the default applied)

| # | Question | Default |
|---|---|---|
| Q1 | Threshold that un-defers the leg | ≥ 3 reports with `udp_clean_ok=no` and `doh_ok=yes` from ≥ 2 providers, or 1 from a network type you want to support |
| Q2 | KYK/dorm networks filter DNS themselves | No special case. The KYK block page (`wifi.kyk.gov.tr` answers) is recorded as a weak signal in the report (an enum flag next to `dns_forged`; no name in the report) |
| Q3 | A "force on" mode without the trigger | No (one switch: Otomatik / Kapalı) |
| Q4 | Quad9 | Dropped |
| Q5 | Drop private (RFC 1918) addresses in DoH answers? | No, deliver as the UDP clean leg does (plex.direct-style names) |
| Q6 | BTK "Güvenli İnternet" family profile | Today's behaviour, no detection; parental-control vendors on the machine exclude M1 and the leg (4.2, 5.1) |
| Q7 | Windows 7/8.1 verification | A friend runs `doh_probe`; "DoH off on 7/8.1" is acceptable if the `SENDING_REQUEST` path cannot be verified there |
| Q8 | A settings row for `DohMeasure` in 3.1.0? | No; ini key + README text (the UI is being redone in 3.0.0/3.1.0) |

---

## Appendix A - Sources (read 2026-12-06)

- [S1] Google Security Blog, "Google's Public DNS intercepted in Turkey", 2014-03-29 —
  https://security.googleblog.com/2014/03/googles-public-dns-intercepted-in-turkey.html (search summary)
- [S2] Internet Society, "Turkish ISPs Hijacking Traffic …", 2014-04 —
  https://www.internetsociety.org/blog/2014/04/turkish-isps-hijacking-traffic-this-is-how-an-internet-breaks/ ;
  RIPE Labs, E. Aben — https://labs.ripe.net/Members/emileaben/a-ripe-atlas-view-of-internet-meddling-in-turkey (search summary)
- [S3] Turkey Blocks, "New Cloudflare DNS service filtered in Turkey", 2018-04-02 —
  https://turkeyblocks.org/2018/04/02/new-cloudflare-dns-service-filtered-turkey/ (read)
- [S4] Microsoft Q&A, netsh encryption commands missing on Windows 10 22H2 (community answer) —
  https://learn.microsoft.com/answers/a/8270780 (search summary, unverified)
- [S5] Microsoft Learn, "Secure DNS Client over HTTPS (DoH)" —
  https://learn.microsoft.com/windows-server/networking/dns/doh-client-support (read)
- [S6] Microsoft Learn, `DNS_CUSTOM_SERVER` / `DNS_QUERY_REQUEST3` (build 22000) —
  https://learn.microsoft.com/en-us/windows/win32/api/windnsdef/ns-windnsdef-dns_custom_server ,
  https://learn.microsoft.com/en-us/windows/win32/api/windns/ns-windns-dns_query_request3 (search summary)
- [S7] RFC 8484 — https://www.rfc-editor.org/rfc/rfc8484 (from knowledge, not re-read)
- [S8] RFC 7858, RFC 9250 — https://www.rfc-editor.org/rfc/rfc7858 , https://www.rfc-editor.org/rfc/rfc9250 (from knowledge)
- [S9] OONI, "Measuring DoT/DoH Blocking Using OONI Probe" —
  https://ooni.org/post/2022-doh-dot-paper-dnsprivacy21/ (search summary: `https://1.1.1.1/dns-query`)
- [S10] CA/Browser Forum, IP addresses in certificates —
  https://cabforum.org/working-groups/server/guidance-ip-addresses-certificates (search summary: legacy
  implementations "mainly on Windows versions before 10" mishandle the iPAddress SAN form)
- [S11] Microsoft Learn, WinHTTP "Option flags" —
  https://learn.microsoft.com/en-us/windows/win32/winhttp/option-flags (read)
- [S12] Chromium, "DNS over HTTPS" — https://www.chromium.org/developers/dns-over-https/ (read)
- [S13] dotnet/runtime, `System.Net.Http.WinHttpHandler/.../WinHttpRequestCallback.cs`,
  `OnRequestSendingRequest` — https://source.dot.net/System.Net.Http.WinHttpHandler/System/Net/Http/WinHttpRequestCallback.cs.html
  (read: queries `WINHTTP_OPTION_SERVER_CERT_CONTEXT`, verifies chain + host name, on failure throws a
  secure-failure exception; the caller disposes the request handle, aborting the operation)

**Not confirmed** (`doh_probe` / M1 answer these):
1. whether Windows 7/8.1 expose the certificate in `SENDING_REQUEST`;
2. whether closing the handle there prevents every request byte;
3. the providers' SAN lists contain the DoH names;
4. Google's `https://8.8.8.8/dns-query` by IP literal (Cloudflare's is documented via OONI);
5. current Turkish blocking of DoH (no current OONI data found);
6. RFC 8467 block size (from memory);
7. the exact naming of anonymous pipes.

---

## Appendix B - Cut or deferred from revision 1 (reasoning kept)

**B.1 Option discussion (from revision 1).**
- **(a)** was preferred over doing DoH in the engine because the engine restarts on every
  scan trial. That would leave connections cold and pull WinHTTP and crypt32 into the engine.
- **(b)** DoT: own SSPI record loop (about 1 kLOC of elevated TLS code) and port 853, the easiest
  thing to drop. In 2018 DoT passed the Turkish filter [S3], but nothing says it still does.
- **(c)** Windows' DoH:
  - needs the adapter's DNS changed to a known provider [S5];
  - that change persists through crashes;
  - it breaks LAN, VPN and captive-portal names, or falls back "without any notification" [S5];
  - it blinds the engine.
- **(d)** TCP 53 is the intercepted port (W4); more UDP ports do not help 80/443-only networks.
- **(e1)** A loopback socket can be squatted by same-user code. It also needs reflected
  inbound injection.
- **(e2)** Windows 11 only, parsed records instead of wire bytes, fallback behaviour unknown,
  overridden by NRPT [S6].
- **(e3)** 300 KB-1 MB on a 1.16 MB exe (`GELISTIRME-PLANI-V3.md:181`).

**B.2 Revision 1 activation rule** ("learned block-page list non-empty or a `dns_poison` site
verdict"). Replaced in 5.1: true on every Turkish ISP, and block-page learning cannot succeed
where the UDP clean leg is blocked (`dnswire.c:189-195`, `probe.c:933-935`). See Appendix C, D-1.

**B.3 The fallback timer.** Revision 1 handed the question only to DoH and sent the UDP copy
after `clamp(2*srtt+40, 150, 450)` ms, with srtt in `S` frames, per-entry deadlines, a `dohlate`
counter and keep-warm queries. This bought integrity against on-path forging of the UDP copy
(W2). Cut because W2 is unobserved, and the timer added latency on cold connections, state, and
a new due-time source in `hold_releaser`.

**B.4 Four-state machine** (OFF / BOOTSTRAP / HEALTHY / DEGRADED with back-off 30 s, 2 min,
10 min, 30 min and windowed success rates). Replaced by "5 consecutive failures → off for 1 h on
this network".

**B.5 Quad9.** It filters malware domains (NXDOMAIN) [unconfirmed detail]. A third operator added
little; cut.

**B.6 `SecureDns=2`** (on without evidence). Cut: one switch.

**B.7 Own checksum function.** The engine uses `WinDivertHelperCalcChecksums` as everywhere
(`engine.c:372`, `417`). Packet synthesis tests check header fields, not checksums.

**B.8 TC fix (W5).** Revision 1 never handed a TC answer to the client. Deferred: rare, and the
leg itself is deferred.

**B.9 Revision 1 real-line plan M1-M6.** M1 there = `doh_probe`. M2 = self-test with
`sdns=up served>0`. M3 = 30 min browsing, banks `excluded>0`, no names in the log. M4 = TEST-NET
endpoints → off. M5 = LAN names. M6 = cost (WS ≤ +2 MB, exe ≤ +60 KB). Kept as L4's checklist,
on a network where the trigger holds.

**B.10 Own cache bounds** (if ever): ≤ 256 entries / 256 KB, TTL clamp [0, 300] s, negative
answers [0, 30] s, flushed on network or state change. Still "do not build".

**B.11 Connection identification by local port** (`WINHTTP_OPTION_CONNECTION_INFO`) to check
each new connection once. Replaced by the per-request check in `SENDING_REQUEST` (5.4).

---

## Appendix C - Dissent notes

**D-1 (finding F1, partly).** The conclusion stands: the new trigger is better, and block-page
learning indeed cannot succeed without clean answers (`dnswire.c:189-195`, `probe.c:933-935`).
But the citation of `diag.c:18` overstates it. A site test reaches `DIAG_DNS_POISON` when every
system answer is bogus (`f->sys_n > 0 && f->sys_bogus == f->sys_n`). `sys_bogus` comes from
`dnsw_bogus_ipv4` (`probe.c:1321`), which knows the Türk Telekom block pages built in
(`dnswire.c:94-97`), and that needs no clean answer at all. So on a network that blocks the UDP
clean leg and answers with a built-in block page, revision 1's rule *could* have fired through a
user's site test. It would fire only then, never on its own, and never for an ISP with another
block-page address. This does not change the decision.

**D-2 (finding F4).** No dissent on the requirement. Note only that the default DACL of an
elevated administrator token already restricts the existing pipes in practice. The finding is
about the *argument* in `engine.c:567-568`, and about not relying on defaults for a channel that
carries names. Agreed.

**D-3 (decision 4, the gate).** "Granted only for NET_OPEN" means the leg needs an explicit
network-kind run first. On the healthy path netkind never runs, and `netgate_t` keeps no last
verdict outside NG_PENDING/NG_MANAGED (`netgate.h:54-61`). 5.1 adds that run (source `sdns`).
The trigger already implies an unhealthy DNS path, so it costs no extra traffic on healthy
networks. This is a consequence of the decision, not a dissent; recorded so that L3 does not
discover it late.
