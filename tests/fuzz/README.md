# Fuzzing the parsers

Eleven targets (ten harnesses) for the code that handles bytes an attacker (an ISP, a network
neighbour, a server, a broken download) controls. Each one is a
`LLVMFuzzerTestOneInput(data, size)` that feeds the bytes to the function and
asserts the function's documented invariants (`FUZZ_CHECK`, which aborts), not
only "does not crash".

| target | code | input and what is asserted |
|---|---|---|
| `fuzz_proto` | `core/proto.c` | TLS ClientHello / HTTP request: offsets stay inside the buffer, host lower case and bounded, `tls_expected_len` rules; decoy rename/fill stay inside `cap`/`limit`, change only the name field (+ length fields by the same delta) |
| `fuzz_udpdpi` | `core/udpdpi.c` | QUIC Initial, Discord IP discovery, STUN: every "yes" has the documented shape; WinDivert clause fits its buffer; decoy datagram never exceeds `cap`, valid IPv4 + UDP checksums; flow table lets exactly the first N through |
| `fuzz_desync` | `desync.c` + `core/tcpdpi.c` + `core/proto.c` | a whole captured IPv4/IPv6+TCP packet and a config: no packet over its buffer, consistent IP/TCP headers and checksums, decoys carry the decoy TTL and a never-valid checksum, large packets give pieces of <= 1200 bytes, the real pieces add up to the input payload exactly once (overlap and TLS-record growth accounted for), unreplaced = decoys only |
| `fuzz_rawscope` | `core/rawscope.c` | local-address ranges, touched / no-decoy tables, TLS alert classifier, decoy-hurt bookkeeping |
| `fuzz_updpkg` | `app/updpkg.c` | tag (canonical round trip), SHA256SUMS lookup, zip + inflate + CRC-32 (bit-exact reference), PE machine and file version (never read past the image); inflate succeeds only when the stream ends exactly at the announced size |
| `fuzz_diag` | `app/diag.c` | the verdict function over every combination of its facts |
| `fuzz_dns` | `engine/dns.c` | two modes (bit 7 of the first byte). RAW: hostile bytes through the parser and the hybrid race (hold off): no over-read, verdicts consistent with `dns_answer_is_forged` / `dns_is_dns_packet` (clean first answer = REWRITE, later DROP, asked resolver's = PASS unless forged, others DROP / PASS_OTHER, untracked = NOT_OURS). MODEL: the harness builds every message itself (NXDOMAIN, NODATA, error rcodes, public / LAN / block-page / bogon addresses) and an exact model written from `dns.h` ("Holding") predicts every verdict - when an NXDOMAIN must be held and when not, the hold window (srtt EWMA, Karn), the silence rule (3 misses, reset only by an answer to an NXDOMAIN question, 250 ms probe 30 s after the last miss), forced and timed releases, and which held answers `dns_hold_take_due` returns when, each exactly once |
| `fuzz_exclude` | `engine/exclude.c` | no file I/O: names via `exclude_add` (one per line of the list bytes), host matching, `exclude_check_ip` on arbitrary bytes (0 or 1, always 0 when disabled), learning addresses from DNS answers (a well-formed answer for a listed name must teach its addresses, which expire after 2 h) |
| `fuzz_exclude_list` | `engine/exclude.c` | the same source with `-DEXCLUDE_LOADER`: only the list-file loader, which has no in-memory entry point (a temp file per execution, hence a target of its own: file I/O is two orders of magnitude slower): the count stays within the name limit and agrees with `exclude_enabled()`, a second load adds nothing, a missing file is an error and not a crash |
| `fuzz_xlate` | `core/tcpdpi.c` | the tlsrec translation of one TCP header (`tcpdpi_xlate_seq_hdr` / `_ack_hdr`) with hostile option bytes. Outbound: only the sequence number and the checksum change, to the mapping of an independent oracle. Inbound: nothing changes without ACK, otherwise the whole header except the checksum equals what an oracle builds from the original bytes (acknowledgement and every SACK edge mapped, blocks that held only inserted bytes dropped, the option shrunk and NOP-filled); nothing outside the TCP header changes; a right checksum stays right (= a full recomputation) whatever the alignment |
| `fuzz_dnswire` | `app/dnswire.c` + `app/dohm.c` | four modes (first byte): `dnsw_check_answer` (OK implies at least one address and none bogus, the same verdict without an address buffer, M1's `dohm_check_response` agrees with it), `dnsw_read_name` (offset inside the message, lower-case name of at most 253 characters), M1's certificate NAME check `dohm_cert_name_ok` on arbitrary DER (0 or 1, no state), and `dohm_name_match` (a match never holds a NUL or a byte outside `[A-Za-z0-9.-]`, `*` only as the first byte) |

`targets.txt` is the one list (sources, flags, where it is fuzzed, `-max_len`,
time share, optional dictionary from `dict/`). `dns.c` and `exclude.c` include `<windows.h>`/`<winsock2.h>`, so
they are fuzzed on Windows with the real headers (MSVC), without a shim and
without touching the sources; the other eight build with clang on Ubuntu. Every
target also builds with the replay driver on both.

## Running

Seed corpus (generated, nothing binary is committed; same shapes as the unit
tests use):

```
python3 tests/fuzz/make_corpus.py build/corpus
```

Linux, clang with libFuzzer (what CI runs):

```
CC=clang-18 bash tests/fuzz/run-linux.sh 60        # 60 s per target (clamped to 10..180), reproducers in build/fuzz-linux/artifacts
bash tests/fuzz/run-replay.sh                      # no libFuzzer: gcc + ASan/UBSan, replay driver over the seeds
ONLY="fuzz_desync" bash tests/fuzz/run-linux.sh 300
```

Windows, MSVC (Visual Studio with the AddressSanitizer component):

```
powershell -File tests/fuzz/run-windows.ps1 -Mode fuzz -Seconds 60                  # dns, exclude
powershell -File tests/fuzz/run-windows.ps1 -Mode fuzz -Seconds 60 -Where all       # every target
powershell -File tests/fuzz/run-windows.ps1 -Mode replay                            # seed corpus only, ASan
```

Without libFuzzer (any compiler, e.g. a plain unit-test build or to reproduce a
crash file):

```
gcc -g -fsanitize=address,undefined -Isrc/engine -Isrc/engine/core -Itests/fuzz \
    tests/fuzz/replay.c tests/fuzz/fuzz_desync.c src/engine/desync.c \
    src/engine/core/tcpdpi.c src/engine/core/proto.c -o replay_desync
./replay_desync build/corpus/fuzz_desync  crash-file ...
```

`replay` gets a buffer of exactly the file's size (so ASan sees an over-read)
and names the failing file when an invariant aborts.

## Notes

- `dns.c` keeps its question table, hold slots and resolver statistics between
  inputs. `fuzz_dns` calls `dns_reset_for_test` before every MODEL input, so
  the model starts from a clean state; RAW inputs share the table (the fake
  clock moves on 100 s per input, so earlier questions have expired). A crash
  that needs earlier RAW inputs is reproduced by replaying the whole corpus
  folder (`replay` takes a folder).
- `fuzz_exclude_list` writes `fuzz_exclude_list.tmp` into the current folder.
- `dns_answer_is_forged` does not look at the QR bit (a question is "not
  forged"); every caller gates on `dns_is_dns_packet` first. Not a bug, but the
  harness is written around it.
- A harness failure is either a real bug (keep the reproducer, report it) or a
  too-strong invariant (fix the harness and say why in the commit).
- To add a target: write `fuzz_x.c`, add one line to `targets.txt`, add seeds
  to `make_corpus.py`.

## CI

`.github/workflows/fuzz.yml`: `fuzz-linux` (7 targets, <= 60 s each) and
`fuzz-windows` (3 targets, 60 s each, the loader 36 s), and a seed replay with plain gcc + ASan/UBSan (`run-replay.sh`, proves the harnesses and `replay.c` build without libFuzzer) on every push to `main` and every pull
request; a crash or failed invariant fails the job and uploads the reproducer
(artifact `fuzz-*-reproducers`).
