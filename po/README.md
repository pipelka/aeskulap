# po/ — translations (rewrite status)

Languages (LINGUAS): **de en es hu pt** — unchanged from the old tree.
All five .po files are msgfmt-clean (they are 2007-era translation memory;
run `ninja aeskulap-update-po` after the POT is regenerated).

## Required top-level fix (main session owns meson.build)

With meson 1.0.1 (bookworm), `i18n.gettext('aeskulap')` must be called
**from inside `po/`**, because meson resolves `LINGUAS` and `POTFILES.in`
relative to the *calling* directory. The current top-level call therefore:

- prints `Could not find file LINGUAS in <top>` during `meson setup`,
- builds **no** `.mo` translation targets at all (`aeskulap-gmo` is empty).

Fix (replaces the bare `i18n.gettext('aeskulap')` line in the top-level
`meson.build` — do NOT keep both calls, the duplicate `aeskulap-pot` target
name would break configure):

```meson
# top-level meson.build:
subdir('po')
```

```meson
# po/meson.build (new file):
# SPDX-License-Identifier: GPL-2.0-or-later
i18n.gettext('aeskulap')
```

## String extraction

- `POTFILES.in` is prepared and lists the rewrite's C++ sources only.
  Extend it as new source files land.
- `.ui` files are deliberately **not** extracted: gettext 0.21's xgettext
  cannot parse Glade/Builder `.ui` files. Their strings are marked
  `translatable="yes"` and extraction is deferred (custom extractor or a
  newer gettext). See docs/rewrite-plan.md §1/§5.
- `en.po`/`es.po` currently carry no translations (they mirror the old
  template); kept for continuity.