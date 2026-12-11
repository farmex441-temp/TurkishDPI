"""Generate src/app/ui_tokens.h from docs/design/tokens.json.

Plain Python 3, no third-party packages. Run from the repo root:

    python -I tools/gen_ui_tokens.py            # (re)write the header
    python -I tools/gen_ui_tokens.py --check    # exit 1 if the committed header is stale

Optional: --tokens <json> --out <header> (defaults below).

Naming (docs/design/V3-SPEC.md section 1): the token name upper-cased, "." and
"-" turned into "_", prefixed with TOK_:

    color.dark.text.secondary  ->  TOK_COLOR_DARK_TEXT_SECONDARY
    motion.duration.text-out   ->  TOK_MOTION_DURATION_TEXT_OUT

Values:
    "#rrggbb"   ->  0xRRGGBB (an unsigned constant in the usual web order; use
                    TOK_COLORREF() for a Win32 COLORREF, which is 0x00BBGGRR)
    integers    ->  integer constants
    fractions   ->  double constants (curve control points, stroke widths)

A name must be lower-case letters, digits, ".", "-" and give a C name of only
[A-Z0-9_] (no leading/trailing/double separators); two names that map to the
same C name, a key that appears twice in the JSON, and values of any other
type are errors. The output is deterministic (sorted by name, LF line endings), so the
check mode is a plain byte comparison.
"""
import json
import os
import re
import sys

DEFAULT_TOKENS = "docs/design/tokens.json"
DEFAULT_OUT = "src/app/ui_tokens.h"
HEX_RE = re.compile(r"^#[0-9a-fA-F]{6}$")
NAME_RE = re.compile(r"^[a-z0-9]+(?:[.-][a-z0-9]+)*$")
C_NAME_RE = re.compile(r"^TOK_[A-Z0-9_]+$")


def no_duplicates(pairs):
    """object_pairs_hook: json.load silently keeps the last of two equal keys"""
    d = {}
    for k, v in pairs:
        if k in d:
            raise SystemExit("gen_ui_tokens: duplicate key %r in the tokens file" % k)
        d[k] = v
    return d


def c_name(token):
    return "TOK_" + token.upper().replace(".", "_").replace("-", "_")


def c_number(v):
    if isinstance(v, bool):
        raise ValueError("boolean")
    if isinstance(v, int):
        return "%d" % v
    if isinstance(v, float):
        if v.is_integer():
            return "%d" % int(v)
        r = repr(v)
        if "e" in r or "E" in r:
            raise ValueError("exponent notation")
        return r
    raise ValueError("not a number")


def generate(tokens_path):
    with open(tokens_path, "r", encoding="utf-8") as f:
        data = json.load(f, object_pairs_hook=no_duplicates)
    if not isinstance(data, dict):
        raise SystemExit("%s: top level must be an object" % tokens_path)
    seen = {}
    lines = []
    errors = []
    for k in sorted(data):
        v = data[k]
        if not NAME_RE.match(k):
            errors.append("bad token name %r" % k)
            continue
        n = c_name(k)
        if not C_NAME_RE.match(n):
            errors.append("token name %r gives %r, not a C identifier" % (k, n))
            continue
        if n in seen:
            errors.append("%r and %r both become %s" % (seen[n], k, n))
            continue
        seen[n] = k
        if isinstance(v, str):
            if not HEX_RE.match(v):
                errors.append("%s: string value %r is not #rrggbb" % (k, v))
                continue
            val = "0x%sU" % v[1:].upper()
        else:
            try:
                val = c_number(v)
            except ValueError as e:
                errors.append("%s: value %r: %s" % (k, v, e))
                continue
        lines.append("#define %-48s %-10s /* %s */" % (n, val, k))
    if errors:
        for e in errors:
            print("gen_ui_tokens: " + e, file=sys.stderr)
        raise SystemExit(1)
    src = tokens_path.replace("\\", "/")
    head = [
        "/*",
        " * GENERATED FILE - do not edit. Source: %s" % src,
        " * Generator: tools/gen_ui_tokens.py (python -I tools/gen_ui_tokens.py;",
        " * --check exits 1 when this file differs from what it would write).",
        " *",
        " * Colours are 0xRRGGBB (web order). Win32 wants COLORREF = 0x00BBGGRR:",
        " * use TOK_COLORREF(TOK_COLOR_...). Sizes are logical px at 96 DPI, motion",
        " * durations are ms. No Win32 header is needed here.",
        " */",
        "#ifndef TURKISHDPI_UI_TOKENS_H",
        "#define TURKISHDPI_UI_TOKENS_H",
        "",
        "/* 0xRRGGBB -> 0x00BBGGRR (the layout of Win32's RGB() / COLORREF) */",
        "#define TOK_COLORREF(rgb) ((unsigned long)((((unsigned long)(rgb) >> 16) & 0xFFUL) | \\",
        "                                           ((unsigned long)(rgb) & 0xFF00UL) | \\",
        "                                           (((unsigned long)(rgb) & 0xFFUL) << 16)))",
        "",
    ]
    tail = ["", "#endif", ""]
    return "\n".join(head + lines + tail)


def main(argv):
    check = False
    tokens = DEFAULT_TOKENS
    out = DEFAULT_OUT
    i = 1
    while i < len(argv):
        a = argv[i]
        if a == "--check":
            check = True
        elif a == "--tokens" and i + 1 < len(argv):
            i += 1
            tokens = argv[i]
        elif a == "--out" and i + 1 < len(argv):
            i += 1
            out = argv[i]
        else:
            print("usage: gen_ui_tokens.py [--check] [--tokens FILE] [--out FILE]", file=sys.stderr)
            return 2
        i += 1
    text = generate(tokens).encode("utf-8")
    if check:
        try:
            with open(out, "rb") as f:
                cur = f.read()
        except OSError:
            cur = None
        if cur != text:
            print("%s is stale: run python -I tools/gen_ui_tokens.py" % out)
            return 1
        print("%s is up to date" % out)
        return 0
    tmp = out + ".tmp"
    with open(tmp, "wb") as f:
        f.write(text)
    os.replace(tmp, out)
    print("wrote %s" % out)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
