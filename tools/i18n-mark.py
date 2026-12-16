#!/usr/bin/env python3
"""Marks user-visible string literals for translation with _() in C++ files.

usage: i18n-mark.py [--dry-run] <file.cpp>...
       i18n-mark.py [--dry-run] --all     every C++ file of the tree
       i18n-mark.py --check [<file.cpp>...]
                    lists what is not marked yet and fails if anything is
                    (the ctest translation-unmarked); no files: the tree

A literal that must stay as it is (an id that looks like text, a string the
program compares or writes to a file) is kept by `// i18n-ignore` at the end
of its line.

Only places where a literal is clearly shown to the user are changed:
  - the label (5th argument) of `new Widget(x, y, w, h, "Label")`
  - ->label("..."), ->tooltip("..."), ->copy_label("..."), ->copy_tooltip("...")
  - the text arguments of fl_alert, fl_message, fl_choice, fl_ask, fl_input, fl_password
  - the first argument of ->add("...") (menu and choice items) and fld::Menu .item/.submenu/.toggle/.radio("..."),
    the label of fld::Menu .button(widget, "...")
  - the tooltip and label of fld::Toolbar ->add_button(icon, "tooltip", cb, data, "label"),
    ->title("...") (file choosers), the title of `new Fl_Window(w, h, "Title")`, fld::about_dialog's name and description,
    fl_message_title("..."), and fl-settings' status("...") / status_busy / status_error
  - fl-settings' form helpers: f.note("..."), f.row("..."), f.heading("..."), check(f, "..."), *_choice(f, "...")
Literals that look like identifiers, paths, FLTK symbols (@...) or formats
without words are left alone. Review the diff: text that a program compares
(w->label() == "...") has to use _() on both sides. The file gets
#include "fld/i18n.h" when something was marked."""
import os
import re
import sys

LIT = r'"(?:[^"\\\n]|\\.)*"'
LITS = r'%s(?:\s*%s)*' % (LIT, LIT)


def translatable(lit, label=False):
    parts = re.findall(LIT, lit)
    s = "".join(p[1:-1] for p in parts)
    if not re.search(r"[A-Za-z]{2}", s):
        return False
    if s.startswith("@") and " " not in s:
        return False
    if label and re.fullmatch(r"[a-z]{3,}(?: [a-z]+)*", s):  # a widget label: "seconds", "at least"
        return True
    if re.fullmatch(r"[a-z0-9_.:/+-]+", s):  # identifiers, ids, paths, commands
        return False
    if s.startswith(("/", "fldesktop.", "org.", "http")):
        return False
    return True


def split_args(src, i):
    """src[i] is just after '('. Returns (list of (start, end) of top-level args, index of ')')."""
    depth, start, args, j = 0, i, [], i
    while j < len(src):
        c = src[j]
        if c == '"':
            m = re.compile(LIT).match(src, j)
            j = m.end() if m else j + 1
            continue
        if c == "'":
            m = re.compile(r"'(?:[^'\\\n]|\\.)*'").match(src, j)
            j = m.end() if m else j + 1
            continue
        if c in "([{":
            depth += 1
        elif c in ")]}":
            if depth == 0:
                args.append((start, j))
                return args, j
            depth -= 1
        elif c == "," and depth == 0:
            args.append((start, j))
            start = j + 1
        j += 1
    return args, -1


def wrap_arg(src, a, b, edits, label=False):
    text = src[a:b]
    m = re.fullmatch(r"(\s*)(%s)(\s*)" % LITS, text, re.S)
    if m and translatable(m.group(2), label):
        edits.append((a + len(m.group(1)), a + len(m.group(1)) + len(m.group(2))))


