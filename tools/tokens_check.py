"""Check docs/design/tokens.json: names, value types and WCAG 2.x contrast.

Plain Python 3, no third-party packages. Run from the repo root:

    python -I tools/tokens_check.py [path/to/tokens.json]

Exit code 0 when every rule passes, 1 on any failure (each failure printed).

The contrast pairs below are the rules from docs/design/V3-SPEC.md: text
>= 4.5:1 on every surface it can sit on; display text, control borders, the
focus ring, switch tracks/knobs and status glyphs >= 3:1 against what they
touch; the busy ring's track (decision 16.8) >= 2:1 against the surfaces
it sits on. Each pair is checked in both themes ("dark" and "light"); "{t}" in a
name is replaced by the theme. High contrast uses system colours only and is
not in the file (see V3-SPEC.md, "High contrast").
"""
import json
import re
import sys

NAME_RE = re.compile(r"^[a-z0-9./-]+$")
HEX_RE = re.compile(r"^#[0-9a-f]{6}$")
THEMES = ("dark", "light")

TEXT = 4.5
NONTEXT = 3.0
BUSY_TRACK = 2.0   # V3-SPEC.md decision 16.8: the busy track is visible, not a control boundary

SURFACES = ["bg.base", "bg.raised", "bg.hover", "bg.pressed"]
TINTS = ["tint.ok", "tint.warn", "tint.error", "tint.busy", "tint.idle"]
STATUS = ["status.ok", "status.warn", "status.error", "status.busy", "status.idle"]

PAIRS = []  # (foreground, background, minimum, why)


def add(fg, bg, minimum, why):
    PAIRS.append((fg, bg, minimum, why))


# Body text of every weight, on every surface and every notice tint.
for fg in ("text.primary", "text.secondary", "text.tertiary"):
    for bg in SURFACES + TINTS:
        add(fg, bg, TEXT, "text")
# Links / text buttons in accent colour sit on base, raised and hover rows.
for bg in ("bg.base", "bg.raised", "bg.hover", "bg.pressed"):
    add("accent", bg, TEXT, "accent text (link, text button)")
# Status words in the result card / details ("engelli" in status.error, etc.)
# sit on raised rows and on their own tint.
for s, t in zip(STATUS, TINTS):
    for bg in ("bg.base", "bg.raised", t):
        add(s, bg, TEXT, "status colour used as text and as glyph")
# Primary (inverse) button label in all its states.
for bg in ("button.primary.bg", "button.primary.hover", "button.primary.pressed"):
    add("button.primary.fg", bg, TEXT, "primary button label")
# Primary button body against the page and against a notice tint.
for bg in ["bg.base", "bg.raised"] + TINTS:
    add("button.primary.bg", bg, NONTEXT, "primary button boundary")
# Destructive (danger) button: label in all its states, body on the page
# (the uninstall confirmation's "Kaldır", decision 16.24).
for bg in ("button.danger.bg", "button.danger.hover", "button.danger.pressed"):
    add("button.danger.fg", bg, TEXT, "danger button label")
for bg in ("bg.base", "bg.raised"):
    add("button.danger.bg", bg, NONTEXT, "danger button boundary")
# Control borders: secondary button, text field, switch-off track.
for bg in SURFACES + TINTS:
    add("border.control", bg, NONTEXT, "control border")
# Focus ring on everything it can surround.
for bg in SURFACES + TINTS:
    add("focus", bg, NONTEXT, "focus ring")
# The ring never touches a filled button: a 2 px gap in the surface colour
# separates them (size.focus.gap), so its neighbours are the surfaces above.
# Switch: on-track vs surface, knob vs on-track, off-knob vs surface.
for bg in ("bg.base", "bg.raised", "bg.hover"):
    add("accent", bg, NONTEXT, "switch on track")
    add("switch.knob-off", bg, NONTEXT, "switch off knob")
