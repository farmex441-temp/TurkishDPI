# D1 - Encrypted DNS for TurkishDPI 3.1.0 (design, no code)

Date: 2026-12-06. Base: `fe701a1` (`dev/v3`). Package D1 of `docs/GELISTIRME-PLANI-V3.md`
(section 2.6, "Şifreli DNS (v3.1.0)"). This document decides *what* to build and in which
order; packages D2-D7 build it. Every claim about the code cites `file:line` at `fe701a1`.
Public facts carry a URL and the date read (all read 2026-12-06 unless noted).
"[unconfirmed]" marks what I could not confirm from a public source or the repo; each such
item is either a question for the spike (D2) or for the owner (section 8).

Contents: 1 Problem - 2 Options - 3 Recommendation - 4 Detailed design - 5 Threat model
delta - 6 Test plan - 7 Work packages - 8 Open questions - Appendix A sources.

---

## 1. Problem statement

### 1.1 What the program does with DNS today

- The engine diverts every outbound UDP 53 question and the answers to it
  (`src/engine/policy.c:100-112`). In hybrid mode (the default, `DnsHybrid=1`) it sends the
  question unchanged to the system resolver **and** a rewritten copy to one clean resolver on a
  non-standard UDP port (`src/engine/engine.c:351-376`). The first trustworthy answer wins
  (`src/engine/dns.c:515-581`).
- The clean resolvers are plain UDP on ports 1253 / 5353 / 443: Yandex, AdGuard unfiltered,
  OpenDNS (`src/app/presets.h:63-70`). The app measures all of them in parallel with two
  queries for `discord.com` each and keeps the fastest truthful one (`src/app/app.c:494-549`).
- The system resolver's answer is dropped when it is forged: an error rcode, a block-page
  address (built-in `195.175.254.2`, `2a01:358:4014:a00::3`, plus up to 30 learned per network),
  a bogon, or malformed (`src/engine/dns.c:73-82`, `200-226`). The clean answer is delivered
  as it is, any rcode, with no address check, except that its NXDOMAIN is held for a bounded
  time while the system resolver may still answer (`src/engine/dns.c:524-550`, `dns.h:90-131`).
- Payment protection learns bank addresses from DNS answers that the engine judged
  trustworthy (`src/engine/engine.c:431-433`, `src/engine/exclude.c:255-292`), but these
  addresses only count when the connection carries no name or an ECH public name. The visible
  SNI decides first (`src/engine/policy.c:154-161`).

### 1.2 What plain-DNS redirection cannot do (facts vs assumptions)

| # | Weakness of the plain UDP clean leg | Status |
|---|---|---|
| W1 | **Visible to the ISP.** Every question and answer of the clean leg crosses the ISP in clear text. | Fact, by construction. |
| W2 | **Forgeable by an on-path ISP.** An ISP can inject an answer from `77.88.8.8:1253` faster than Yandex. The forged-answer check only catches block-list addresses, bogons and error rcodes (`dns.c:200-226`), and it is not applied to the clean leg at all (`dns.c:524-550`). A forged answer that carries a plausible public address (a sinkhole outside the block list) is delivered. | Capability fact. No evidence that any Turkish ISP does it today. |
| W3 | **Blockable.** The leg depends on UDP to 6 known address:port pairs. An ISP or a network that allows only 53/80/443 (school, dorm, hotel) or blocks these resolvers' IPs breaks it. Then every blocked name fails, because the system leg is forged and nothing else answers. The research notes call this "fails silently" (`docs/arastirma/okul-aglari.md:67`). | Plausible. Not measured on any network. On the developer's Türk Telekom line the leg works: self-test PASS 3/3 (CLAUDE.md, Status v2.0.2). The clean RTTs were OpenDNS 42 ms and Yandex 96 ms (CLAUDE.md, "Verified on the developer's network"). |
| W4 | **Port 53 interception is real in Turkey and has been since at least 2014.** In March 2014 Turkish ISPs announced a /32 route for Google Public DNS and ran servers that pretended to be 8.8.8.8 [S1, S2]. In April 2018 queries for blocked names sent to the then-new 1.1.1.1 on UDP 53 were "silently dropped", the same as for 8.8.8.8 and Quad9, while DNS-over-TLS to 1.1.1.1 was **not** affected [S3]. | Fact (historic). This is why the clean leg already avoids port 53 (`presets.h:55`). Encrypted DNS does not add anything here: the alternate port solves it today. |
| W5 | **Truncated answers.** When the clean answer has the TC bit set, the client retries over TCP 53 to the *asked* resolver (the ISP). TCP 53 is not diverted (`policy.c:103`), so that retry is poisoned. | Code fact. Rare for A/AAAA records. Encrypted DNS can fix it only if the stub never forwards TC (section 4.6). |
| W6 | **Privacy.** In hybrid mode the system resolver (the ISP) is asked every question anyway (`engine.c:368`). | Fact. **Encrypted DNS in hybrid mode hides nothing from the ISP's resolver.** It hides only the clean leg's copy, and the ISP sees the same names in SNI. |

### 1.3 What encrypted DNS would actually add for a user in Turkey

- **Availability (W3):** it uses TCP 443 to resolvers that host big services, which is the
  hardest kind of traffic to block. With an IP-literal URL (section 4.4) there is no SNI to filter.
  The only remaining handle for a blocker is the resolver's IP address. Gain: large on networks
  that block the UDP alternate ports. Zero on Türk Telekom today, where the UDP leg works.
- **Integrity (W2):** answers are authenticated by TLS, so an on-path injector can no longer
  forge them. Gain: insurance, because injection has not been observed.
- **W5:** fixable as part of the design (the stub never hands a TC answer to the client).
- **Privacy:** none in the default hybrid mode (W6). It would need hybrid off, which breaks LAN,
  VPN and split-DNS names and is not proposed.

**Honest summary.** On the one measured ISP, encrypted DNS changes nothing that a user can see
today. It is insurance against an ISP that blocks or forges the alternate-port leg, and it
helps on networks that allow only web ports. Users report such networks: KYK dorms, where "a
local encrypted-DNS proxy solved that user's DNS block" (`docs/arastirma/okul-aglari.md:40`, a
user report). That is why the recommendation in section 3 is staged and has a measurement gate
before it becomes the default.

---

## 2. Options

### 2.1 Comparison

Legend: **Cov** = Windows coverage. **Size** = exe growth estimate. **Lat** = added latency per
blocked-name lookup compared with today's UDP leg. Ratings: ++ good, + acceptable, - weak, -- disqualifying.

