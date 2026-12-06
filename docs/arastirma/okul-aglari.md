> Araştırma raporu (2026-12-06, salt okuma yapan bir ajan tarafından yazıldı). Plan: docs/GELISTIRME-PLANI-V3.md. İçindeki [E] işaretli sayılar tahmindir.

TurkishDPI on school and campus networks: research report (desk research only, 2026-12-06)

Labels: **[F]** documented fact (with source), **[C]** community report, **[I]** my inference. I edited no files and ran nothing against any network. I read one repository file (diag.c) and grepped others.

---

## 0. What is true, in 10 lines

1. Turkish state schools are filtered centrally, not by each school. A Türk Telekom statement said the filter it supplies to MEB is category-based and MEB picks the categories [F, older report]. Devices have to install an "MEB certificate" from sertifika.meb.gov.tr to use the internet [F]. Without it, HTTPS fails on school devices [C]. That pattern means TLS interception with an MEB root, but no official MEB text says so [I, high confidence].
2. If a network intercepts TLS with its own certificate, no packet trick helps. Without the root installed, HTTPS fails with a certificate error. With it installed, the network sees everything. Only a tunnel gets through, and that bypasses a deliberate control [I, well grounded].
3. Universities (ULAKNET/eduroam) work under a usage policy (UKP) that users accept. Logins are per user. Universities say they log all traffic under Law 5651 and report misuse to ULAKBİM [F].
4. KYK dorms redirect DNS to wifi.kyk.gov.tr and reportedly block VPN protocols. Users report that encrypted DNS alone fixed their DNS blocks. One user reports that the contract threatens penalties for VPN use [C, unverified].
5. Law 5651 and the 2017 regulation on collective-use providers require every collective-use provider to run a content filter and keep access logs for 2 years. Public-area providers must identify users (for example by SMS) [F].
6. The engine's tricks (segmentation, reordering, TLS record split, fakes) beat DPI that does not fully reassemble the stream. zapret states that a filter that terminates TCP ("we are routed to squid … full OS tcpip stack") is out of scope [F]. Enterprise firewalls (FortiGate in proxy mode, Sophos, Palo Alto, Squid) generally reassemble or proxy the stream [I].
7. FortiGate's "certificate inspection" mode does not depend only on the ClientHello. When the SNI and certificate don't match it uses the server certificate's CN, it can probe the server itself, and it blocks ECH by default [F]. Hiding the SNI from it therefore often won't help [I].
8. Encrypted DNS fixes pure DNS filtering only. Managed firewalls can block DoH/DoT by signature or category, and FortiOS 7.0+ can inspect DoH/DoT [F].
9. ECH is in Chrome and Firefox and on Cloudflare [F], but only a small share of sites use it, and firewalls block it [F]. It is not a general fix.
10. Turkish law asks providers to filter. I found no Turkish source that makes it a crime for a user to get around a school filter. The realistic risk for a student is school discipline and identity-linked logs [I]. If the school's own equipment blocks a site, beating it is circumventing a deliberate control on someone else's network, often one protecting minors. The product should diagnose that case honestly, not attack it.

---

## 1. How filtering is done on Turkish school and campus networks

**State schools (MEB / FATİH)**
- **[F]** sertifika.meb.gov.tr offers a certificate for "güvenli internet erişimi" in schools and institutions, with install guides for Windows, Pardus, macOS, iOS, Android and Firefox. It warns to install it only from that site and to check the date and time. It does not say why the certificate is needed. https://sertifika.meb.gov.tr/
- **[C]** On a smart board, HTTPS sites failed and HTTP sites opened. The fix given was to install the MEB certificate. https://www.technopat.net/sosyal/konu/https-ile-baslayan-linkler-acilmiyor.3078501/
- **[F, older report]** Türk Telekom said the filter it supplies to MEB is category-based and MEB chooses the categories. Over-blocking has been reported (for example agos.com.tr). https://www.ntv.com.tr/turkiye/agosa-erisim-yasagi-kalkti,irp87D01Q0aNiVAgICPAZA
- **[F]** An MEB document mentions a "güvenli internet ağı" run by BTK for FATİH. MEB reported fibre to about 12,500 schools in 2024. https://www.meb.gov.tr/siniflarin-yuzde-99u-etkilesimli-tahtalarla-bulustu/haber/33062/tr
- **[I, high confidence]** Requiring a root certificate means TLS interception. On a student's own laptop without it, HTTPS fails with a certificate error, not a reset. With it installed, every site is decrypted. I could not confirm which vendor, whether all sites or only some categories are decrypted, or whether guest devices are allowed at all. Login is through EBA, MEBBİS or e-Devlet credentials [C: https://ykskocum.com/fatih-internet-sifresi/], so traffic is tied to a person.
- **[F]** The 2026–2027 MEB circular keeps the rule that students do not use phones in class. https://meb.gov.tr/2026-2027-egitim-ve-ogretim-yilina-iliskin-is-ve-islemler-konulu-genelge-yayimlandi/haber/41673/tr . I did not find MEB text that specifically bans VPNs or proxies for students.

