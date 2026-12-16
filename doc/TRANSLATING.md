# Translating fldesktop

All programs share one gettext domain, `fldesktop`. The template is `po/fldesktop.pot`, the catalogs
are `po/<lang>.po`, and `po/LINGUAS` lists the languages that are built and installed
(`<localedir>/<lang>/LC_MESSAGES/fldesktop.mo`).

Complete catalogs: German (`de`), French (`fr`) and Spanish (`es`). All three address the user formally
(Sie, vous, usted).

## Adding or updating a language

```sh
tools/update-po.py                       # refresh POTFILES.in, the template and every .po
msginit -i po/fldesktop.pot -o po/it.po -l it_IT.UTF-8 --no-translator   # a new language
echo it >> po/LINGUAS
cmake --build build                      # compiles the catalogs into build/locale
LANGUAGE=it FLD_LOCALEDIR=build/locale build/bin/fl-settings
for f in po/*.po; do msgfmt --check --statistics -o /dev/null "$f"; done
```

Settings > Language & Region sets `LANG` for the next login. Strings that are not translated yet show
in English.

Notes for translators:
- `Default|Large|Larger` is a list of choices: keep the `|` between them and the same number of items.
- `&` marks the shortcut letter of a menu item; `@` starts an FLTK symbol (`@-3>`): keep those.
- `%s`, `%d` are filled in by the program. Where the word order has to change, use `%1`, `%2`, … in
  the translation (`fld::format()` accepts both).
- Plural forms come from the catalog's `Plural-Forms` header.
- `\t` in a file chooser filter (`Images\t*.png`) separates the name from the pattern, and a leading or
  trailing space (` (read only)`) is joined to other text: keep both.
- Text in `fld::format()` strings, strftime formats (`%Y-%m-%d`) and keyboard names in tooltips
  (`Ctrl+O`, `Strg+O`) are the translator's to adapt.

## Marking text in the code

```cpp
#include "fld/i18n.h"
button->label(_("Apply"));
static const char *kinds[] = {N_("Folder"), N_("File")};   // translated later: _(kinds[i])
C_("verb", "Open");                                         // a context for the translators
fld::format(P_("%d file", "%d files", n), {std::to_string(n)});
```

`fld::init_app()` sets up translations (`fld::i18n_init()`); a program that shows text before calling it
calls `fld::i18n_init()` first. Only `LC_MESSAGES` and `LC_CTYPE` follow the user's locale: numbers in
configuration files keep their dots.

`tools/i18n-mark.py <file.cpp>…` wraps the obvious user-visible literals (widget labels, tooltips, menu
items, dialogs, window titles, about boxes, status messages, the Settings form helpers) in `_()`. Review
its diff:
- text that the program also compares (`w->label() == "…"`) must use `_()` on both sides, or compare an
  id instead;
- text built with `+` needs `fld::format()`, and a menu path built from a prefix takes the prefix from a
  translated item (`_("&View/&Language/&Automatic")` up to its last `/`), or it makes a second menu;
- keys and names the program sends elsewhere stay as they are: ini keys, JSON fields, D-Bus method and
  property names, prompts sent to a model, text other programs parse.

Literals that look like identifiers (`fl_icon`, `org.x.y`, paths) are left alone, except a lowercase widget
label of three letters or more (`"seconds"`), which counts as text.

`tools/i18n-mark.py --check` lists every user-visible literal that is not marked; the target is none. A
literal that has to stay as it is takes an `// i18n-ignore` comment on its line. ctest runs the check as
`translation-unmarked`, and `translation-template` fails when `po/fldesktop.pot` or `po/POTFILES.in` is out
of date: run `tools/update-po.py` and commit the result.

Every program is marked. What stays English on purpose: the prompts fl-ai-chat sends to models,
fl-disks-helper's messages (it runs as root without a session), month and priority names that fl-logs
parses, and xkb key names in Settings > Shortcuts. Application names in `.desktop` files (the "More"
section of Settings, the launcher) are not translated yet.

## Checking layouts

```sh
tools/update-po.py --pseudo build/locale
LANGUAGE=en@pseudo FLD_LOCALEDIR=build/locale build/bin/fl-settings
```

The pseudo language makes every text about 40 % longer and accented (`[Šéttîñgš~~~~]`), which shows
labels that are cut off and text that was not marked.

fl-settings adapts to longer text after a page is built: a check box label wraps (`wrap_check_labels`), a
form row's label wraps and if needed gets a size smaller (`Form::row`), and a push button grows up to the
next widget on its row (`fit_buttons`). Other programs size their buttons from the label where a
translation runs long (`fl_width()`).

Right-to-left languages: `fld::rtl_language()` says when one is in use (from the catalog's
`default:RTL` entry or the language code). FLTK 1.4 has no bidirectional text layout, so Arabic or Hebrew
text shows in logical order and widgets are not mirrored. Mirroring the layouts needs support in FLTK
or in libfld's widgets first.