def mark(src):
    edits = []
    # widget constructors with a label
    for m in re.finditer(r"\bnew\s+(?:\w+::)*\w+\s*\(", src):
        args, end = split_args(src, m.end())
        if end > 0 and len(args) >= 5:
            wrap_arg(src, *args[4], edits, label=True)
    # setters
    for m in re.finditer(r"(?:->|\.)(?:label|tooltip|copy_label|copy_tooltip)\(", src):
        args, end = split_args(src, m.end())
        if end > 0 and len(args) == 1:
            wrap_arg(src, *args[0], edits, label=True)
    # dialogs: every literal argument
    for m in re.finditer(r"\bfl_(?:alert|message|choice|ask|input|password)\s*\(", src):
        args, end = split_args(src, m.end())
        for a in args:
            wrap_arg(src, *a, edits)
    # fl-settings form helpers
    for m in re.finditer(r"(?:->|\.)(?:add|item|submenu|toggle|radio)\s*\(", src):  # menu and choice items, fld::Menu
        args, end = split_args(src, m.end())
        if args:
            wrap_arg(src, *args[0], edits)
    for m in re.finditer(r"\.button\s*\(", src):  # fld::Menu::button(widget, "label")
        args, end = split_args(src, m.end())
        if len(args) == 2:
            wrap_arg(src, *args[1], edits)
    # fld::Toolbar::add_button(icon, "tooltip", cb, data, "label"); file chooser titles
    for m in re.finditer(r"(?:->|\.)add_button\s*\(", src):
        args, end = split_args(src, m.end())
        for k in (1, 4):
            if len(args) > k:
                wrap_arg(src, *args[k], edits)
    for m in re.finditer(r"(?:->|\.)title\s*\(", src):
        args, end = split_args(src, m.end())
        if len(args) == 1:
            wrap_arg(src, *args[0], edits)
    # windows: new Fl_Window(w, h, "Title")
    for m in re.finditer(r"\bnew\s+(?:\w+::)*\w*Window\s*\(", src):
        args, end = split_args(src, m.end())
        if end > 0 and len(args) == 3:
            wrap_arg(src, *args[2], edits)
    # the about box (name and description), fl-settings' status bar, dialog titles
    for m in re.finditer(r"\babout_dialog\s*\(", src):
        args, end = split_args(src, m.end())
        for k in (0, 2):
            if len(args) > k:
                wrap_arg(src, *args[k], edits)
    for m in re.finditer(r"\b(?:status|status_busy|status_error|set_status|fl_message_title)\s*\(", src):
        args, end = split_args(src, m.end())
        if args:
            wrap_arg(src, *args[0], edits)
    for m in re.finditer(r"\.(?:row|heading|note)\s*\(", src):
        args, end = split_args(src, m.end())
        if args:
            wrap_arg(src, *args[0], edits)
    for m in re.finditer(r"\b(?:check|\w+_choice)\s*\(", src):
        args, end = split_args(src, m.end())
        if len(args) >= 2:
            wrap_arg(src, *args[1], edits)
    # skip literals already inside _( ) / N_( ) / C_( ), and lines that say
    # i18n-ignore
    out, last, done = [], 0, []
    for a, b in sorted(set(edits)):
        if a < last:
            continue
        before = src[max(0, a - 4):a]
        if re.search(r"\b[NCP]?_\(\s*$", before):
            continue
        eol = src.find("\n", b)
        if "i18n-ignore" in src[a:eol if eol >= 0 else len(src)]:
            continue
        out.append(src[last:a])
        out.append("_(" + src[a:b] + ")")
        done.append(a)
        last = b
    out.append(src[last:])
    return "".join(out), done


# the arguments of these dialogs before the printf ones
DIALOG_FIXED = {"fl_alert": 0, "fl_message": 0, "fl_ask": 0, "fl_choice": 3, "fl_input": 1, "fl_password": 1}


def safe_format(src):
    """fl_alert(_("Text")) with no printf arguments becomes
    fl_alert("%s", _("Text")): a translated text is no format string
    (-Werror=format-security), and a translation with a % in it stays text."""
    tr = re.compile(r"\s*_\((%s)\)\s*" % LITS, re.S)
    out, last = [], 0
    for m in re.finditer(r"\b(fl_alert|fl_message|fl_choice|fl_ask|fl_input|fl_password)\s*\(", src):
        args, end = split_args(src, m.end())
        if end < 0 or not args or args[0][0] < last:
            continue
        a, b = args[0]
        t = tr.fullmatch(src[a:b])
        if not t or len(args) - 1 > DIALOG_FIXED[m.group(1)]:
            continue
        lit = t.group(1)
        if "%" in lit.replace("%%", ""):
            continue
        lead = src[a:b][:len(src[a:b]) - len(src[a:b].lstrip())]
        out.append(src[last:a])
        out.append(lead + '"%s", _(' + lit.replace("%%", "%") + ")")
        last = b
    out.append(src[last:])
    return "".join(out)


def add_include(src):
    if 'fld/i18n.h' in src:
        return src
    incs = list(re.finditer(r'^#include [<"].*[>"]\n', src, re.M))
    if not incs:
        return '#include "fld/i18n.h"\n' + src
    pos = incs[0].start()
    return src[:pos] + '#include "fld/i18n.h"\n' + src[pos:]


TOP = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# not user interface: the tests, the compositor (C, no FLTK) and the NetSurf
# front end's engine side
SKIP = ("build", ".git", "tests", "po", "compositor", "third_party", os.path.join("extras", "netsurf", "fltk"))


def tree_sources():
    out = []
    for d, dirs, files in os.walk(TOP):
        rel = os.path.relpath(d, TOP)
        if rel != "." and (rel.split(os.sep)[0] in SKIP or rel in SKIP or rel.startswith("build")):
            dirs[:] = []
            continue
        dirs.sort()
        out += [os.path.join(d, f) for f in sorted(files) if f.endswith(".cpp")]
    return out


def main():
    dry = "--dry-run" in sys.argv
    check = "--check" in sys.argv
    paths = [a for a in sys.argv[1:] if not a.startswith("--")]
    if "--all" in sys.argv or (check and not paths):
        paths = tree_sources()
    total = 0
    for path in paths:
        src = open(path, encoding="utf-8").read()
        new, done = mark(src)
        if not done:
            continue
        total += len(done)
        if check:
            rel = os.path.relpath(path, TOP)
            for a in done:
                line = src.count("\n", 0, a) + 1
                text = src[a:src.find("\n", a)].strip()
                print("%s:%d: not marked for translation: %s" % (rel, line, text[:90]))
            continue
        print("%s: %d" % (path, len(done)))
        if not dry:
            open(path, "w", encoding="utf-8").write(add_include(safe_format(new)))
    if check:
        if total:
            print("%d user-visible strings are not marked: wrap them in _() (tools/i18n-mark.py <file>), "
                  "or end the line with // i18n-ignore" % total)
            sys.exit(1)
        print("every user-visible string is marked")
        return
    print("%d strings marked" % total)


if __name__ == "__main__":
    main()