| | (a) DoH via WinHTTP, engine leg over a private pipe | (b) DoT via own Schannel (SSPI) client | (c) Windows' own DoH (netsh / registry / Settings) | (d) Harden plain UDP only | (e1) Local loopback stub socket | (e2) `DnsQueryEx` + `DNS_CUSTOM_SERVER` (Win11) | (e3) Bundled TLS/QUIC lib (DoQ, DNSCrypt, own DoH) |
|---|---|---|---|---|---|---|---|
| Cov | ++ 7 SP1-11 (TLS 1.2 on 7 needs KB3140245, already handled by `sysdll_winhttp_tls`, `src/app/sysdll.c:90-104`) | ++ 7-11 | -- Win11 / Server 2022 only [S4, S5] | ++ all | ++ all | -- build 22000+ only [S6] | + all, but at a high cost |
| Blockability | + 443, IP-literal = no SNI. Blockable by resolver IP only | - port 853 is trivially blockable, and the 2018 Turkish filter already ran "additional TCP filtering" [S3] | + 443 | -- unchanged | as (a) | as (a) | DoQ: UDP 853 is easy to block |
| Integrity (W2) | ++ | ++ | ++ | -- | ++ | ++ | ++ |
| Footprint | + about 1.5-2 kLOC C, +30-50 KB exe [estimate], about +1-2 MB working set, no new DLL (WinHTTP and crypt32 are already loaded at run time) | - about 2.5 kLOC: TLS record loop, renegotiation, close_notify, own cert check. Hard elevated code | ++ 0 code, but **persistent system settings** | ++ less than 200 LOC | + like (a) plus a socket server | + small, plus a new wire **encoder** from `DNS_RECORD` | -- 300 KB-1 MB, licences, a second TLS stack to patch, AV heuristics |
| New attack surface | pure frame parser in the engine, DoH response validator in the app; HTTP itself is parsed by Windows | own TLS state machine in an elevated process | none of ours, but we would change the user's DNS | none | **a listening socket**: an unprivileged same-user process can squat the port or query it (threat model, CLAUDE.md "Conventions") | `DNS_RECORD` → wire encoder | a whole library |
| Fit with hybrid race | ++ becomes the clean leg; race code reused | ++ same | -- the engine sees no UDP 53 any more, so the race and payment learning go blind | ++ unchanged | + | + | + |
| LAN names, captive portal, managed gate | ++ system leg unchanged; DoH runs only inside the engine path, which the gate stops | ++ | -- replaces the system resolver: LAN/VPN/split DNS and portal detection break unless "fallback" is allowed, which is silent [S5] | ++ | ++ | + | ++ |
| Payment learning | ++ the engine sees the answers it injects | ++ | -- blind | ++ | ++ | ++ | ++ |
| Lat (warm / cold) | about 0 / +2-3 RTT (TCP + TLS) [estimate; D2 measures] | about 0 / +2-3 RTT | about 0 / +2-3 RTT | 0 | as (a) | unknown | as (a) |
| Testability without a line | ++ wire, frames and state are pure; WinHTTP runs against a loopback HTTPS fake (probe_loop pattern) | + the TLS loop is not pure | - | ++ | + | - Win11 machines only | - |
| Work (agent-days, impl.) | about 11 | about 15 | about 3, and rejected | about 2 | about 12 | about 8 | about 20+ |

### 2.2 Discussion

**(a) DoH through WinHTTP in the app, handed to the engine over a private pipe.** Packet by packet:
the client's UDP question to the system resolver is diverted (unchanged filter). The engine
passes it to the system resolver (hybrid). Instead of rewriting a copy to the UDP clean resolver,
it writes a question frame to the app over an anonymous pipe. The app sends an HTTP/1.1 POST
`application/dns-message` [S7] to `https://1.1.1.1/dns-query` on a kept-alive TLS connection,
validates the response, and writes an answer frame back. The engine builds the UDP answer packet
from the stored question header and gives it to the same race logic that judges a clean answer
today. If no answer frame arrives in time, the engine sends the old UDP clean copy for that
question (automatic fallback).
- The DoH connection's own ClientHello goes to 443 and therefore passes through the engine's
  ClientHello clause (`policy.c:83-94`), where the active preset's desync is applied. That would
  protect it if it carried a filtered SNI. It carries none, because of the IP literal.
