#!/usr/bin/env bash
# Docsync ground-truth dump. Run from anywhere; cds to the git root.
# Prints the source facts the docs must match; comparison is the agent's job
# (see references/source-map.md).
set -u
cd "$(git rev-parse --show-toplevel 2>/dev/null || pwd)" || exit 1

sec() { printf '\n== %s ==\n' "$1"; }

sec "version (meson.build / debian changelog)"
grep -nE "version:" meson.build | head -3
head -2 debian/changelog

sec "window + app actions (src/mainwindow.cc)"
grep -nE 'add_action\("' src/mainwindow.cc

sec "accelerators (src/mainwindow.cc)"
grep -nE 'set_accels_for_action' src/mainwindow.cc

sec "menu + layout-menu items (src/mainwindow.cc)"
grep -nE '(->append\(gettext|append_section\()' src/mainwindow.cc

sec "toolbar buttons (data/ui/mainwindow.ui)"
grep -nE 'id="(button_|tool_)[a-z_0-9]+"' data/ui/mainwindow.ui

sec "sidebar widgets (data/ui/mainwindow.ui)"
grep -nE 'id="(entry_filter|button_echo|button_filter|button_show_local|combo_server|studylist)[a-z_0-9]*"' \
    data/ui/mainwindow.ui

sec "dialog titles (src/dialogs.cc)"
grep -nE '(m_dialog|m_add_dialog)\(gettext' src/dialogs.cc

sec "dialog buttons (src/dialogs.cc)"
grep -nE 'add_button\(gettext' src/dialogs.cc

sec "preferences stack pages (src/dialogs.cc)"
grep -nE 'set_page\("' src/dialogs.cc

sec "settings KeyFile groups/keys (configuration/settings.cc, comments stripped)"
grep -vE '^\s*(//|\*|/\*)' configuration/settings.cc |
    grep -oE '"[a-z0-9 -]+"' | sort -u | tr '\n' ' '
echo

sec "network operations (imagepool/network.hh)"
grep -nE '\b(echo|find|store|move|fetch|cancel)[a-z_]*\s*\(' imagepool/network.hh | head -20

sec "limitation mentions in code"
grep -rniE 'jpeg ?2000|charls' --include='*.cc' --include='*.hh' \
    imagepool configuration src widgets 2>/dev/null | head -8
grep -rniE 'memory-only|local listener|c-move' --include='*.cc' --include='*.hh' \
    imagepool 2>/dev/null | head -5

sec "mkdocs nav integrity"
grep -oE '[A-Za-z0-9_./-]+\.md' mkdocs.yml | sort -u | while read -r f; do
    [ -f "docs/$f" ] || echo "NAV TARGET MISSING: docs/$f"
done
# nav targets are relative to docs_dir (= docs/)
for p in docs/index.md docs/manual/*.md docs/rewrite-plan.md docs/smoke-checklist.md; do
    f=${p#docs/}
    grep -qF "$f" mkdocs.yml || echo "NOT IN NAV: $p"
done

sec "doc image links"
{ find docs -name '*.md'; echo README.md; } | while read -r md; do
    d=$(dirname "$md")
    grep -oE '\]\([^)]+\.(png|jpg|jpeg)\)' "$md" 2>/dev/null |
        sed -E 's/^\]\(//; s/\)$//' | while read -r img; do
            case "$img" in http*) continue ;; esac
            [ -f "$d/$img" ] || echo "MISSING IMAGE: $md -> $img"
        done
done

sec "doc image inventory"
ls docs/manual/images/ docs/screenshot.png 2>/dev/null