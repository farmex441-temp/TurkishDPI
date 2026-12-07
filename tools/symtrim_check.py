#!/usr/bin/env python3
"""Check the post-link symbol trim of TurkishDPI.exe (see the Makefile).

    python3 -I tools/symtrim_check.py LINKED.exe TRIMMED.exe

GCC's -ffunction-sections gives every function its own input sections
(.text$name, .xdata$name, .pdata$name); GNU ld keeps one COFF section symbol
per input section in the exe's symbol table - three records with no
information per function. The Makefile removes exactly those with objcopy.
This script proves that nothing else changed and fails (exit 1) otherwise:

  * every byte of the file up to the symbol table (headers, section table,
    all section contents) is identical, except NumberOfSymbols and the PE
    CheckSum (objcopy may recompute it) and the fill a section's file data
    gets after its VirtualSize (0x00 or 0xCC); so TimeDateStamp, layout and
    every section's bytes are unchanged;
  * nothing but zero padding (< 512 bytes) follows the string table;
  * the symbols of TRIMMED are exactly those of LINKED minus the removed
    section symbols (compared as a multiset of name, value, section, type,
    storage class and aux count - objcopy may reorder symbols and renumber
    aux references), and no .text$/.xdata$/.pdata$ symbol is left;
  * so every function name (type DT_FCN) is still there: the counts are
    printed.

Pure Python, standard library only, no Win32: runs in CI (Ubuntu) and locally.
"""
import collections
import os
import re
import struct
import sys

TRIM = re.compile(rb'^\.(text|xdata|pdata)\$')


def fail(msg):
    sys.stderr.write('symtrim_check: ERROR: %s\n' % msg)
    sys.exit(1)


def parse(path):
    with open(path, 'rb') as f:
        d = f.read()
    if len(d) < 0x40 or d[:2] != b'MZ':
        fail('%s: not an MZ/PE file' % path)
    pe = struct.unpack_from('<I', d, 0x3c)[0]
    if d[pe:pe + 4] != b'PE\0\0':
        fail('%s: no PE signature' % path)
    fh = pe + 4
    (machine, nsec, _ts, symptr, nsym,
     optsz, _ch) = struct.unpack_from('<HHIIIHH', d, fh)
    if symptr == 0 or nsym == 0:
        fail('%s: no COFF symbol table (was the exe stripped?)' % path)
    strtab = symptr + nsym * 18
    if strtab + 4 > len(d):
        fail('%s: symbol table runs past the end of the file' % path)
    strsz = struct.unpack_from('<I', d, strtab)[0]
    if strtab + strsz > len(d):
        fail('%s: string table runs past the end of the file' % path)
    # only zero padding may follow (some linkers pad the file to 512 bytes)
    tail = d[strtab + strsz:]
    if len(tail) >= 512 or tail.strip(b'\0'):
        fail('%s: %d bytes of data after the string table (expected none)'
             % (path, len(tail)))
    syms = []
    i = 0
    while i < nsym:
        o = symptr + i * 18
        raw = d[o:o + 8]
        if raw[:4] == b'\0\0\0\0':
            off = struct.unpack_from('<I', raw, 4)[0]
            if off < 4 or off >= strsz:
                fail('%s: symbol %d: bad string table offset' % (path, i))
            end = d.find(b'\0', strtab + off, strtab + strsz)
            if end < 0:
                fail('%s: symbol %d: unterminated name' % (path, i))
            name = d[strtab + off:end]
        else:
            name = raw.rstrip(b'\0')
        value, scnum, typ, sclass, naux = struct.unpack_from('<IhHBB', d, o + 8)
        syms.append((name, value, scnum, typ, sclass, naux))
        i += 1 + naux
    if i != nsym:
        fail('%s: aux records run past NumberOfSymbols' % path)
    # header fields that may legitimately differ: NumberOfSymbols, CheckSum
    masked = bytearray(d[:symptr])
    masked[fh + 12:fh + 16] = b'\0\0\0\0'
    opt = fh + 20
    if optsz >= 68:
        masked[opt + 64:opt + 68] = b'\0\0\0\0'
    # the file padding of a section after its VirtualSize is not section
    # content: llvm-objcopy refills it with 0xCC, GNU objcopy copies it.
    # It is masked, but may only hold a uniform 0x00 or 0xCC fill.
    sh = opt + optsz
    for k in range(nsec):
        vsize, _va, rsize, rptr = struct.unpack_from('<IIII', d, sh + 40 * k + 8)
        if rsize and vsize < rsize and rptr + rsize <= symptr:
            pad = d[rptr + vsize:rptr + rsize]
            if pad.strip(b'\0') and pad.strip(b'\xcc'):
                fail('%s: section %d: padding after VirtualSize is not a plain fill'
                     % (path, k))
            masked[rptr + vsize:rptr + rsize] = bytes(rsize - vsize)
    return {'path': path, 'size': len(d), 'symptr': symptr, 'nsym': nsym,
            'syms': syms, 'head': bytes(masked)}


def is_func(s):
    return (s[3] & 0x30) == 0x20       # derived type DT_FCN


def main(argv):
    if len(argv) != 3:
        sys.stderr.write(__doc__)
        return 2
    a = parse(argv[1])
    b = parse(argv[2])
    if a['symptr'] != b['symptr']:
        fail('PointerToSymbolTable moved (0x%x -> 0x%x): the image was re-laid out'
             % (a['symptr'], b['symptr']))
    if a['head'] != b['head']:
        n = next(k for k in range(len(a['head'])) if a['head'][k] != b['head'][k])
        fail('headers or section bytes differ, first at file offset 0x%x' % n)
    left = [s for s in b['syms'] if TRIM.match(s[0])]
    if left:
        fail('%d .text$/.xdata$/.pdata$ symbols left, e.g. %r'
             % (len(left), left[0][0]))
    removed = collections.Counter(s for s in a['syms'] if TRIM.match(s[0]))
    kept = collections.Counter(s for s in a['syms'] if not TRIM.match(s[0]))
    after = collections.Counter(b['syms'])
    if kept != after:
        lost = kept - after
        extra = after - kept
        fail('symbol set changed beyond the trim: %d lost (e.g. %r), %d new (e.g. %r)'
             % (sum(lost.values()), next(iter(lost), None),
                sum(extra.values()), next(iter(extra), None)))
    fa = sum(1 for s in a['syms'] if is_func(s))
    fb = sum(1 for s in b['syms'] if is_func(s))
    if fa != fb or fa == 0:
        fail('function symbols %d -> %d' % (fa, fb))
    # CI sets SYMTRIM_REQUIRE=1: with GNU ld there must be something to remove,
    # otherwise the pattern stopped matching and the trim silently saves nothing.
    if os.environ.get('SYMTRIM_REQUIRE') == '1' and not removed:
        fail('no .text$/.xdata$/.pdata$ symbol was found (SYMTRIM_REQUIRE=1)')
    print('symtrim_check: ok: %d section symbols removed, %d function names kept, '
          '%d -> %d bytes' % (sum(removed.values()), fb, a['size'], b['size']))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