- Bootstrap needs no DNS: the endpoints are IP literals.
- Failure modes and how the design reacts:
  - resolver IP blocked → connection timeout → next endpoint, then DEGRADED (today's leg);
  - fake resolver (BGP hijack as in 2014 [S1]) → certificate check fails → never trusted;
  - captive portal / wrong clock → TLS fails → DEGRADED, and the netkind gate (`netkind.c:122-133`)
    normally stops the engine anyway;
  - explicit proxy → direct 443 fails (requests go without a proxy, like every probe:
    `probe.c:461-463`) → DEGRADED, and MANAGED_PROXY stops everything;
  - IPv6-only / NAT64 networks → see 4.11.
- Why the app and not the engine: the engine is restarted on every scan trial and preset change
  (`engine_proc.c`). A DoH connection inside it would be cold after every restart, and the
  engine would gain WinHTTP, crypt32 and a certificate policy. In the app, the connection
  survives engine restarts and reuses the certificate code (`probe.c:280-370`) that the netkind
  gate already uses.

**(b) DoT over SSPI/Schannel.** No HTTP is involved (2-byte length framing [S8]), and the
program controls SNI and the target address fully. It loses on two counts. First, port 853 is a
dedicated DNS port and the easiest thing for a filter to drop (in 2018 DoT passed the Turkish
DNS filter [S3], but nothing says it still does). Second, the program would carry its own TLS
record loop (`InitializeSecurityContext` / `EncryptMessage` / `DecryptMessage`, partial records,
renegotiation, close) in an elevated process. That is about 1 kLOC of the riskiest kind of C.
WinHTTP gives the same TLS stack (Schannel) without that code.

**(c) Windows' own DoH.** Supported only on Windows 11 and Server 2022. Windows 10 22H2 lacks
the netsh commands [S4, S5]. It works only if the adapter's DNS server is changed to a known DoH
server: Cloudflare, Google or Quad9 [S5]. That is a persistent system change. It must be undone
on exit, on crash (impossible to guarantee: power loss, kill, BSOD) and on uninstall. It replaces
the network's resolver, so LAN names, VPN split DNS and captive-portal login break, unless
"encrypted preferred, unencrypted allowed" is used, which falls back "without any
notification" [S5]. It also blinds the engine: no UDP 53 any more, so no race and no payment
learning. **Rejected.** It can be mentioned in the README as something a user may configure
themselves.

**(d) Harden only the UDP path.** TCP 53 fallback is useless: port 53 is the intercepted port
(W4). More resolvers and ports help only against a blocker that lists specific address:port
pairs, and they help nobody on 80/443-only networks. W2 is unchanged. Worth keeping as small
items: the report fields (4.10) and the W5 fix are part of the recommended design anyway.
**Not sufficient alone.**

**(e1) A local stub on a loopback socket** (the engine redirects queries to `127.0.0.1:N` where
the app listens). WinDivert cannot simply send an outbound packet to loopback. The usual trick is
to reflect it as inbound to the local address, which needs extra filter clauses for the reply
path. The real problem is the socket itself. A same-user unprivileged process can bind the port
first or race it, and then it receives every DNS question of the machine and answers them. That
is exactly the attacker of our threat model (CLAUDE.md, "Elevated code must not trust …").
`SO_EXCLUSIVEADDRUSE` and checks narrow the risk but do not remove the class. The anonymous pipe
in (a) has no name and cannot be opened by anyone else (`engine.c:562-570` already relies on
this). **Rejected.**

**(e2) `DnsQueryEx` with `DNS_QUERY_REQUEST3` / `DNS_CUSTOM_SERVER_TYPE_DOH`.** Windows'
resolver does the DoH per query, with no system setting changed. It requires build 22000 or later
[S6], so Windows 7/8.1/10 get nothing. It returns parsed `DNS_RECORD` lists, not wire bytes, so a
new encoder would be needed. Its behaviour on DoH failure (silent UDP fallback?) is
[unconfirmed], and NRPT rules override it [S6]. **Rejected for 3.1.0.** It could become an
alternative transport for Windows 11 later if WinHTTP shows a problem there.

**(e3) Bundled libraries** (DoQ needs QUIC; DNSCrypt needs X25519 and XSalsa20, which BCrypt
does not provide; an own TLS stack for SNI or ECH control). Each adds 300 KB-1 MB to a 1.16 MB
exe (plan section 3, `GELISTIRME-PLANI-V3.md:181`), a second TLS stack to patch, and new AV
heuristics. The plan's values and option (a) make this unnecessary. **Rejected.** No case was
found where (a) fails and (e3) succeeds that is worth that cost.

---

## 3. Recommendation

**Build (a): DoH over WinHTTP in the app as the clean leg of the existing hybrid race, handed to
the engine over a dedicated private pipe, with automatic per-question and per-network fallback to
today's UDP leg. Stage it:**

1. **3.1.0-a (D2-D5, inert by default):** spike and measurement tool, pure wire/frame code, the
   engine leg behind `--dns-doh` (off = byte-identical to today), the app client, state machine,
   measurement, log/EV/report. Default `SecureDns=0`.
2. **3.1.0-b (D6-D7):** UI row and docs. The default becomes `SecureDns=1` ("Otomatik") only if
   the real-line gate (6.3) passes. If it does not, 3.1.0 ships with the option off and visible
   as "deneysel", or the branch is held. That is the owner's call (Q1).

Why the others lose: (c) changes system settings and breaks LAN/portal names; (b) means own TLS
code on a blockable port; (e1) adds a squattable socket; (e2) is Windows 11 only; (e3) means
bundled crypto; (d) does not address W2 or W3.

Biggest risk: **the gain is not measurable on the developer's line** (section 1.3). The value
rests on networks nobody here can test (other ISPs, KYK, mobile), and on Windows 7/8.1
certificate behaviour for IP-literal endpoints (4.4, Q-spike 1). The staging keeps a failure
cheap: nothing changes for users until the gate passes.

### Do not build

- Windows' own DoH configuration, or any change to adapter DNS, hosts file, NRPT or registry DNS settings.
- DoT, DoQ, DNSCrypt, ODoH; any bundled TLS / HTTP / QUIC / crypto library.
- A listening socket of any kind (loopback stub, local DoH proxy for browsers).
- An own DNS cache in the first version (4.7).
- A user-editable resolver URL or address (new elevated input surface; revisit later).
- Rotation through little-known DoH endpoints to dodge blocks: the plan forbids it (`GELISTIRME-PLANI-V3.md:105`).
- A strict "encrypted only" mode that fails resolution instead of falling back.
- DNSSEC validation, ECH/HTTPS-record synthesis, rewriting of answers (TTLs, addresses).
- Encrypted DNS on a managed, captive or clock-wrong network, or with the engine stopped.
- DoH GET with base64url (POST needs no encoder). HTTP/2-only code paths.

---

## 4. Detailed design of the recommended option

### 4.1 Components

| Component | Where | Pure? | What |
|---|---|---|---|
| `dohwire.c/.h` | `src/app/` | pure | builds the DoH query (any qtype, id 0, RD, CD/DO copied, EDNS padding); validates the response; fits it to the client's size limit; block-list check |
| `dohipc.c/.h` | `src/engine/` (linked into both roles; the exe is one binary) | pure | frame format and parser for both directions; engine pending table; synthesis of the answer packet (IPv4/IPv6 + UDP, own checksum function) |
| `dns.c` additions | `src/engine/` | pure | the clean-leg verdict refactored into one function used for UDP and DoH answers; a leg flag per entry; fallback due times |
| engine glue | `src/engine/engine.c` | Win32 | `--dns-doh` option, frame writer thread, frame reader thread, fallback timer (in the existing `hold_releaser` loop, `engine.c:302-319`), STATS counters |
| `sdns.c/.h` | `src/app/` | pure | state machine, health window, back-off, activation rule, resolver choice |
| `dohsvc.c/.h` | `src/app/` | Win32 | WinHTTP session, workers, certificate checks, measurement, engine pipe I/O |
| spawn change | `src/app/engine_proc.c` | Win32 | second anonymous pipe pair, handed over in the existing handle list (`engine_proc.c:382-431`) |
| UI / ini / EV / report | `ui*.c`, `config.c`, `evline.c`, `report.c`, `app.c` | mixed | one settings row, one details line, keys, codes |

### 4.2 Data flow

```
 program ──UDP q──► [WinDivert: outbound udp.DstPort==53]  (filter unchanged, policy.c:103)
                         │
                   engine dns_outbound (engine.c:351)
                         ├─ pass original to the system resolver   (hybrid, unchanged)
                         ├─ dns_handle_outgoing(...) entry         (dns.c:465, unchanged)
                         └─ DoH leg on?  ──yes──► pending[seq] = {IP+UDP header, WINDIVERT_ADDRESS,
                                         │                       client txid, qname bytes, due}
                                         │        frame Q(seq, flags, qtype, qclass, qname) ─► pipe ─┐
                                         └─no───► rewrite to the UDP clean resolver (today)         │
                                                                                                     ▼
 app dohsvc reader ◄────────────────────────────────────────────────────────────────── private pipe
   └► queue (≤128) ─► worker (≤4) ─► WinHTTP POST https://<ip>/dns-query (keep-alive, no proxy)
        └► WinHTTP checks: chain trust + dates (+ name on Win10+, see 4.4)
        └► own checks: cert name == endpoint's DoH name; status 200; Content-Type; body ≤ 4096
        └► dohwire_check_response (question echo, sections, rcode, TC=0)
        └► dohwire_fit (client EDNS size / no OPT) ; block-list check
        └► frame A(seq, flags{trusted_root}, answer) ─► pipe ─┐
                                                              ▼
 engine frame reader ─► dohipc_take(seq) ─► synthesize UDP answer (src = asked resolver:53,
        dst = client), txid := client txid, qname bytes := client's (0x20 case kept)
        └► dns_handle_clean_answer(entry, DOH) ─► REWRITE / HOLD / DROP  (same rules as dns.c:524-550)
        └► payment learning if trusted_root && !dns_answer_is_forged (engine.c:433 rule)
        └► WinDivertSend (inbound, original IfIdx)

 fallback timer (hold_releaser thread): pending[seq] due and unanswered ─► send the UDP clean copy
        (exactly today's rewrite); a later A frame for it ─► DROP (entry answered) ; counter dohfb
```

### 4.3 Engine ↔ app channel

- **A second anonymous pipe pair**, not the stdout/stdin pipes. Stdout lines are copied into the
  log (`engine_proc.c:133-136`) with a 514-byte line buffer that splits long lines
  (`engine_proc.c:119-129`). Question frames carry names and must never be able to reach the log.
  Stdout is also written with `printf` from several threads. A separate binary pipe makes "names
  never logged" true by construction.
- Handed over through the existing `PROC_THREAD_ATTRIBUTE_HANDLE_LIST` (`engine_proc.c:382-431`),
  so the list grows from 2 to 4 handles. The handle values are passed as
  `--dns-doh <in>,<out>`. The engine checks `GetFileType == FILE_TYPE_PIPE` for both and
  otherwise prints `DoH leg: unavailable (no pipe)` and runs as today. No name, so no other
  process can open the pipe; both ends live only in elevated processes of ours.
- **Frames** (little-endian, fixed header 8 bytes): `u16 len` (whole frame, ≤ 1400), `u8 type`,
  `u8 flags`, `u32 seq`, then a body.
  - `Q` (engine→app): `u16 qtype, u16 qclass, u16 client_edns_size (0 = no OPT)`, flags
    `{v6, do, cd}`, `u8 qname_len`, qname in uncompressed wire form (≤ 255, validated by the
    engine with the name rules of `dns.c:130-139`).
  - `A` (app→engine): flags `{trusted_root}`, the answer message (≤ 1232).
  - `S` (app→engine): state, flags `{on}`, `u16 srtt_ms`. Sent after every engine start
    ("Filter activated") and on every state change. **The engine starts with the DoH leg off**
    until `S on` arrives, so a fresh engine behaves exactly like today.
- The engine sends only questions with QDCOUNT=1, opcode QUERY, class IN, and a parseable name.
  Anything else takes today's UDP path.
- Bounds: engine pending table 256 slots (oldest replaced, counted as `dohfb`); engine frame
  queue to the app 64 entries (full → UDP path at once); app queue 128 (full → no answer, and
  the engine falls back on its timer). Writes never block the packet loop: the loop only enqueues,
  a writer thread does `WriteFile`. The reader thread does blocking `ReadFile` into a 2 KB buffer
  and parses frames with `dohipc_parse` (pure; any malformed frame → close the leg: `S off`
  locally, log `DoH leg: bad frame`, UDP from then on).

### 4.4 Resolver endpoints, bootstrap and certificate checks

Fixed list, embedded as address + DoH name. These are the three providers Windows itself ships
as "known DoH servers" [S5], all big anycast operators:

| # | Address (v4) | DoH name checked in the certificate | Notes |
|---|---|---|---|
| 0 | 1.1.1.1 | cloudflare-dns.com | `https://1.1.1.1/dns-query` is a documented endpoint (OONI tests it by that URL [S9]) |
| 1 | 1.0.0.1 | cloudflare-dns.com | |
| 2 | 8.8.8.8 | dns.google | 2014 BGP hijack target in Turkey [S1]: the certificate check is what makes this safe |
| 3 | 8.8.4.4 | dns.google | |
| 4 | 9.9.9.9 | dns.quad9.net | Quad9 blocks malware domains (it returns NXDOMAIN for them) [unconfirmed detail]; ordered last; Q4 |
| 5 | 149.112.112.112 | dns.quad9.net | |

IPv6 literals (`2606:4700:4700::1111`, `2001:4860:4860::8888`, `2620:fe::fe`) are used only
when the machine has no IPv4 default route (4.11).

**Bootstrap:** none needed, because the URL host is the IP literal. The DoH connection never
causes a DNS lookup, so it cannot loop through the engine.

**Certificate checking (the delicate part):**
- WinHTTP always checks chain trust and dates. `SECURITY_FLAG_IGNORE_UNKNOWN_CA` and
  `IGNORE_CERT_DATE_INVALID` are **never** set.
- An IP-literal host makes Schannel match the certificate's iPAddress SAN entries. The CA/Browser
  Forum notes that some legacy implementations, "mainly on Windows versions before 10", cannot
  handle the iPAddress form [S10]. So:
  - **Windows 10+:** default WinHTTP checks, no ignore flag (to be confirmed by D2: Q-spike 1).
  - **Windows 7/8.1** (or wherever D2 shows a failure): `SECURITY_FLAG_IGNORE_CERT_CN_INVALID`
    only [S11]. Then, **before the response body is used**, the app reads
    `WINHTTP_OPTION_SERVER_CERT_CONTEXT` [S11], builds the chain, and runs
    `CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL)` with `pwszServerName` = the
    endpoint's DoH name. Residual risk: the *question* has already been sent when the name is
    checked. An attacker who hijacks the resolver IP and holds any publicly trusted certificate
    learns that one question, and the answer is rejected. The ISP sees every name through the
    system leg anyway (W6). D2 checks whether the certificate is readable in the
    `SENDING_REQUEST` callback so the request can be aborted earlier (Q-spike 3).
  - **Always** (all versions), the app also checks the name with the same policy call, so one
    code path decides. That costs one chain build per *new connection*, identified by the local
    port from `WINHTTP_OPTION_CONNECTION_INFO` [unconfirmed availability on 7: D2], not per
    request.
- **Root program:** the chain's root is classified with the existing code (`probe.c:280-370`:
  Microsoft root list / local AV / foreign). The `A` frame carries `trusted_root=1` only for a
  Microsoft-root-program root. Payment learning needs it (plan 2.6). A local-AV root (HTTPS
  scanning) still lets DoH work, but answers do not feed payment learning.