**Universities (ULAKNET, eduroam)**
- **[F]** Each university must write its own policy in line with ULAKNET's usage policy (UKP). eduroam users are bound by the UKP and the home institution's acceptable-use policy. Institutions must report security incidents and misuse to ULAKBİM. https://ulakbim.tubitak.gov.tr/tr/hizmetlerimiz/ulaknet-politikalari , https://bidb.bakircay.edu.tr/Yuklenenler/eduroam_katilim_sozlesmesi.pdf
- **[F]** University policies state that all traffic is logged under Law 5651, and that ULAKBİM may monitor use. https://files.mku.edu.tr/uploads/website/files/11f55e34-e1d6-4414-9cf3-c7d0f4ba6bc8.pdf , https://bidb.metu.edu.tr/en/policies-and-rules
- **[I]** Campus firewalls are typically FortiGate, Palo Alto or Sophos, with category web filtering and application control. TLS interception is less common on student Wi-Fi, because it needs the certificate on every device. eduroam (802.1X) ties every session to a named account.

**KYK dormitories**
- **[C]** Local DNS redirects blocked names to wifi.kyk.gov.tr, configured mostly centrally. One user says all VPN protocols are banned (OpenVPN and WireGuard did not connect). A local encrypted-DNS proxy (dnsproxy) solved that user's DNS block. Another user says the contract threatens sanctions for VPN use. https://www.technopat.net/sosyal/git/post?id=3876919 (these pages returned 403 to my fetcher; this is the search summary).
- **[C]** A thread reports problems with the GSB-WiFi DNS server. https://techolay.net/sosyal/konu/gsb-wifi-dns-sunucusu-calismiyor.151268/

**Private schools and other venues**
- **[I]** These usually run a UTM appliance: FortiGate (very common in Turkey), Sophos, Palo Alto, or pfSense with SquidGuard. Some use a DNS filter (FortiGuard DNS, OpenDNS / Cisco Umbrella, Cloudflare for Families), or the ISP's BTK "Güvenli İnternet" profile. Captive portals with SMS login are standard because of the regulation below.
- **[F] Law 5651 and the 2017 regulation on collective-use providers** (Resmî Gazete 11.04.2017, no. 30035):
  - Art. 4(1)(a): all collective-use providers must use a content filter ("içerik filtreleme sistemini kullanmak").
  - Art. 4(1)(b): access logs kept for two years.
  - Art. 4(1)(c): public-area providers must identify users, for example by SMS.
  - Art. 5: commercial providers must also use the "güvenli internet" service and keep the filter active.
  - The 2017 text names no approved filter product. The 2007 version (WIPO TR143) did require approved software and 1-year logs; it was replaced.
  - https://www.lexpera.com.tr/resmi-gazete/metin/RG801Y2017N30035P2 , https://www.wipo.int/wipolex/en/legislation/details/11297

---

## 2. Blocking mechanisms: how to detect each, and what gets through