add("switch.knob", "accent", NONTEXT, "switch on knob")
add("accent.on", "accent", TEXT, "text on accent")
# Status ring + glyph on the page (the ring sits on bg.base) and the 16 px
# notice glyph on its tint.
for s in STATUS:
    add(s, "bg.base", NONTEXT, "status ring / glyph")
# Busy (indeterminate) ring: the full-circle track under the moving arc is
# border.control (decision 16.8); it sits on the page and, in the 2.x ring
# button, on the raised ring fill.
for bg in ("bg.base", "bg.raised"):
    add("border.control", bg, BUSY_TRACK, "busy ring track (16.8)")
# Site kontrolü's progress bar (V3-SPEC 6.2 "Progress"): the status.busy bar
# against its border.subtle track (the bar on the card, bg.raised, is above).
add("status.busy", "border.subtle", NONTEXT, "progress bar on its track (U3e)")
# Display text (headline) is text.primary on base; already >= 4.5 above.
add("text.primary", "bg.base", NONTEXT, "display text")
# Brand mark: white cut-out on red (logo, tray), decorative but keep 3:1.
add("brand.on", "brand.red", NONTEXT, "brand mark cut-out")


def lin(c):
    c = c / 255.0
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def lum(hexv):
    r, g, b = (int(hexv[i:i + 2], 16) for i in (1, 3, 5))
    return 0.2126 * lin(r) + 0.7152 * lin(g) + 0.0722 * lin(b)


def ratio(a, b):
    la, lb = lum(a), lum(b)
    hi, lo = max(la, lb), min(la, lb)
    return (hi + 0.05) / (lo + 0.05)


def load(path):
    dups = []

    def hook(pairs):
        seen = {}
        for k, v in pairs:
            if k in seen:
                dups.append(k)
            seen[k] = v
        return seen

    with open(path, "r", encoding="utf-8") as f:
        data = json.load(f, object_pairs_hook=hook)
    return data, dups


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else "docs/design/tokens.json"
    data, dups = load(path)
    fails = 0
    for k in dups:
        print("FAIL duplicate token: %s" % k)
        fails += 1
    if not isinstance(data, dict):
        print("FAIL top level must be an object")
        return 1
    for k, v in data.items():
        if not NAME_RE.match(k):
            print("FAIL bad token name: %r" % k)
            fails += 1
        if isinstance(v, bool) or not (isinstance(v, (int, float)) or (isinstance(v, str) and HEX_RE.match(v))):
            print("FAIL bad value for %s: %r (number or #rrggbb only)" % (k, v))
            fails += 1
    # Both themes must define the same colour names.
    names = {}
    for t in THEMES:
        pre = "color.%s." % t
        names[t] = {k[len(pre):] for k in data if k.startswith(pre)}
    for t in THEMES:
        for other in THEMES:
            for n in sorted(names[other] - names[t]):
                print("FAIL color.%s.%s missing (present in %s)" % (t, n, other))
                fails += 1
    checked = 0
    worst = {}
    for t in THEMES:
        for fg, bg, minimum, why in PAIRS:
            kf, kb = "color.%s.%s" % (t, fg), "color.%s.%s" % (t, bg)
            if kf not in data or kb not in data:
                print("FAIL %s: pair %s on %s refers to a missing token" % (t, fg, bg))
                fails += 1
                continue
            r = ratio(data[kf], data[kb])
            checked += 1
            ok = r + 1e-9 >= minimum
            key = (t, why)
            if key not in worst or r < worst[key][0]:
                worst[key] = (r, fg, bg, minimum)
            if not ok:
                print("FAIL %-5s %-24s on %-24s %5.2f < %.1f  (%s)" % (t, fg, bg, r, minimum, why))
                fails += 1
    print("lowest ratio per rule:")
    for (t, why), (r, fg, bg, minimum) in sorted(worst.items()):
        print("  %-5s %-40s %5.2f (min %.1f)  %s on %s" % (t, why, r, minimum, fg, bg))
    print("%d tokens, %d contrast pairs checked, %d failures" % (len(data), checked, fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