### 4.5 State machine (app, pure in `sdns.c`)

```
           setting off / gate disallows / engine stopped / no evidence
   ┌──────────────────────────────────────────────────────────────────────┐
   ▼                                                                      │
  OFF ──(network known, evidence, gate ok, engine running)──► BOOTSTRAP ──┤
                                                               │  measure all 6 endpoints in
                                                               │  parallel, 4 s total deadline
                                          none valid ◄─────────┤
                                               │               └─ ≥1 valid ─► HEALTHY (S on)
                                               ▼                                 │
                                          DEGRADED (S off) ◄── 3 consecutive failures, or
                                               │               < 70% success over ≥ 10 requests
                                               │               in 60 s, or 2 different endpoints
                                               │               failed a trust/name check
                                               │  retry after 30 s, 2 min, 10 min, then every 30 min;
                                               │  at once on network change / resume
                                               └──────────► BOOTSTRAP
   In HEALTHY: one endpoint fails (connect, TLS, HTTP ≠ 200, malformed) → next endpoint in measured
   order, without leaving HEALTHY; a trust/name failure moves that endpoint to the end of the list
   for this network.
```

- **Activation ("Otomatik", `SecureDns=1`)** needs all of:
  - the engine is running with hybrid DNS (`DnsHybrid=1`);
  - the gate allows it: a new bit `NK_ALLOW_SECURE_DNS` (0x10) next to `netkind.h:164-168`,
    granted only by the default branch of `netkind_allowed` (`netkind.c:130-131`). Never for
    MANAGED_*, CAPTIVE or CLOCK;
  - **evidence of poisoning on this network:** a non-empty learned block-page list for the
    network (`[net_<id>] b0..b7`) or a `dns_poison` site verdict in this session. That is plan
    2.6's rule. The canary-name veto was dropped in the plan for good reasons
    (`GELISTIRME-PLANI-V3.md:316`).