| Mechanism | Signal a laptop can see without network admin rights | Client-only methods that work | Methods that don't |
|---|---|---|---|
| **DNS filter on the network's resolver** (KYK, Güvenli İnternet, OpenDNS, Cloudflare for Families) | The system resolver returns a block-page IP, 0.0.0.0 or NXDOMAIN while a clean resolver gives a real answer. Firefox's canary name use-application-dns.net returning no records means "filtering network" [F: https://support.mozilla.org/kb/canary-domain-use-application-dnsnet]. | Any working encrypted or off-path DNS [C: KYK dnsproxy]. TurkishDPI's hybrid DNS should work if the alternate port is allowed out. | — |
| **Port 53 hijack** (all UDP/TCP 53 redirected to the filter) | A query sent to 1.1.1.1:53 gets the filtered answer. A canary with a known answer differs. | DoH on 443 or DoT on 853 if not blocked; a clean resolver on a non-standard port if that port is open. | Plain DNS to any server on port 53. |
| **DoH/DoT blocked** (FortiGate application signatures or "Proxy Avoidance" category, or IP lists of DoH providers) | Connections to dns.google or cloudflare-dns.com reset, time out, or hit a block page; port 853 is closed. | Less-known DoH endpoints may survive for a while (an arms race) [I]. | FortiOS 7.0+ can redirect DoH/DoT into its DNS filter [F: https://docs.fortinet.com/document/fortigate/7.2.3/administration-guide/620551]. Older FortiOS could not, and Fortinet advised blocking DoH/DoT outright [F: https://community.fortinet.com/t5/FortiGate/Technical-Tip-DoH-DoT-traffic-bypassing-FortiOS-DNS-filter/ta-p/193862]. |
| **SNI filter at the ISP** (far away, stateless or partly stateful) | TCP connects; a reset or silence follows the ClientHello. The reset's TTL suggests many hops. | TurkishDPI's current methods (measured on Türk Telekom). | — |
| **SNI filter on a local firewall** (FortiGate "certificate inspection", Palo Alto App-ID, Sophos) | TCP connects; reset, timeout, or a block page/certificate after the ClientHello. The reset's TTL suggests 1–2 hops. A neutral SNI to the same IP works. | Sometimes TLS record splitting or a segmented ClientHello, if the device parses one record or one segment [I]. The GFW, for example, misses SNI split across TLS records but handles a TCP split that leaves the SNI in the first segment [F: https://corpus.lantern.io/findings/2023-niere-poster__gfw-single-record-sni-matcher-limitation/]. | FortiGate uses the server certificate's CN when SNI and certificate disagree, can probe the server itself (TLS 1.3), and offers `sni-server-cert-check` [F: https://community.fortinet.com/t5/FortiGate/Technical-Tip-Youtube-is-blocked-by-Web-Filter-when-Server-Name/ta-p/366646 , https://community.fortinet.com/fortigate-3/technical-tip-fortigate-web-filtering-and-the-impact-of-http-2-multiplexing-and-connection-coalescing-221930]. So even a perfectly hidden SNI may be classified by certificate or IP rating [I]. zapret: "Stateful DPIs usually reassemble all packets in the request" [F]. Users report GoodbyeDPI failing on a university's Sophos and a SpoofDPI-style tool failing on a "stricter" university DPI [C, search summary]. |
| **Transparent or explicit proxy** (Squid, FortiGate proxy mode) | Explicit: a proxy or PAC/WPAD setting; direct 80/443 refused. Transparent: TCP options, timing or headers differ; a site's certificate issuer changes if it also intercepts. | Nothing at the packet level. | zapret: "This project targets DPI only, not full OS stack" (Squid given as the example) [F: https://raw.githubusercontent.com/bol-van/zapret/master/docs/readme.en.md]. The proxy reads the reassembled stream. |
| **Full TLS interception** (MEB certificate, FortiGate deep inspection) | The certificate chain ends in a root that is not in Microsoft's public root program, or its issuer names the network (Fortinet, MEB, Sophos…). Without the root installed: certificate errors on every site. | **Confirmed: only a tunnel**, which is exactly what the control is there to stop. | Every packet trick, ECH and encrypted DNS. A good proxy also refuses or strips ECH. |
| **ECH** | Not a block mechanism; see below. | Works where the browser and the site's CDN (in practice Cloudflare) support it and the network does not block it. | FortiOS 7.4.4+ and 7.6 block ECH by default [F: https://community.fortinet.com/t5/FortiGate/Technical-Tip-How-to-block-TLS-1-3-Encrypted-Client-Hello-ECH-in/ta-p/328324]. Russia blocked Cloudflare ECH in Nov 2024 [F: https://cdt.org/insights/do-not-stick-out-the-dynamics-of-the-ech-rollout/]. Without DoH the browser may not get the HTTPS record that carries ECH keys [F: Chrome needs that record, https://groups.google.com/a/chromium.org/g/blink-dev/c/CmlXjQeNWDI]. ECH is now RFC 9849 [F: https://isc.sans.edu/diary/Encrypted+Client+Hello+Ready+for+Prime+Time/32778]. I found no reports of Turkish ISPs blocking ECH. |
| **IP blocks, port allow-lists** (often only 80/443/53 open) | TCP SYN to the target times out or is reset; other ports to known hosts are closed. | Nothing except a tunnel. | Every DPI trick. Hybrid DNS on a non-standard port fails silently [I]. |
| **Application control** (VPN, Tor, WARP, Psiphon) | Tunnel handshakes fail. | Obfuscated transports (WebTunnel, Snowflake) sometimes get through [I]. | Fortinet publishes a recipe to block Psiphon (application signature plus QUIC plus deep inspection) [F: https://community.fortinet.com/t5/FortiGate/Technical-Tip-Block-Psiphon-application-using-the-FortiGate/ta-p/255232]. KYK: OpenVPN and WireGuard blocked [C]. |
| **QUIC** | All of UDP/443 dropped (common; Fortinet recommends it). | Browsers fall back to TCP, which TurkishDPI already forces. | — |
| **Captive portal or wrong clock** | Windows' network check: http://www.msftconnecttest.com/connecttest.txt must contain "Microsoft Connect Test"; dns.msftncsi.com must resolve to 131.107.255.255 [F: https://learn.microsoft.com/en-us/windows-server/networking/ncsi/ncsi-frequently-asked-questions]. A wrong clock produces certificate errors that look like blocks (the MEB page itself says to check the time). | Log in to the portal; fix the clock. | — |

**TTL-limited fakes when the filter is the first hop [I]:**
- The fake has to reach the filter and expire before the server. If the filter is the gateway, a TTL of 1–2 behaves differently per vendor: it may be dropped when routed, before or after inspection.
- Fakes only matter against stateful DPI that does not reassemble. zapret: fakes are "useful only for stateful DPI" [F].
- autottl relies on hop guessing from typical default TTLs [F, zapret]. Behind NAT on a school LAN it adds nothing.
- Expect low yield.

---

## 3. What needs a tunnel, and which tunnels need no server of ours

Anything in rows 5–8 of the table needs one: proxy, interception, IP/port blocks, certificate-based classification.

| Tunnel | Licence [mostly from memory, not re-checked today] | Bundle it? | Blocked on school networks? |
|---|---|---|---|
| Cloudflare WARP (WireGuard / MASQUE) | Proprietary client. The terms grant a personal, revocable licence to use the app [F: https://www.cloudflare.com/application/terms]. | No (proprietary). Recommend only. Third-party clients (wgcf) sit in a grey area under the terms. | Easy to block by endpoint IP/port [I]. |
| Tor + pluggable transports (obfs4, Snowflake, WebTunnel) | BSD-3 [I] | Technically possible, but heavy and a big trust and maintenance load. Better to link to Tor Browser. | WebTunnel and Snowflake survived Iran and Russia in 2025–26 [F: https://blog.torproject.org/staying-ahead-of-censors-2025/ , https://forum.torproject.org/t/snowflake-daily-operations-january-2026-update/21186]. Turkey blocked Tor in 2016 [F]. I found no current data for Turkey. |
| Psiphon | tunnel-core GPLv3 [I, from memory]; servers run by Psiphon Inc. | Recommend only. | Fortinet publishes a block recipe [F]. |
| Outline / Shadowsocks / V2Ray / Xray | Apache-2.0 / various permissive or MPL [I] | Need a server, so out of scope. | Varies. |
| Commercial VPNs | Proprietary | No. | OpenVPN and WireGuard blocked at KYK [C]. |

**Your default (TurkishDPI does not become a VPN client and runs no servers): the facts support it.**
- A tunnel moves the user's whole trust to a third party. That conflicts with the project's "no servers, no data" promise.
- On managed networks a tunnel is exactly what the school's acceptable-use policy forbids, often to protect minors.
- Bundling a tunnel would also change the antivirus and reputation profile [I].
- Possible exception: on an unmanaged network where TurkishDPI diagnoses an IP block at the ISP level, docs (not the UI on a school network) could point to Tor Browser's official page as general anti-censorship advice. That is a policy call for the owner.

---

## 4. Policy, law and ethics: where to draw the line

- **[F]** The law obliges the provider (the school or dorm) to filter crime-related content and keep logs for two years with user identification (regulation Art. 4). ULAKNET/eduroam users accept the UKP; institutions log traffic and report misuse to ULAKBİM.
- **[F]** The MEB circular restricts phone use; I found no MEB clause on VPN or proxy use. [C] KYK reportedly threatens penalties for VPN use.
- **[I]** I found no Turkish source that makes it a crime for a user to bypass a school filter in order to read a public site. The real risks are:
  - school or university discipline (the school-discipline rules exist, but I did not verify specific articles);
  - loss of network access;
  - device confiscation under phone and device rules;
  - logs tied to an EBA or e-Devlet login, an eduroam account, or an SMS-verified identity.
- **[I] Two different situations:**
  - (a) The school's uplink is an ordinary ISP line, so sites fail because of the same national DNS/SNI blocks TurkishDPI already handles. Making the existing techniques work there is legitimate and the same as at home.
  - (b) The school deliberately filters with its own equipment or a central MEB filter: certificate interception, a local SNI firewall, a DNS filter it runs, application control. Getting around that circumvents the network owner's chosen policy, and for minors it is a child-protection measure.

**Recommended line:**
1. Make existing techniques robust on any network where the cause is the national or ISP block. Measuring the distance to the blocker (see 5a) is what separates (a) from (b).
2. On a managed network: diagnose and explain clearly, in neutral language. Offer at most standard privacy features also found in the OS and browsers (encrypted DNS, the same as Windows 11 or Firefox settings). Never escalate into a tunnel or deliberately evade application signatures or firewall categories.
3. Never touch, remove or circumvent the network's certificate (MEB or other), its proxy settings, device management, or antivirus. Never install a root certificate.
4. Do not market it as "school bypass". The README should state honestly that it does not and will not do this.

---

## 5. Product proposals, ranked by value and feasibility

**5a. "Network kind" diagnosis: highest value, cheap**

A finding from the repository: `diag_classify` (C:\Users\sallanankedi\Desktop\TurkishDPI\.claude\worktrees\integration\src\app\diag.c) returns `DIAG_TLS_BLOCK` whenever TCP works and HTTPS fails. A certificate error from interception or a captive portal therefore lands in `tls_block`, which `diag_bypassable` treats as fixable, so the app runs a useless preset search. Also, probes run with `WINHTTP_ACCESS_TYPE_NO_PROXY` (probe.c:242), so on an explicit-proxy network every probe fails as if blocked.

Proposed checks, in order, each tiny, all against hosts the app already contacts or Microsoft's own check host:
1. **Captive portal:** read Windows' own result first (Network List Manager connectivity; no traffic). Otherwise one HTTP GET to msftconnecttest.com/connecttest.txt and compare the body exactly.
2. **Clock:** compare the HTTP `Date` header of an existing probe with the system clock. More than ±1 day means "check the clock".
3. **Explicit proxy / PAC / WPAD:** `WinHttpGetIEProxyConfigForCurrentUser`, plus `WinHttpGetProxyForUrl` with auto-detect, without changing anything. Proxy found and direct 443 fails = "proxy network".
4. **TLS interception:** keep certificate errors as their own fact (a secure-failure result: unknown CA or invalid certificate) instead of a failed handshake. On one probe that succeeds, read the server certificate (`WINHTTP_OPTION_SERVER_CERT_CONTEXT`) and check with `CertGetCertificateChain` whether the root is a Microsoft root-program root or a locally added one. Locally added root, or the same issuer on unrelated sites = "interception". Verdict: no preset search.
5. **DNS filter vs ISP poisoning:** already covered by hybrid DNS. Add the use-application-dns.net canary and a set of known filter-service block addresses. OpenDNS / Cloudflare for Families answers are [I]; verify before hard-coding.
6. **Local SNI firewall vs ISP SNI block:** on a blocked target, compare the TTL of the injected reset or block response with the TTL of the SYN-ACK from the same IP. A filter near the gateway answers with a TTL close to the starting value; a distant ISP box answers with a lower one. The engine already sees inbound resets (CLAUDE.md filter) and has hop logic (autottl). A local filter = "managed network".
7. **Port policy:** a single TCP connect to the clean resolver's port and to 853. Closed = disable hybrid's alternate port and say why.

Cost: at most about 5 extra connections, run only after a failure. All of them are ordinary requests, nothing scan-like.

**5b. Encrypted DNS: high value, moderate cost**
- **DoH first:** it uses 443, survives port 53 hijack and "80/443 only" networks, and Windows/WinHTTP already does TLS. DoT (853) second; skip DoQ and DNSCrypt.
- **Bootstrap:** hard-code the provider IPs (for example 1.1.1.1, 9.9.9.9, 8.8.8.8, 208.67.222.222) with the TLS name for certificate checking. Never resolve the DoH host through the filtered resolver.
- **Fallback list ordered by measured round-trip time.** This reuses the "fastest clean DNS" logic.
- **Fit with hybrid DNS:** add DoH as a third leg of the race. The forged-answer check stays the same.
- **Payment exclusion:** if the engine or app resolves itself, it should push the trusted answers straight into the exclusion table (they are from our own resolver, which is more trustworthy than sniffed plain DNS). Browsers' own DoH still hides names, the existing S6 gap in docs/SECURITY-REVIEW.md, so keep SNI first.
- **Managed networks:** if the network signals filtering (canary) or the diagnosis says "managed", don't auto-enable. Show it as an explicit user setting, like Firefox's canary behaviour.

**5c. Strategy search for unknown networks: medium value**
- **Search space:** cut position {1, 2, mid-SNI, end-SNI} × order {forward, reverse} × tlsrec {off, on} × decoy {none, fixed TTL n, autottl, bad checksum} × seqovl {off, on}. Prune heavily: about 15–25 candidates.
- **zapret's blockcheck:** checks DNS first, then loops strategies with one curl request each, in quick, standard and force modes, with repeats [F: readme; https://publish.obsidian.md/zapret/Privacy/Zapret2/verify-strategy]. It warns that curl's ClientHello differs from a browser's, so a pass may not hold in the browser [F].
- **Cost:** 3 targets × 20 candidates × 3–5 s timeout = roughly 3–5 minutes worst case, about 60 connections.
- **Run only** when 5a says "ISP/remote blocker" and every preset failed. Never on "interception" or "proxy". Cache the result per network.

**5d. UI messages (Turkish, short, not blaming)**
- **Captive portal:** "Bu ağ önce giriş istiyor. Tarayıcıda ağın giriş sayfasını açın, sonra tekrar deneyin."
- **Clock:** "Bilgisayarın saati yanlış görünüyor; güvenli siteler bu yüzden açılmayabilir. Saati düzeltin."
- **Interception:** "Bu ağ şifreli bağlantıları kendi sertifikasıyla denetliyor (kurum/okul ağı). TurkishDPI bu ağda engelleri aşamaz ve ağın ayarlarına dokunmaz. Kurallar için ağ yöneticisine başvurun."
- **Local filter / managed network:** "Bu siteyi ulusal engel değil, bağlı olduğunuz ağın kendi filtresi kapatıyor. Bu, ağ sahibinin kuralıdır; TurkishDPI bunu aşmaya çalışmaz."
- **Proxy:** "Bu ağ internete bir proxy üzerinden çıkıyor; TurkishDPI bu durumda çalışamaz."
- **Hybrid DNS port closed:** "Bu ağ ek DNS bağlantısına izin vermiyor; şifreli DNS (DoH) kullanılıyor." Or "…kapalı", depending on the setting.
- **ISP-level block (unchanged):** the existing texts.

**5e. Cheap extras**
- **Large ClientHellos:** Chrome's post-quantum key share makes a ClientHello of about 1.8 KB, which may span two segments on school Wi-Fi with a smaller MSS or MTU. The 2.0.2 large-segment path exists; add a log line for the MSS seen [I].
- **IPv6:** school networks rarely have IPv6, so low priority.
- **Log the network kind** with the network ID (gateway MAC) in learning stats. Then presets learned on a managed network don't pollute anything and a "managed" verdict is remembered.

**Uncertainties to resolve before building:**
- Whether MEB decrypts all sites or only some categories, and the vendor.
- Whether FortiGate and Palo Alto parse multi-record ClientHellos. No vendor source was found; this needs a lab test on hardware we own, not a school.
- Current blocking of Tor and WARP in Turkey.
- The exact school-discipline articles.
- How Güvenli İnternet filters (DNS only, or DNS plus proxy).

**Files I read:**
- C:\Users\sallanankedi\Desktop\TurkishDPI\.claude\worktrees\integration\src\app\diag.c
- C:\Users\sallanankedi\Desktop\TurkishDPI\.claude\worktrees\integration\src\app\probe.c (proxy flag, around line 242)
- C:\Users\sallanankedi\Desktop\TurkishDPI\.claude\worktrees\integration\src\app\system.c (proxy-repair functions)
