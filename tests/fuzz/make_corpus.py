#!/usr/bin/env python3
"""Generates the seed corpus of the fuzz harnesses (tests/fuzz/README.md).

    python3 tests/fuzz/make_corpus.py <outdir>

Creates <outdir>/<target>/seed-NNN.bin for every harness. Nothing here is
committed as a binary: the seeds are built from the same shapes the unit tests
use (tests/desync_test.c make_hello/make_packet, tests/dns_test.c build,
tests/updpkg_test.c make_pe and zips) so they reach the interesting paths at
once. Deterministic (fixed seed); needs only the standard library.
"""
import os
import random
import struct
import sys
import zipfile
import zlib
import io
import re


def u16(v): return struct.pack(">H", v & 0xFFFF)
def u32(v): return struct.pack(">I", v & 0xFFFFFFFF)


def make_hello(plen, host):
    """A ClientHello of exactly plen bytes: server name early, then padding."""
    hl = len(host)
    b = bytearray()
    b += b"\x16\x03\x01" + u16(plen - 5)
    b += b"\x01" + bytes([(plen - 9) >> 16 & 255, (plen - 9) >> 8 & 255, (plen - 9) & 255])
    b += b"\x03\x03" + bytes((i * 7) & 255 for i in range(32))
    b += b"\x20" + bytes((0x80 + i) & 255 for i in range(32))
    b += b"\x00\x04\x13\x01\x13\x02" + b"\x01\x00"
    b += u16(plen - len(b) - 2)
    b += b"\x00\x00" + u16(hl + 5) + u16(hl + 3) + b"\x00" + u16(hl) + host.encode()
    b += b"\x00\x15" + u16(plen - len(b) - 2)
    while len(b) < plen:
        b.append((len(b) * 31 + 7) & 255)
    return bytes(b[:plen])


def http_req(host, method="GET"):
    return (f"{method} / HTTP/1.1\r\nHost: {host}\r\nUser-Agent: x\r\nAccept: */*\r\n\r\n").encode()


