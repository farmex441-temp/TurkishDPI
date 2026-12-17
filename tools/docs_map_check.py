#!/usr/bin/env python3
"""Check that every file of the project has its page under docs/kod/.

Rules (see docs/kod/README.md):
  * every tracked text file under src/, tests/, tools/, .github/ and the
    Makefile has the page docs/kod/<path>.md;
  * every such page starts with a "# " title and has a non-empty
    "**Özet:**" line;
  * a page whose source file no longer exists is an error;
  * every other tracked file (root files, docs/, assets/, icons, pictures)
    is named in docs/kod/BELGELER.md, itself or through a parent folder
    written with a trailing slash, in backticks.

Usage:
  python tools/docs_map_check.py                 check, exit 1 on any finding
  python tools/docs_map_check.py --write-index   also rewrite docs/kod/INDEX.md
  python tools/docs_map_check.py --missing       print only the missing pages

Standard library only; run from anywhere inside the repository.
"""
import os
import re
import subprocess
import sys

PAGES = "docs/kod"
CODE_ROOTS = ("src/", "tests/", "tools/", ".github/")
CODE_FILES = ("Makefile",)
BINARY_EXT = (".ico", ".png", ".bmp", ".jpg", ".jpeg", ".gif")
OWN_PAGES = ("README.md", "INDEX.md", "BELGELER.md")
SUMMARY = re.compile(r"^\*\*Özet:\*\*\s*(\S.*)$", re.M)


def repo_root():
    # bytes decoded as UTF-8 by hand: with text=True Python would use the
    # console code page and break a path that has non-ASCII letters
    out = subprocess.run(["git", "rev-parse", "--show-toplevel"],
                         capture_output=True, check=True)
    return out.stdout.decode("utf-8").strip()


def tracked(root):
    # -c core.quotepath=off: names with non-ASCII characters come out as they are
    out = subprocess.run(["git", "-c", "core.quotepath=off", "ls-files",
                          "--cached", "--others", "--exclude-standard"],
                         cwd=root, capture_output=True, check=True)
    names = out.stdout.decode("utf-8").splitlines()
    return [n for n in names if os.path.isfile(os.path.join(root, n))]


def is_code(path):
    if path.lower().endswith(BINARY_EXT):
        return False
    return path in CODE_FILES or path.startswith(CODE_ROOTS)


def read(root, path):
    with open(os.path.join(root, path), encoding="utf-8") as f:
        return f.read()


def main(argv):
    root = repo_root()
    files = tracked(root)
    problems = []
    missing = []

    code = sorted(f for f in files if is_code(f))
    pages = sorted(f for f in files
                   if f.startswith(PAGES + "/") and f.endswith(".md")
                   and f[len(PAGES) + 1:] not in OWN_PAGES)
    others = sorted(f for f in files
                    if not is_code(f) and not f.startswith(PAGES + "/"))

    summaries = {}
    for src in code:
        page = "%s/%s.md" % (PAGES, src)
        if page not in pages:
            missing.append(page)
            continue
        text = read(root, page)
        if not text.startswith("# "):
            problems.append("%s: the first line is not a '# ' title" % page)
        m = SUMMARY.search(text)
        if not m:
            problems.append("%s: no '**Özet:** ...' line" % page)
        else:
            summaries[src] = m.group(1).strip()

    code_set = set(code)
    for page in pages:
        src = page[len(PAGES) + 1:-3]
        if src not in code_set:
            problems.append("%s: its source file '%s' does not exist" % (page, src))

    index_doc = PAGES + "/BELGELER.md"
    if index_doc in files:
        named = set(re.findall(r"`([^`\s]+)`", read(root, index_doc)))
        for f in others:
            parts = f.split("/")
            parents = {"/".join(parts[:i]) + "/" for i in range(1, len(parts))}
            if f not in named and not (parents & named):
                problems.append("%s: not named in %s" % (f, index_doc))
    else:
        problems.append("%s is missing" % index_doc)

    if "--missing" in argv:
        print("\n".join(missing))
        return 1 if missing else 0

    for page in missing:
        problems.append("%s: page is missing" % page)

    if "--write-index" in argv and not missing:
        lines = ["# Dosya dizini", "",
                 "Bu dosyayı `python tools/docs_map_check.py --write-index` üretir; elle düzenlemeyin.",
                 "Her satır bir kaynak dosyasının sayfasına gider. Kaynak olmayan dosyalar: [BELGELER.md](BELGELER.md).",
                 ""]
        folder = None
        for src in code:
            d = os.path.dirname(src) or "(kök)"
            if d != folder:
                folder = d
                lines += ["", "## `%s`" % d, ""]
            lines.append("- [`%s`](%s.md) — %s" % (os.path.basename(src), src, summaries.get(src, "")))
        with open(os.path.join(root, PAGES, "INDEX.md"), "w", encoding="utf-8", newline="\n") as f:
            f.write("\n".join(lines) + "\n")

    if problems:
        print("docs_map_check: %d problem(s)" % len(problems))
        for p in problems:
            print("  " + p)
        return 1
    print("docs_map_check: OK (%d source files, %d other files)" % (len(code), len(others)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
