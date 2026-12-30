---
name: Docsync
description: Synchronize Aeskulap's documentation (README.md, AGENTS.md, docs/manual chapters, mkdocs.yml nav, screenshots) with the actual source - menus, accelerators, toolbar, dialogs, settings keys, network operations, known limitations, build steps. Use after UI or behaviour changes, before a release or tag, or when the user asks to update, verify or sync the docs.
---

# Docsync

Keep the documentation truthful against the code. **The source is the source of
truth for behaviour; the docs describe behaviour.** Never invent a feature that
is not in the code; if the docs claim something the code does not do, flag it
for the maintainer instead of quietly dropping or rewriting the claim.

## Workflow

1. **Dump ground truth.** Run `bash <skill-dir>/scripts/audit.sh` (it cds to
   the git root itself). It prints: version, window/app actions, accelerators,
   menu and layout-menu items, toolbar and sidebar widget ids, dialog titles,
   buttons and stack pages, settings keys, network operations, limitation
   mentions in code, mkdocs nav integrity and broken doc image links.
2. **Compare with the docs.** Walk the table in `references/source-map.md`:
   every documented claim and the source symbol that governs it. Read the
   actual doc text - the script output is raw material, not the comparison.
   Grep further where a claim is not covered by a script section.
3. **Fix drift in the docs.** Edit `README.md`, `AGENTS.md`, `docs/manual/*.md`
   and `mkdocs.yml` so they match the source. Match the surrounding style:
   tables for enumerations, sentence case, `<kbd>` markup for keys, italic
   captions under images, alt text on every image.
4. **Screenshots.** If the UI changed (menus, toolbar, dialogs, window chrome,
   anything visible in an existing shot), recapture following
   `references/capture.md`. Otherwise leave the shots alone.
5. **Verify.** `mkdocs build --strict` must stay clean (throwaway venv with
   mkdocs-material: see capture.md). Docsync must not require code changes; if
   a doc claim cannot be made truthful without touching source, stop and report
   instead of changing code.
6. **Report.** List: checks run, drift found, docs changed, shots recaptured,
   and open flags (doc claims without a code counterpart, or code behaviour no
   doc mentions and that needs a maintainer decision).

## Rules

- **No ASCII-art UI diagrams, ever** - real screenshots only.
- `meson.build` (`project(... version:)`) and `debian/changelog` are
  authoritative for version strings; README and manual must quote the same.
- `po/*.po` translations are out of scope (they are merged at release time).
- History-shaped docs (`docs/rewrite-plan.md`, `docs/smoke-checklist.md`) are
  not rewritten; only fix broken links, nav entries or stale pointers in them.
- Land docsync changes as one docs-only commit; **never push** unless the
  maintainer explicitly asks (see the workflow rules in `AGENTS.md`).