- `SecureDns=2` ("Açık") skips only the evidence rule; the gate still applies (Q3).
- **Every transition is logged** (4.9). The fallback is automatic and never silent: it shows in
  Ayrıntılar and in the EV/report. This reconciles plan 2.6 ("sessizce düz DNS'e düşülmez") with
  "fallback must be automatic".

### 4.6 Wire format handling

- **Query (app, `dohwire_build_query`):** a header with id 0 (RFC 8484 recommends id 0 [S7]),
  RD=1, CD as the client sent it. One question: the client's qname lower-cased, qtype, qclass.
  One OPT RR: UDP size 1232, DO bit as the client sent it, and a Padding option (RFC 7830) so the
  message length is a multiple of 128 (RFC 8467's recommended query block [unconfirmed exact
  figure, from memory]). Nothing else from the client's message is copied: no ECS, cookies or
  other options. Today's `dnsw_build_query` is A-only (`src/app/dnswire.h:15-18`). The new
  builder is a separate function; the existing one stays for the probes.
- **Response (`dohwire_check_response`):** QR=1, opcode 0, TC=0 (a DoH answer must not be
  truncated), id 0; QDCOUNT=1 and the question equals ours, name case-insensitively. Every RR of
  all four sections parses: names with backward-only pointers, at most 16 jumps, ≤ 255 bytes, as
  `dnsw_read_name` already does (`dnswire.h:26-30`). RDLENGTH stays within the message; at most
  one OPT; trailing bytes are rejected. Total ≤ 4096 bytes (read cap 4097, so oversize is
  detected).
  - rcode NOERROR or NXDOMAIN → usable.
  - SERVFAIL / REFUSED / others → "no answer from DoH" for this question. The engine falls back
    to UDP. This counts as a per-question failure, not an endpoint health failure, unless more
    than 50% of a window are SERVFAIL.
  - Malformed → endpoint failure (and counted as forged, CLAUDE.md "malformed = forged").
- **Block-list check:** an A/AAAA record equal to a known block-page address (built-in + learned,
  the same list the app passes as `--dns-block-ip`) → the answer is dropped, and the endpoint is
  marked `filtered` and moved to the end of the list. A filtered public resolver must not be used.
  Private addresses are **not** rejected: today's clean leg delivers them on purpose (plex.direct,
  `dns.c:525-532`). This keeps the plan's "every answer passes the forged-answer check"
  (`GELISTIRME-PLANI-V3.md:153`) for block pages, error rcodes and malformed messages; Q5 asks
  the owner about bogons.
- **Fit to the client (`dohwire_fit`):** if the client sent no OPT, every OPT is removed and the
  limit is 512. Otherwise the limit is `max(512, min(client_size, 1232))`. If the answer is too
  big, the additional records go first (except OPT), then the authority section. If it still does
  not fit, **no answer** is returned, and the engine's UDP fallback handles it as today. A TC answer
  is never produced: this closes W5 for the DoH leg.
- **Engine side:** the pending entry keeps the client's txid and the exact qname bytes. The answer
  gets the client's txid, and its question name bytes are replaced by the client's (same length,
  as checked by the app: only case can differ). The IP/UDP header is built from the stored
  question header with addresses and ports swapped and lengths set. The checksums come from a
  pure function in `dohipc.c` (unit tested), then `WinDivertHelperCalcChecksums` as today
  (`engine.c:417`).
- **Reuse:** `dns.c`'s clean-answer branch (`dns.c:524-550`) becomes
  `static int clean_answer(dns_entry *e, data, len, now, ci)`, used by the UDP path and the new
  `dns_handle_doh_answer(local_ip, local_port, txid, data, len, ci, v6, now)`. NXDOMAIN hold,
  silence accounting and "first clean answer wins, later ones DROP" behave identically for both
  legs. The system leg is untouched.

### 4.7 Cache rules

**No own cache in 3.1.0.** Windows' DNS Client service already caches every answer the engine
delivers, honouring TTLs. A second cache in the app would add memory (up to about 300 KB for 256
answers), a staleness surface and poisoning questions, and it would gain only repeated questions
within one TTL, which the Windows cache already absorbs. TTLs pass through unchanged. If D7 shows
many identical questions per second (e.g. A + AAAA + HTTPS bursts from several processes), add
one in a later version with these bounds, written down now so it is not reinvented:
- at most 256 entries and 256 KB in total;
- key (qname lower, qtype, qclass, DO, CD);
- TTL clamp [0, 300] s, negative answers (NXDOMAIN/NODATA) [0, 30] s (RFC 2308 SOA-minimum
  bounded);
- flushed on network change and on any state change.

### 4.8 Timeouts and deadlines

| What | Value | Why |
|---|---|---|
| Engine: wait for an `A` frame before the UDP fallback | `clamp(2*srtt + 40, 150, 450)` ms, srtt from the last `S` frame; 300 ms when unknown | Warm DoH ≈ 1 RTT; a cold connection (TCP + TLS 1.2 = 3 RTT + request) often misses this, and then UDP answers. The loss is ≤ 450 ms once per idle period |
| App: new connection (TCP + TLS) | 1500 ms | the same order as the probes |
| App: request on a warm connection | 1000 ms | |
| App: whole question, including retries on the next endpoint | 1800 ms, then dropped (the engine fell back long ago) | bounded |
| App: measurement round | 4000 ms total, all 6 endpoints in parallel, 1 cold + 1 warm query each, `discord.com` A (the same name `pick_dns` uses, `app.c:501`) | |
| Keep warm | while questions arrive (≥ 1 in the last 5 min) and the connection is idle for 45 s: one `A` query for a fixed public name (`example.com`) to the current endpoint | prevents a cold first lookup after short pauses; server idle timeouts [unconfirmed, D2 measures] |
| Engine pending entry lifetime | 6000 ms (`DNS_TTL_MS`, `dns.c:21`) | the same as the question table |

Every WinHTTP call sets `WinHttpSetTimeouts` from the remaining deadline, as `req_run` does
(`probe.c:451-466`), and is bounded by the cancel event pattern (`probe.c:90-96`).

### 4.9 Settings, UI text, log and EV lines

- **ini:** `[TurkishDPI] SecureDns=0|1|2` (0 off, 1 automatic, 2 on; the default depends on the
  release gate, Q1). `[net_<id>] sd=<endpoint index + 1>` is the last good endpoint for a fast
  start, and `sdt=<seconds since 1601>` is the last time DoH failed completely, which suppresses
  BOOTSTRAP for 1 h on this network unless the user changes the setting. Both are written only
  when `NK_ALLOW_LEARN` is set.
- **Ayarlar, one row** (Turkish, plan wording rules: "DNS" is acceptable on the settings page,
  not on the home screen):
  - Row: **"Şifreli DNS"**, values *Otomatik* / *Açık* / *Kapalı*.
  - Caption: *"Engelli adresleri sorarken şifreli bağlantı kullanır. Ağ izin vermezse eski
    yönteme kendiliğinden döner."*