def ip4_tcp(payload, tcphl=20, sport=50123, dport=443, seq=0xFFFFFE00, ttl=128):
    tcp = bytearray(tcphl)
    tcp[0:2] = u16(sport); tcp[2:4] = u16(dport); tcp[4:8] = u32(seq); tcp[8:12] = u32(0x01020304)
    tcp[12] = (tcphl // 4) << 4; tcp[13] = 0x18; tcp[14:16] = u16(512)
    if tcphl == 32:
        tcp[20:24] = bytes([1, 1, 8, 10]); tcp[24:28] = u32(123456); tcp[28:32] = u32(654321)
    ip = bytearray(20)
    ip[0] = 0x45; ip[2:4] = u16(20 + tcphl + len(payload)); ip[4:6] = u16(0x4242); ip[6] = 0x40
    ip[8] = ttl; ip[9] = 6; ip[12:16] = bytes([10, 0, 0, 2]); ip[16:20] = bytes([93, 184, 216, 34])
    return bytes(ip + tcp) + payload


def ip6_tcp(payload, tcphl=20, sport=50123, dport=443, seq=0xFFFFFE00, hop=64):
    tcp = bytearray(tcphl)
    tcp[0:2] = u16(sport); tcp[2:4] = u16(dport); tcp[4:8] = u32(seq); tcp[8:12] = u32(0x01020304)
    tcp[12] = (tcphl // 4) << 4; tcp[13] = 0x18; tcp[14:16] = u16(512)
    ip = bytearray(40)
    ip[0] = 0x60; ip[1:4] = bytes([0x0a, 0xbc, 0xde]); ip[4:6] = u16(tcphl + len(payload)); ip[6] = 6; ip[7] = hop
    ip[8:12] = bytes([0x20, 0x01, 0x0d, 0xb8]); ip[23] = 5
    ip[24:28] = bytes([0x20, 0x01, 0x0d, 0xb8]); ip[39] = 9
    return bytes(ip + tcp) + payload


def dns_question(name="discord.com", qtype=1, txid=0x1234):
    q = u16(txid) + u16(0x0100) + u16(1) + u16(0) + u16(0) + u16(0)
    for l in name.split("."):
        q += bytes([len(l)]) + l.encode()
    return q + b"\x00" + u16(qtype) + u16(1)


def dns_answer(name="discord.com", ips=((162, 159, 137, 232),), rcode=0, txid=0x1234, v6=None):
    m = bytearray(u16(txid) + u16(0x8180 | rcode) + u16(1) + u16(len(ips) + (1 if v6 else 0)) + u16(0) + u16(0))
    for l in name.split("."):
        m += bytes([len(l)]) + l.encode()
    m += b"\x00" + u16(1) + u16(1)
    for ip in ips:
        m += b"\xc0\x0c" + u16(1) + u16(1) + u32(60) + u16(4) + bytes(ip)
    if v6:
        m += b"\xc0\x0c" + u16(28) + u16(1) + u32(60) + u16(16) + bytes(v6)
    return bytes(m)


def make_pe(plus, rsrc_raw, version):
    """The minimal PE of tests/updpkg_test.c make_pe: .text with a decoy
    VS_FIXEDFILEINFO and .rsrc holding the real VERSIONINFO."""
    b = bytearray(0x600)
    PE_OPT = 0x58
    text_raw, rsz = 0x1A0, 0x58 + 92
    opt_size = 0xF0 if plus else 0xE0
    dd = PE_OPT + (112 if plus else 96)
    def p16(o, v): b[o:o + 2] = struct.pack("<H", v)
    def p32(o, v): b[o:o + 4] = struct.pack("<I", v & 0xFFFFFFFF)
    b[0:2] = b"MZ"; p32(0x3C, 0x40); b[0x40:0x44] = b"PE\0\0"
    p16(0x44, 0x8664 if plus else 0x14C); p16(0x46, 2); p16(0x54, opt_size)
    p16(PE_OPT, 0x20B if plus else 0x10B)
    p32(dd - 4, 16); p32(dd + 16, 0x3000); p32(dd + 20, rsz)
    s = PE_OPT + opt_size
    b[s:s + 5] = b".text"
    p32(s + 8, 0x40); p32(s + 12, 0x1000); p32(s + 16, 0x40); p32(s + 20, text_raw)
    s += 40
    b[s:s + 5] = b".rsrc"
    p32(s + 8, rsz); p32(s + 12, 0x3000); p32(s + 16, rsz); p32(s + 20, rsrc_raw)
    p32(text_raw + 4, 0xFEEF04BD); p32(text_raw + 8, 0x10000)
    p32(text_raw + 12, 0x00090009); p32(text_raw + 16, 0x00090009)
    r = rsrc_raw
    p16(r + 14, 1); p32(r + 0x10, 16); p32(r + 0x14, 0x80000000 | 0x18)
    p16(r + 0x18 + 14, 1); p32(r + 0x28, 1); p32(r + 0x2C, 0x80000000 | 0x30)
    p16(r + 0x30 + 14, 1); p32(r + 0x40, 0x409); p32(r + 0x44, 0x48)
    p32(r + 0x48, 0x3000 + 0x58); p32(r + 0x4C, 92)
    v = r + 0x58
    p16(v, 92); p16(v + 2, 52)
    for i, ch in enumerate(b"VS_VERSION_INFO\0"):
        b[v + 6 + 2 * i] = ch
    p32(v + 40, 0xFEEF04BD); p32(v + 44, 0x10000)
    p32(v + 48, version >> 32); p32(v + 52, version & 0xFFFFFFFF)
    return bytes(b[:v + 92])


def make_zip(files, method):
    bio = io.BytesIO()
    with zipfile.ZipFile(bio, "w", method) as z:
        for name, data in files:
            zi = zipfile.ZipInfo(name, date_time=(2026, 11, 15, 0, 0, 0))   # fixed: no current time in the output
            zi.compress_type = method
            zi.external_attr = 0o644 << 16
            z.writestr(zi, data)
    return bio.getvalue()


def write(outdir, target, seeds):
    d = os.path.join(outdir, target)
    os.makedirs(d, exist_ok=True)
    for i, s in enumerate(seeds):
        with open(os.path.join(d, "seed-%03d.bin" % i), "wb") as f:
            f.write(s)


def dohcert_vectors():
    """The CERT_* arrays of tests/dohcert_vectors.h, as bytes, in file order."""
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "dohcert_vectors.h")
    with open(path, encoding="ascii") as f:
        text = f.read()
    out = []
    for m in re.finditer(r"static const unsigned char CERT_\w+\[(\d+)\] = \{([^}]*)\};", text):
        b = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{2})", m.group(2)))
        if len(b) != int(m.group(1)):
            raise ValueError("dohcert_vectors.h: length mismatch")
        out.append(b)
    return out


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    out = sys.argv[1]
    rnd = random.Random(20261115)

    hello = make_hello(517, "discord.com")
    hello_big = make_hello(1800, "discord.com")
    http = http_req("example.com:80")

    # fuzz_proto: [flags][off 2][len 2] payload
    pr = []
    for flags in (0, 3, 7 | 0x10, 3 | 8):
        pr.append(bytes([flags, 0, 100, 0, 100]) + hello)
    pr.append(bytes([3, 0, 0, 0, 0]) + http)
    pr.append(bytes([2, 0, 0, 0, 0]) + http_req("a.b", "POST"))
    pr.append(bytes([1, 0, 0, 0, 0]) + hello[:60])
    pr.append(bytes([0, 0, 0, 0, 0]) + b"\x16\x03\x01\x00\x05\x01")
    pr.append(bytes([0, 0, 0, 0, 0]) + bytes(rnd.randrange(256) for _ in range(80)))
    write(out, "fuzz_proto", pr)

    # fuzz_udpdpi: 14-byte header then the datagram
    def uh(flags, ncap=200, port=443, plen=100, cap=300, ttl=5, n=4):
        return bytes([flags, ncap]) + u16(port) + u16(plen) + u16(cap) + bytes([ttl]) + bytes(4) + bytes([n])
    quic = b"\xc3" + u32(1) + b"\x08" + bytes(range(8)) + bytes(rnd.randrange(256) for _ in range(1200))
    disc = b"\x00\x01\x00\x46" + bytes(70)
    stun = b"\x00\x01\x00\x04\x21\x12\xa4\x42" + bytes(12) + b"\x00\x00\x00\x00"
    ud = [uh(7) + quic, uh(3, port=50001) + disc, uh(1, port=3478) + stun,
          uh(2, ncap=20, port=19305, plen=300, cap=100) + bytes(rnd.randrange(256) for _ in range(40)),
          uh(7, plen=1480, cap=1500, n=40) + bytes(rnd.randrange(256) for _ in range(60)),
          uh(0) + b"\x40" + bytes(30)]
    write(out, "fuzz_udpdpi", ud)

    # fuzz_desync: [h0..h10] packet. presets of the app, then the odd modes
    def dh(split, mode, pos, ovl, flags, ttl=5, ipid=0x7ff0, pat=0x61, fpat=0xCC):
        return bytes([split, mode, pos, ovl & 255, ovl >> 8]) + bytes([pat, fpat, flags, ttl]) + u16(ipid)
    DECOY, GROW, NAMES, TLSREC = 2, 4, 8, 1
    pkts = [ip4_tcp(hello), ip4_tcp(make_hello(1460, "discord.com")), ip4_tcp(hello_big),
            ip4_tcp(make_hello(4000, "discord.com")), ip4_tcp(hello, tcphl=32), ip6_tcp(hello),
            ip6_tcp(hello_big), ip4_tcp(http, dport=80), ip4_tcp(make_hello(64000, "discord.com"))]
    dsy = []
    for p in pkts:
        dsy.append(dh(2, 0, 2, 0, 0) + p)                              # preset 0: cut after 2, reversed, no decoy
        dsy.append(dh(1, 0, 2, 0, DECOY) + p)                          # decoy + cut
    dsy.append(dh(1, 0, 0, 0, TLSREC | DECOY | GROW) + pkts[0])        # TLS record split, translation accepted
    dsy.append(dh(1, 0, 0, 0, TLSREC | DECOY | GROW | NAMES) + pkts[2])
    dsy.append(dh(1, 0, 0, 0, TLSREC | GROW) + pkts[3])
    dsy.append(dh(1, 2, 0, 0, DECOY) + pkts[0])                        # fakeddisorder at the name
    dsy.append(dh(1, 1, 2, 0, DECOY | NAMES) + pkts[1])                # fakedsplit
    dsy.append(dh(1, 0, 0, 10, DECOY) + pkts[0])                       # sequence overlap
    dsy.append(dh(0, 0, 0, 300, DECOY | NAMES) + pkts[2])
    dsy.append(dh(0, 0, 0, 0, DECOY) + pkts[0])                        # decoy only
    write(out, "fuzz_desync", dsy)

    # fuzz_dns: [h0..h13] question answer
    def nh(flags, qlen, local=0xC0A80102, lport=40000, resolver=0x08080808, rport=0, order=0):
        return bytes([flags]) + u32(local) + u16(lport) + u32(resolver) + bytes([rport, order, qlen])
    q = dns_question()
    dn = []
    for flags in (1 | 4, 1 | 4 | 8, 1 | 4 | 16, 4, 1 | 2 | 4, 1 | 4 | 32):
        for order in (0, 2, 3):
            dn.append(nh(flags, len(q), order=order) + q + dns_answer())
    for order in (0, 1, 3, 4):          # the asked resolver answers first from order 1 on
        dn.append(nh(1 | 4, len(q), order=order) + q + dns_answer(ips=((192, 168, 1, 20),)))          # public resolver, LAN answer
        dn.append(nh(1 | 4, len(q), resolver=0xC0A80101, order=order) + q + dns_answer(ips=((192, 168, 1, 20),)))   # local resolver
    dn.append(nh(1 | 4, len(q), order=1) + q + dns_answer(ips=((195, 175, 254, 2),)))               # block page from a public resolver
    dn.append(nh(1 | 4, len(q), order=1) + q + dns_answer(ips=((127, 0, 0, 1),)))
    dn.append(nh(1 | 4, len(q)) + q + dns_answer(rcode=3, ips=()))
    dn.append(nh(1 | 4, len(q)) + q + dns_answer(ips=((195, 175, 254, 2),)))
    dn.append(nh(1 | 4, len(q)) + q + dns_answer(ips=((10, 0, 0, 1), (1, 2, 3, 4)), v6=bytes(range(16))))
    dn.append(nh(1 | 2 | 4, len(q)) + q + dns_answer(ips=(), v6=bytes([0x26, 0x06, 0x47] + [0] * 12 + [1])))
    # MODEL mode (h0 bit 7; bit0 IPv6, bit1 holding): events [op | slot << 3] [param]
    def ev(op, slot, p):
        return bytes([op | (slot << 3), p])
    for v6 in (0, 1):
        h0 = bytes([0x80 | 2 | v6])
        dn.append(h0 + ev(0, 0, 1) + ev(1, 0, 0) + ev(3, 0, 20) + ev(2, 0, 5))     # held, the VPN answer wins
        dn.append(h0 + ev(0, 1, 2) + ev(1, 1, 0) + ev(2, 1, 8))                    # held, block page releases it
        dn.append(h0 + ev(0, 2, 1) + ev(1, 2, 0) + ev(5, 0, 10) + ev(2, 2, 5))     # held, runs out, late answer
        dn.append(h0 + ev(0, 3, 0) + ev(1, 3, 2) + ev(2, 3, 5))                    # NODATA: never held
        silent = b""
        for i in range(4):                                                         # three misses, then silent
            silent += ev(0, i, 1) + ev(1, i, 0) + ev(5, 0, 10)
        dn.append(h0 + silent + ev(0, 4, 1) + ev(2, 4, 0) + ev(1, 4, 0) + ev(0, 5, 1) + ev(1, 5, 0))   # its NXDOMAIN first, the clean one second: reset (M9c)
        dn.append(h0 + silent + ev(5, 0, 255) + ev(5, 0, 190) + ev(0, 4, 1) + ev(1, 4, 0))   # 29.3 s after the last miss: still silent
        dn.append(h0 + ev(0, 0, 1) + ev(5, 0, 77) + ev(0, 0, 1) + ev(5, 0, 22) + ev(1, 0, 0))   # retransmitted after 5 s: lives on (K2)
        dn.append(h0 + silent + ev(0, 4, 1) + ev(2, 4, 5) + ev(0, 5, 1) + ev(1, 5, 0))   # an answer to another name: still silent (M9)
        dn.append(h0 + silent + ev(5, 0, 255) + ev(5, 0, 255) + ev(0, 4, 1) + ev(1, 4, 0) + ev(3, 0, 10) + ev(2, 4, 5))   # 30 s later: a probe, the answer wins
        dn.append(h0 + silent + ev(5, 0, 255) + ev(5, 0, 255) + ev(0, 4, 1) + ev(1, 4, 0) + ev(3, 0, 40)
                  + ev(0, 5, 1) + ev(1, 5, 0))                                       # the probe runs out: silent again
        dn.append(h0 + ev(0, 5, 1) + ev(3, 0, 100) + ev(0, 5, 1) + ev(2, 5, 5) + ev(1, 5, 0))   # retransmission
    write(out, "fuzz_dns", dn)

    # fuzz_exclude: [flags][len 2] list-file dns
    lst = b"\xef\xbb\xbf# banks\r\nexample.com\r\nBank.Example.org.\nfoo.bar # c\n\n  baz.net\n"
    ex = []
    for flags in (0, 1, 2, 4, 5, 6):
        ans = dns_answer("fuzz.example.com", ips=((93, 184, 216, 34), (1, 2, 3, 4)))
        ex.append(bytes([flags]) + u16(len(lst)) + lst + ans)
    ex.append(bytes([5]) + u16(0) + dns_answer("garanti.com.tr", ips=((9, 9, 9, 9),), v6=bytes(range(16))))
    ex.append(bytes([0]) + u16(5) + b"a\x00b\ncd" + bytes(40))
    write(out, "fuzz_exclude", ex)
    write(out, "fuzz_exclude_list", ex)

    # fuzz_updpkg: [mode][a][b] bytes
    exe = make_pe(False, 0x400, 0x0002000000010007)
    exe64 = make_pe(True, 0x400, 0x0002000000000002)
    text = (b"TurkishDPI update test. " * 40)[:480]                    # 480 = 3 * 160
    text += b"x" * ((-len(text)) % 3)
    sums = ("\n".join(f"{'%064x' % rnd.getrandbits(256)}  TurkishDPI-v2.0.2-{a}.zip" for a in ("x64", "x86")) +
            "\n" + f"{'%064x' % rnd.getrandbits(256)} *SHA256SUMS.txt\r\n").encode()
    up = [bytes([0, 0, 0]) + t for t in (b"v2.0.2", b"v2.0.2-rc1", b"v02.0.1", b"v1.2", b"v65535.65535.65535", b"v65536.1.1", b"")]
    up.append(bytes([1, 0, 1]) + sums)
    up.append(bytes([1, 25, 0]) + sums + b"TurkishDPI-v2.0.2-x86.zip")
    for method in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
        z = make_zip([("TurkishDPI-v2.0.2-x64/TurkishDPI.exe", exe), ("TurkishDPI-v2.0.2-x64/NOTICE", b"notice\n" * 20)], method)
        up.append(bytes([2, 0, 1]) + z)
        up.append(bytes([2, 6, 0]) + z + b"NOTICE")
    for level in (0, 1, 6, 9):
        c = zlib.compressobj(level, zlib.DEFLATED, -15)
        raw = c.compress(text) + c.flush()
        want = len(text) // 3
        up.append(bytes([3, want >> 8, want & 255]) + raw)
    c = zlib.compressobj(9, zlib.DEFLATED, -15, 9, zlib.Z_HUFFMAN_ONLY)
    up.append(bytes([3, 0, 160]) + c.compress(text) + c.flush())
    up.append(bytes([4, 0, 0]) + exe)
    up.append(bytes([4, 0, 0]) + exe64)
    up.append(bytes([5, 0, 0]) + text)
    write(out, "fuzz_updpkg", up)

    # fuzz_diag: six int16 (sys_n, sys_bogus, clean_n, tcp_tried, tcp_ok, https_ok)
    dg = [struct.pack("<6h", *v) for v in (
        (2, 0, 2, 0, 0, 1), (0, 0, 0, 0, 0, 0), (1, 1, 2, 2, 0, 0), (1, 1, 2, 1, 1, 0),
        (0, 0, 2, 1, 1, 0), (2, 0, 2, 1, 1, 0), (2, 1, 2, 1, 1, 0), (-1, 5, -3, -2, 7, 0))]
    write(out, "fuzz_diag", dg)

    # fuzz_rawscope: [h0][h1][h2][seq 4][addr 16] payload
    def rh(flags, addr=bytes([93, 184, 216, 34]) + bytes(12), seq=1000):
        return bytes([flags, 1, 2]) + u32(seq) + addr
    alert = b"\x15\x03\x03\x00\x02\x02\x28"
    enc = b"\x17\x03\x03\x00\x13" + bytes(19)
    ccs = b"\x14\x03\x03\x00\x01\x01"
    rs = [rh(2) + alert, rh(2) + enc, rh(2) + ccs + enc, rh(3, addr=bytes([0x20, 0x01, 0x0d, 0xb8]) + bytes(12)) + alert,
          rh(2) + hello[:200], rh(0, addr=bytes([10, 1, 2, 3]) + bytes(12)) + b"abc",
          rh(1, addr=b"\xff\xff" + bytes(14)) + b"\x16\x03\x03"]
    write(out, "fuzz_rawscope", rs)

    # fuzz_xlate: [growth][ins offset 4][flags] tcp header + payload
    def th(ack, opts=b"", flags=0x10, seq=0x1000):
        hl = 20 + len(opts)
        return u16(443) + u16(50123) + u32(seq) + u32(ack) + bytes([hl // 4 << 4, flags]) + u16(1000) + bytes(4) + opts
    sack = lambda *e: b"\x01\x01\x05" + bytes([2 + 4 * len(e)]) + b"".join(u32(x) for x in e)
    ts = b"\x01\x01\x08\x0a" + bytes(8)
    xl = [bytes([5]) + u32(-3) + bytes([2]) + th(0x5000) + b"data",
          bytes([5]) + u32(-100) + bytes([2]) + th(0x5000, sack(0x4f9e, 0x4fa1, 0x5005, 0x6005)),
          bytes([5]) + u32(-100) + bytes([2]) + th(0x5000, ts + sack(0x4f00, 0x4f9d, 0x4f9e, 0x4fa3, 0x5005, 0x6005)),
          bytes([5]) + u32(0) + bytes([3]) + th(0, flags=0x18, seq=0x2000) + b"x",
          bytes([5]) + u32(-1) + bytes([2]) + th(0x5000, b"\x05\x09" + bytes(10)),
          bytes([5]) + u32(5) + bytes([0]) + th(0x5000, b"\x00" * 4)]
    write(out, "fuzz_xlate", xl)

    # fuzz_dnswire: [mode] bytes (0 answer check, 1 name read, 2 certificate, 3 one SAN name)
    def der(tag, body):
        n = len(body)
        if n < 0x80:
            ln = bytes([n])
        elif n < 0x100:
            ln = bytes([0x81, n])
        else:
            ln = bytes([0x82, n >> 8, n & 0xff])
        return bytes([tag]) + ln + body
    def rdn_cn(cn):
        return der(0x30, der(0x31, der(0x30, der(0x06, b"\x55\x04\x03") + der(0x0c, cn))))
    def cert(cn, sans):
        ext = b""
        if sans is not None:
            gn = b"".join(der(0x82, x) for x in sans)
            ext = der(0xa3, der(0x30, der(0x30, der(0x06, b"\x55\x1d\x11") + der(0x04, der(0x30, gn)))))
        alg = der(0x30, der(0x06, b"\x2a\x86\x48\xce\x3d\x04\x03\x02"))
        tbs = der(0x30, der(0xa0, der(0x02, b"\x02")) + der(0x02, b"\x01") + alg + rdn_cn(b"ca") +
                  der(0x30, der(0x17, b"250101000000Z") + der(0x17, b"350101000000Z")) + rdn_cn(cn) +
                  der(0x30, alg + der(0x03, b"\x00\x04" + bytes(64))) + ext)
        return der(0x30, tbs + alg + der(0x03, b"\x00" + bytes(70)))
    dw = [bytes([0]) + dns_answer(txid=0), bytes([4]) + dns_answer(),
          bytes([0]) + dns_answer(txid=0, ips=((195, 175, 254, 2),)), bytes([0]) + dns_answer(txid=0, rcode=3, ips=()),
          bytes([1]) + dns_answer(), bytes([1]) + dns_question("a." * 60 + "com"),
          bytes([2]) + cert(b"dns.google", [b"dns.google", b"*.dns.google.com"]),
          bytes([2]) + cert(b"cloudflare-dns.com", None), bytes([2]) + cert(b"x", [b"dns.google\x00x"]),
          bytes([3]) + b"dns.google", bytes([3]) + b"*.dns.google", bytes([3]) + b"DNS.Google"]
    # the eleven real certificates of tests/dohcert_vectors.h (OpenSSL-made), mode 2
    certs = dohcert_vectors()
    if len(certs) != 11:
        print("expected 11 certificates in dohcert_vectors.h, found %d" % len(certs), file=sys.stderr)
        return 1
    dw += [bytes([2]) + c for c in certs]
    write(out, "fuzz_dnswire", dw)

    total = sum(len(fs) for _, _, fs in os.walk(out))
    print("corpus written to", out, "(%d files)" % total)
    return 0


if __name__ == "__main__":
    sys.exit(main())
