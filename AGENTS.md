# AGENTS.md: shared rules for every AI agent working on TurkishDPI

> **Proje sahibi için (Türkçe özet):** Bu dosyayı hem Claude Code hem Antigravity
> her oturumda okur. Amaç: iki araç da aynı kurallarla çalışsın ve birinin
> yaptığını öbürü bilsin. Kim ne yaptı: [docs/AJAN-GUNLUGU.md](docs/AJAN-GUNLUGU.md).
> Her dosyanın ne işe yaradığı: [docs/kod/INDEX.md](docs/kod/INDEX.md).

More than one agent works in this repository (Claude Code, Google Antigravity,
possibly others), never at the same moment but one after the other, each
without the other's conversation. Everything the next agent needs must
therefore be **in the repository**: in git, in the journal, in the documents.
What is only in your chat does not exist for the next agent.

## 1. At the start of every session (before changing anything)

1. `git status` and `git log --oneline -15`: which branch, is the tree clean,
   what happened since you were last here. Uncommitted changes that are not
   yours belong to the owner or to the other agent: do not discard, overwrite
   or "clean up" them; ask the owner if they block you.
2. Read the **Durum** block and the newest entries of
   [docs/AJAN-GUNLUGU.md](docs/AJAN-GUNLUGU.md). The Durum block names the
   working branch, the released versions and the open work.
3. Read [CLAUDE.md](CLAUDE.md), the project guide (long: read "How it works",
   "Layout", "Conventions and gotchas" and the newest "Status" entries; search
   the rest when you need it). It is written for every agent, not only Claude.
4. Before opening a source file, read its page under `docs/kod/`
   (`src/app/smart.c` -> `docs/kod/src/app/smart.c.md`; list:
   [docs/kod/INDEX.md](docs/kod/INDEX.md)). If a knowledge graph exists
   (`graphify-out/graph.json`), `graphify query "<question>"`,
   `graphify callers NAME`, `graphify outline FILE` answer structure questions
   faster than reading files.

## 2. While working

- Work on the branch the Durum block names. Do not create long-lived side
  branches and do not rewrite history (`push --force`, rebase of pushed
  commits, amending pushed commits are forbidden). Tags are never deleted or
  moved; a published release is never edited in its files.
- Small, complete commits with English messages that say what and why. End
  the message with a trailer naming yourself, e.g.
  `Co-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>` or
  `Co-Authored-By: Antigravity (Gemini) <noreply@google.com>`, so `git log`
  shows which agent made which change.
- A file you add, delete or change in behaviour gets its `docs/kod/` page
  added, deleted or updated **in the same commit** (rules:
  [docs/kod/README.md](docs/kod/README.md)). Then run
  `python tools/docs_map_check.py --write-index`; it must end with `OK`.
- After changing code, refresh the knowledge graph if `graphify-out/` exists:
  `graphify update .` (structure only, no model cost). After larger changes
  to documents, the owner or an agent runs `/graphify --update`. The graph is
  local and not in git: a missing or old graph is never a reason to stop.
- User-facing texts (README.md, docs/BENIOKU.txt, UI strings, the journal, the
  `docs/kod/` pages) are Turkish. Code, comments, commit messages, CLAUDE.md
  and this file are English.
- Never write a local user name, an e-mail address or an absolute local path
  into a committed file.

## 3. Before you stop (every session, also a short one)

1. Leave nothing half-done silently: commit what is finished. If something
   must stay uncommitted, say exactly what and why in the journal.
2. Add an entry at the top of the log in
   [docs/AJAN-GUNLUGU.md](docs/AJAN-GUNLUGU.md) (template there) and correct
   the Durum block if you changed the state (branch, version, open work).
3. State what you verified and how, and what you did **not** verify. "Tests
   pass" needs the command and its result; "not run" is an acceptable and
   required answer when it is the truth.
4. Push the branch only if the owner asked for pushing in this session or the
   journal's Durum block says pushing the working branch is routine.

## 4. Rules that are never traded away

These come from the owner and from the security model in CLAUDE.md. If a task
seems to need breaking one, stop and ask the owner.

- **No GoodbyeDPI** code, option names, byte tables or branding. The engine
  is the project's own plus Shroudly's core (MIT, attributed).
- **No antivirus evasion**: no packing, no obfuscation, never strip the symbol
  table (`-s`), never change or advise changing antivirus settings.
- **Security conventions in CLAUDE.md ("Conventions and gotchas") are
  binding**: the same-user attacker model, admin-only data folder, handle-
  based deletes, pinned WinDivert files, no `ShellExecute` from the elevated
  process, no new static imports of non-KnownDLLs, the narrow WinDivert
  filter. Do not weaken or "simplify" any of them.
- **Payment protection stays on by default**; no telemetry, no project-owned
  server, nothing phoning home.
- **The owner's machine**: never start the real app, never run anything
  elevated, never touch `%ProgramFiles%\TurkishDPI`, `%ProgramData%\TurkishDPI`
  or the logon task unless the owner asked for exactly that in this session.
  `TurkishDPI.exe --ui-preview ...` (no admin, no network) is the safe way to
  look at the window. UAC prompts are approved by the owner, never by an agent.
- **Releases** follow CLAUDE.md "Releasing" exactly (version.h string and
  numeric macros, tag `vX.Y.Z`, CI builds and publishes). Do not cut a release
  or push a tag unless the owner asked for it.
- **Honest reporting**: never claim something was tested, measured or verified
  when it was not; the documents list what was not tried, keep those lists
  true.
- **Unit tests** live in one list: `.github/scripts/build-tests.sh`. Engine
  parsing code is changed together with its tests; pure logic stays free of
  Win32/WinDivert so it can be tested.

## 5. Where things are

| What | Where |
|---|---|
| Project guide, architecture, conventions, history | [CLAUDE.md](CLAUDE.md) |
| Who did what, current state, open work | [docs/AJAN-GUNLUGU.md](docs/AJAN-GUNLUGU.md) |
| One page per source file | `docs/kod/` ([index](docs/kod/INDEX.md)) |
| Every non-source file explained | [docs/kod/BELGELER.md](docs/kod/BELGELER.md) |
| User documentation (Turkish) | [README.md](README.md), `docs/BENIOKU.txt` |
| Plans | `docs/GELISTIRME-PLANI-V3.md`, `docs/IYILESTIRME-PLANI.md` |
| Release notes | `docs/RELEASE-NOTES-*.md` |
| UI design system and screens | `docs/design/` |
| Build | `Makefile` (`make ARCH=x86_64`), CI in `.github/workflows/build.yml` |
| Unit tests | `tests/`, list in `.github/scripts/build-tests.sh` |
| Knowledge graph (local, not in git) | `graphify-out/` (`GRAPH_REPORT.md`, `graph.json`) |

## 6. If two sources disagree

Order of trust: the code and `git log` > the journal > CLAUDE.md > older
documents (several are marked as historical snapshots at their top). When you
find a disagreement, fix the document in the same session and say so in your
journal entry.

## One agent driving another

Claude Code may hand review and test work to Gemini through Antigravity's
terminal agent (`agy --model <id> --mode plan -p "<task>"`, run from the
repository folder). The agent that hands out the work stays responsible: it
checks the answer against the code or a run before recording it, and writes
in the journal who found what and what was not verified. Permission
switches of either tool are the owner's to change, not an agent's.