- **Ayrıntılar, DNS line** (extends today's "{name} · {ms} ms"):
  - *"Cloudflare · şifreli · 18 ms"*
  - *"Yandex · şifresiz (şifreli DNS bu ağda çalışmadı)"*
  - *"Yandex · şifresiz (şifreli DNS kapalı)"*
  - On a managed network the existing "Bu ağda kapalı" state covers it; no extra text.
- **Log lines** (codes only, never names or addresses of queried sites; endpoint index only):
  - `sdns: state=<off|boot|up|degraded> ep=<i> ms=<n> why=<code>`
  - engine: `DoH leg: on|off|paused (<n> fallbacks)`, `DoH leg: bad frame`, `DoH leg: unavailable (<why>)`.
- **EV line** (new type, appended to the app.h format block, `app.h:41-65`):
  `EV type=sdns act=<boot|up|down|retry|off> ep=<i> ms=<n> cold=<n> why=<connect|timeout|trust|name|date|http|malformed|filtered|servfail|none> ok=<n> fail=<n> fb=<n>`.
- **STATS** (engine, appended after the existing fields, so the app's 5-field `sscanf` at
  `engine_proc.c:140` is unaffected): `doh=<answers injected> dohfb=<fallbacks> dohlate=<late
  dropped> dohbad=<bad frames>`.

### 4.10 Diagnostic report

New enum/number fields in `report_in_t` (no text, following the report.h rules in CLAUDE.md):
- `sdns_setting` (off / auto / on);
- `sdns_state` (off / no_evidence / gated / healthy / degraded);
- `sdns_ep` (index + 1);
- `sdns_ms` (bucket);
- `sdns_why` (code);
- `sdns_fb_pct` (bucket);
- `sdns_trusted_root` (tri);
- `udp_clean_ok` (tri: did the UDP clean leg answer the last measurement).

It also fills `dns_forged`, which `report_fill` leaves 0 today (CLAUDE.md, "Diagnostic report"),
from the block-list learning result. This is the data that answers "on which networks does the
UDP leg fail?" from friends' reports.

### 4.11 Interactions

- **Hybrid DNS:** the DoH leg is only the clean leg. The system leg, the forged check, the LAN
  exception (`dns.c:551-578`) and the NXDOMAIN hold are unchanged.
- **Non-hybrid redirect mode** (`DnsHybrid=0`): the DoH leg is not used in 3.1.0. It would be the
  only mode with a privacy gain (W6), but it breaks LAN names. Revisit only if the owner asks.
- **LAN names:** resolved by the system leg as today. A DoH NXDOMAIN is held exactly like a UDP
  one.
- **Captive portal, clock, proxy, managed network:** the gate bit (4.5) keeps the leg off; if
  it was on, the TLS failure leads to DEGRADED within 3 questions.
- **Payment protection:** unchanged precedence (SNI first, `policy.c:154-161`). Learning continues
  from every answer the engine injects, if `trusted_root` and not forged. That matters more as ECH
  spreads, because then learned addresses are all that is left (`policy.c:136-160`). **Browsers
  with their own DoH** (Chrome/Edge custom Secure DNS, Firefox TRR) bypass the engine completely,
  so neither leg sees their names. That is the known S6 gap (`docs/SECURITY-REVIEW.md:28`),
  unchanged. Chrome's automatic mode only upgrades providers on its own list, so it stays on the
  system resolver for an ISP resolver [S12, inference]. Firefox's default-on regions are
  [unconfirmed] for Turkey.
- **IPv6:** questions over IPv6 get IPv6 answer packets (the pending entry stores the v6 header).
  The DoH transport uses IPv4 endpoints, or IPv6 literals when there is no IPv4 route. On
  NAT64/DNS64 networks a public resolver does not synthesise AAAA. Today's UDP leg has the same
  problem, and the system leg answers first in most cases. The leg is therefore off when the
  machine has no IPv4 default route (`route_up` exists for v4).
- **tlsrec presets:** the DoH connection's sequence numbers are translated by the engine. An
  engine restart mid-connection breaks it (as for any browser connection). The worker retries
  once on a new connection.
- **Self-test:** adds `SELFTEST sdns=<state> served=<n> fb=<n>`. With `SecureDns` on, PASS needs
  `served > 0` and a fallback rate under 10%.

### 4.12 Privacy statement (for README / BENIOKU)

- The chosen DoH provider (Cloudflare, Google or Quad9) sees the names this computer looks up
  while the leg is on, and the computer's public address. That is the same set of names the UDP
  clean resolver (Yandex/AdGuard/OpenDNS) sees today.
- The ISP still sees every name through its own resolver (hybrid mode) and in the connections'
  SNI. Encrypted DNS here is about getting *correct* answers, not about hiding from the ISP.
- Nothing is stored: no names on disk, in the log, in EV lines or in the report. The ini holds
  only the endpoint index and a time per network. No cookies; the user agent is the same generic
  string the probes use (`probe.c:461`); no ECS.

---

## 5. Threat model delta

| Attacker | Today (UDP clean leg) | With the DoH leg (HEALTHY) | Net |
|---|---|---|---|
| On-path ISP: read | sees all names twice (system leg + clean leg) | sees all names once (system leg) + SNI | equal for privacy in practice |
| On-path ISP: forge | can inject a plausible public-address answer on the clean leg; delivered unchecked (`dns.c:524-550`) | cannot forge (TLS); can only forge the system leg, as today | **better** |
| On-path ISP: block | drop UDP to 6 address:port pairs → blocked names fail | must block 443 to 1.1.1.1 / 8.8.8.8 / 9.9.9.9 (+3), collateral to big services; then fallback = today | **better** |
| On-path ISP: downgrade | n/a | blocking DoH forces the fallback = today's behaviour, visible in UI/log | not worse |
| On-path ISP with a hijacked resolver IP + any public cert (2014-style) | n/a | Win7/8.1 path: learns the queries sent before the name check, answers rejected → DEGRADED | small residual, documented |
| Malicious / compromised resolver | Yandex/AdGuard/OpenDNS can lie about anything, also feed payment learning | Cloudflare/Google/Quad9 can lie about anything; payment learning needs a root-program chain; block-page answers rejected | equal (a trust shift between providers) |
| Local unprivileged process (same user) | cannot touch the engine's pipes or filter | same: anonymous pipes, no socket, no named object; DoH runs in the elevated app with no user-writable input (fixed endpoint list, no URL setting) | equal |
| Local admin / malware with admin | owns the machine anyway | same | equal |
| Hostile network bytes (parser) | dns.c (fuzzed), dnswire | + `dohwire` response validator (app), `dohipc` frame parser (engine; input from our own app only, fuzzed anyway); HTTP parsed by WinHTTP | new surface, small, pure, fuzzed |
| Resource exhaustion | engine tables bounded | + app queue 128, 4 workers, 4 KB per body, engine pending 256 | bounded |

---

## 6. Test plan

### 6.1 Unit tests (pure; added to `.github/scripts/build-tests.sh`)

- `dohwire_test`:
  - query bytes (golden) for A/AAAA/HTTPS/TXT, DO/CD copied, padding length a multiple of 128,
    id 0;
  - validator tables: question mismatch (name, type, class), id ≠ 0, TC set, QR=0, counts that
    lie, pointer loops / forward pointers, labels over 63, names over 255, RDLENGTH past the end,
    two OPTs, trailing bytes, 4097 bytes;
  - rcode handling;
  - block-list hits;
  - fit: no-OPT client → OPT stripped; 512 limit trimming order; too big → refused, never TC.
- `dohipc_test`:
  - frame round trip; every truncation and length lie rejected; unknown type → closes the leg;
  - pending table: replace oldest, expiry, seq reuse;
  - packet synthesis IPv4 and IPv6: the exact bytes and checksums against hand-computed vectors,
    txid and qname-case restore.
- `dns_test` additions:
  - DoH answer first → REWRITE; system answer first → PASS and the DoH answer DROPs;
  - DoH NXDOMAIN held and released exactly like UDP;
  - fallback after the due time sends UDP; a late DoH answer after the UDP answer → DROP;
  - both clean legs answer → only the first is delivered;
  - silence accounting unchanged.
- `sdns_test`:
  - every transition of 4.5; back-off sequence; a network change resets it;
  - the gate bit and the evidence rule (including "no evidence → OFF", "managed → OFF");
  - trust failure ordering.
- `evline_test` / `report_test`: new type and fields, the anonymity self-check over all
  combinations.
- **No-change proof:** with `--dns-doh` absent, the engine's output for the existing
  `decide_test` / `desync_test` / `pieces_test` vectors is byte-identical, and the
  filtercase/presets tests are unchanged (the filter does not change).

### 6.2 Fuzz targets (`tests/fuzz/`, added to `targets.txt` and the Fuzz workflow)

- `fuzz_dohwire`: response validator plus fit, with invariants: the output length ≤ the limit,
  the output re-validates, and the question is unchanged.
- `fuzz_dohipc`: the engine-side frame stream parser (split reads at arbitrary boundaries).
- `fuzz_dns` extended with a mode that interleaves outgoing / UDP-clean / DoH / system answers
  and timer ticks, checking the invariant "at most one clean answer delivered per question".
- Seed corpus: real DoH responses captured by the D2 tool (only for fixed public names such as
  `discord.com` and `example.com`, never a user's browsing).

### 6.3 Real-line measurement before the default changes (Türk Telekom, developer's machine)

| Step | How | Pass |
|---|---|---|
| M1 not elevated | `tests/doh_probe.exe` (D2): each of the 6 endpoints, 20 cold + 20 warm queries for 5 blocked names (the built-in targets) + 5 unblocked names, plus the same names over the UDP clean resolvers | ≥ 1 Cloudflare or Google endpoint ≥ 95% success; warm median ≤ UDP clean median + 20 ms; no block-list address in any DoH answer; blocked names resolve to addresses that open over HTTPS with the engine |
| M2 elevated | `--selftest` x64 and x86 with `SecureDns=2` | PASS as today (3/3 targets, latency delta ±10 ms) + `sdns=up served>0 fb<10%` |
| M3 elevated, 30 min of real use | Chromium with Secure DNS off: 20 sites including the 5 blocked ones and 3 bank sites; one sleep/resume; one Wi-Fi↔Ethernet switch | every site that opens with `SecureDns=0` opens; STATS `dohfb/doh < 5%`; `excluded > 0` on the bank sites (learning works); re-BOOTSTRAP after the switch within 5 s; log and EV contain no names (grep for the visited names: 0 hits) |
| M4 failure injection | a test build whose endpoint list is TEST-NET addresses (192.0.2.1 etc., unroutable; no system setting changed) | DEGRADED within 3 questions; every name still resolves through UDP; the UI shows the "çalışmadı" text; `EV type=sdns act=down why=timeout` |
| M5 LAN | the router's admin name and any LAN host name the developer has | resolves identically with `SecureDns` 0 and 2 |
| M6 cost | idle and active working set, exe size | app WS ≤ +2 MB, exe ≤ +60 KB (x64) |

### 6.4 What the developer cannot test alone

- Other ISPs (Superonline, Vodafone, TurkNet, mobile operators): whether the UDP alternate ports
  are blocked there, which is the actual reason for this feature. Source: friends' diagnostic
  reports (4.10).
- Windows 7 SP1 / 8.1: TLS 1.2 to the endpoints and iPAddress-SAN handling (Q-spike 1). This needs
  a VM, or a friend with such a system.
- KYK and other dorm/hotel networks; IPv6-only/NAT64 networks; real managed networks (the gate's
  behaviour with the leg on).

---

## 7. Work packages

Ordered so that each one merges inert or useful on its own. Estimates are agent-days of
implementation; add about 1 day of independent review per package (plan section 5).

| Pkg | Scope | Files | Depends | Est. | Acceptance |
|---|---|---|---|---|---|
| **D2** Spike + measurement tool | Manual tool `tests/doh_probe.c` (not in the build list): WinHTTP POST to the 6 endpoints, prints cold/warm ms, certificate SANs, whether default checks accept the IP literal, whether the cert context is readable in `SENDING_REQUEST`, keep-alive reuse and server idle close time, HTTP/2 availability (Win10+). Writes nothing. Run by the developer, not elevated (M1) | `tests/doh_probe.c` | — | 1 | Answers Q-spike 1-5 in a short note appended to this doc; M1 numbers |
| **D3** Pure wire + frames | `dohwire.c/.h`, `dohipc.c/.h`, tests, fuzz targets | new files, `build-tests.sh`, `tests/fuzz/*` | — | 2.5 | 6.1/6.2 tests green on native, cross and ASan/UBSan; fuzz 60 s per target clean; nothing linked into the exe yet |
| **D4** Engine leg (inert unless flag) | `dns.c` refactor + `dns_handle_doh_answer`, pending table use, frame reader/writer threads, fallback in `hold_releaser`, `--dns-doh <in>,<out>`, STATS fields; `engine_args.c` parsing + `--check-args` | `src/engine/dns.c/.h`, `engine.c`, `engine_args.c/.h`, `tests/dns_test.c` | D3 | 3 | Without the flag: byte-identical behaviour (existing tests + filtercase); with the flag and no `S on`: today's behaviour; dns_test DoH cases green; MSVC ASan dns_test |
| **D5** App client | `dohsvc.c/.h`, `sdns.c/.h` (+ test), spawn with 4 handles, measurement next to `pick_dns`, gate bit, ini keys, log/EV/STATS parsing, report fields, self-test line | `src/app/*`, `engine_proc.c`, `netkind.h/.c`, `evline.c`, `report.c/.h`, `config.c`, `app.c` | D3, D4 | 4 | `sdns_test`, `report_test`, `evline_test`, `engproc_test` green; a loopback HTTPS fake (probe_loop pattern) serves DoH: answers delivered and fallback works; import table unchanged (CI "Check imports"); no name in log/EV under the test |
| **D6** UI + docs | settings row, Ayrıntılar text, `--ui-preview` scenarios (healthy/degraded/off), README/BENIOKU privacy and limits text, release notes, CLAUDE.md | `ui*.c`, `uidetails.c`, docs | D5 | 1.5 | layout report 0 findings; UIA names present (`uia_probe`); texts as in 4.9 |
| **D7** Real-line gate | M1-M6 (elevated parts need the owner's OK) | — | D2-D6 | 1 + owner time | 6.3 pass criteria; the result decides the default (Q1) |

Total about 13 agent-days + about 5 review days. D2 can run in parallel with D3.

---

## 8. Open questions for the owner (each with the default I apply)

| # | Question | Default |
|---|---|---|
| Q1 | Default of `SecureDns` in 3.1.0? | `0` until D7 passes; then `1` (Otomatik). If D7 shows no gain and no harm: ship `1` anyway as insurance; if any harm: `0` |
| Q2 | KYK/dorm networks filter DNS themselves (the network owner's policy, not the national block). Hybrid DNS already bypasses that today when the alternate port is open; DoH would bypass it where only 443 is open. Should a recognised KYK block page (wifi.kyk.gov.tr) count as "managed" and stop the program? | No special case: same behaviour as today's hybrid DNS, not advertised. Revisit with reports |
| Q3 | Offer `SecureDns=2` ("Açık", without the poisoning evidence)? | Yes, in the settings row; the gate still applies |
| Q4 | Include Quad9 (malware filtering returns NXDOMAIN for some domains)? | Yes, but last in order; an NXDOMAIN from it is held like any clean NXDOMAIN |
| Q5 | Should DoH answers with private (RFC 1918) addresses be dropped (stricter than today's clean leg)? | No: deliver as today (plex.direct-style names); only block-page addresses are rejected |
| Q6 | BTK "Güvenli İnternet" family profile: DoH would bypass it like hybrid DNS probably does today (plan 2.4, open question there) | Today's behaviour; no detection |
| Q7 | Can a friend with Windows 7 or 8.1 run the D2 tool (not elevated, nothing installed)? | Ask when D2 is ready; until then 7/8.1 use the IGNORE_CN + own-name-check path |

---

## Appendix A - Sources (read 2026-12-06)

- [S1] Google Security Blog, "Google's Public DNS intercepted in Turkey", 2014-03-29 —
  https://security.googleblog.com/2014/03/googles-public-dns-intercepted-in-turkey.html (via search summary)
- [S2] Internet Society, "Turkish ISPs Hijacking Traffic: This is How an Internet Breaks", 2014-04 —
  https://www.internetsociety.org/blog/2014/04/turkish-isps-hijacking-traffic-this-is-how-an-internet-breaks/ ;
  RIPE Labs, E. Aben, "A RIPE Atlas view of internet meddling in Turkey" —
  https://labs.ripe.net/Members/emileaben/a-ripe-atlas-view-of-internet-meddling-in-turkey (via search summary)
- [S3] Turkey Blocks, "New Cloudflare DNS service filtered in Turkey", 2018-04-02 (updated 04-08) —
  https://turkeyblocks.org/2018/04/02/new-cloudflare-dns-service-filtered-turkey/ (read): UDP queries
  for blocked names to 1.1.1.1 "silently dropped", like 8.8.8.8 and Quad9; DoT not affected; DoH not tested
- [S4] Microsoft Q&A, "netsh encryption commands are missing" (community answer, Windows 10 22H2) —
  https://learn.microsoft.com/answers/a/8270780 (search summary; unverified community statement)
- [S5] Microsoft Learn, "Secure DNS Client over HTTPS (DoH)" (updated 2026-10-12) —
  https://learn.microsoft.com/windows-server/networking/dns/doh-client-support (read): DoH starting
  with Windows Server 2022 / Windows 11; only for servers in the known list (Cloudflare, Google, Quad9);
  "encrypted preferred" falls back without notification
- [S6] Microsoft Learn, `DNS_CUSTOM_SERVER` / `DNS_QUERY_REQUEST3`: minimum Windows build 22000 —
  https://learn.microsoft.com/en-us/windows/win32/api/windnsdef/ns-windnsdef-dns_custom_server ,
  https://learn.microsoft.com/en-us/windows/win32/api/windns/ns-windns-dns_query_request3 (search summary)
- [S7] RFC 8484, DNS Queries over HTTPS — https://www.rfc-editor.org/rfc/rfc8484 (from knowledge, not
  re-read today: `application/dns-message`, POST and GET, id 0 recommended)
- [S8] RFC 7858, DNS over TLS (port 853, 2-byte length prefix) — https://www.rfc-editor.org/rfc/rfc7858
  (from knowledge); RFC 9250 DoQ — https://www.rfc-editor.org/rfc/rfc9250 (from knowledge)
- [S9] OONI, "Measuring DoT/DoH Blocking Using OONI Probe: A Preliminary Study" —
  https://ooni.org/post/2022-doh-dot-paper-dnsprivacy21/ (search summary: tests `https://1.1.1.1/dns-query`)
- [S10] CA/Browser Forum, "Guidance on IP addresses in certificates" —
  https://cabforum.org/working-groups/server/guidance-ip-addresses-certificates (search summary:
  legacy implementations "mainly on Windows versions before 10" cannot handle the iPAddress SAN form)
- [S11] Microsoft Learn, WinHTTP "Option flags" (updated 2026-03-27) —
  https://learn.microsoft.com/en-us/windows/win32/winhttp/option-flags (read):
  `SECURITY_FLAG_IGNORE_CERT_CN_INVALID`, `WINHTTP_OPTION_SERVER_CERT_CONTEXT` (no minimum version),
  `WINHTTP_OPTION_SERVER_CERT_CHAIN_CONTEXT` (Windows 10 2004), `WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL`
  (HTTP/2, Windows 10 1607); no option to set SNI or to pin a host name to an address
- [S12] Chromium, "DNS over HTTPS" — https://www.chromium.org/developers/dns-over-https/ (read: the
  included providers are "for the auto-upgrade mechanism"; that an ISP resolver is not upgraded is my inference)
- Repo research notes: `docs/arastirma/okul-aglari.md` (KYK user reports, FortiGate DoH/DoT handling, port policy).

### Not confirmed from public sources (D2 or later; "Q-spike n" in the text = item n)

1. Whether Windows 10/11 Schannel/WinHTTP accepts `https://1.1.1.1/`, `https://8.8.8.8/`,
   `https://9.9.9.9/` with default checks (iPAddress SAN), and that Windows 7/8.1 do not (Q-spike 1).
2. The exact SAN lists of the three providers' certificates (the DoH names in 4.4 must be present).
3. Whether the server certificate is readable in the `SENDING_REQUEST` callback, so a request can be
   aborted before the question is sent (Q-spike 3); and `WINHTTP_OPTION_CONNECTION_INFO` on Windows 7.
4. Server idle timeouts for HTTP/1.1 keep-alive at the three providers; `https://<ip>/dns-query`
   support at Google and Quad9 by IP literal (Cloudflare is documented via OONI).
5. Current Turkish blocking of DoH/DoT endpoints: no current OONI data was found; one third-party
   project page claims 1.1.1.1 DoH is not blocked (2026), with no measurement behind it.
6. Firefox TRR default-on regions (Turkey included or not); Windows DNS client's EDNS buffer size.
7. RFC 8467 block sizes (128 for queries) and Quad9's malware-filter behaviour were stated from memory.
