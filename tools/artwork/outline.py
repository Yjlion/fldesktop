#!/usr/bin/env python3
"""Turns the strokes of the -symbolic icons into filled outlines.

GTK recolors a symbolic icon by giving its rect, circle and path elements the
foreground color as their *fill*; strokes keep the color they were drawn in
(dark gray, invisible on dark backgrounds) and stroked outlines (fill="none")
become solid blocks. The glyphs are drawn with strokes (glyphs.py), so after
icons.py has written them, this replaces every stroke by its outline, with
Inkscape (1.x), and writes small, deterministic files.

  outline.py <dir>...          every *-symbolic.svg under the dirs (symlinks skipped)
  outline.py --check <dir>...  fails if one of them still has strokes (no Inkscape needed)

With Pillow, each result is compared with the original as rendered by
rsvg-convert; one that differs is reported and left as it was.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

SVG = "http://www.w3.org/2000/svg"
KEEP = ("fill", "fill-opacity", "fill-rule", "opacity", "transform", "class")
SHAPES = ("path", "rect", "circle", "ellipse", "polygon", "polyline", "line")
GEOMETRY = {"path": ("d",), "rect": ("x", "y", "width", "height", "rx", "ry"),
            "circle": ("cx", "cy", "r"), "ellipse": ("cx", "cy", "rx", "ry"),
            "polygon": ("points",), "polyline": ("points",)}


def num(m):
    v = round(float(m.group(0)), 3)
    s = f"{v:.3f}".rstrip("0").rstrip(".")
    return "0" if s in ("-0", "") else s


def tidy_numbers(s):
    return re.sub(r"-?(?:\d+\.\d*|\.\d+|\d+)(?:[eE][-+]?\d+)?", num, s)


def styles(el):
    """The element's presentation attributes, the style attribute merged in."""
    a = {k: v for k, v in el.attrib.items()}
    for decl in a.pop("style", "").split(";"):
        if ":" in decl:
            k, v = decl.split(":", 1)
            a[k.strip()] = v.strip()
    return a


def clean(el, out, depth=0):
    """Writes the drawing of el (an outlined Inkscape element) as plain SVG."""
    tag = el.tag.split("}")[-1]
    a = styles(el)
    if tag == "g":
        inner = []
        for c in el:
            clean(c, inner, depth + 1)
        attrs = "".join(f' {k}="{tidy_numbers(a[k]) if k == "transform" else a[k]}"' for k in KEEP if k in a)
        if any(k in a for k in ("transform", "opacity", "fill", "fill-opacity", "class")):
            out.append(f"<g{attrs}>{''.join(inner)}</g>")
        else:
            out.extend(inner)
        return
    if tag not in SHAPES:
        return
    if a.get("fill") == "none" and a.get("stroke", "none") == "none":
        return  # nothing drawn
    geo = "".join(f' {k}="{tidy_numbers(a[k])}"' for k in GEOMETRY.get(tag, ()) if k in a)
    pres = "".join(f' {k}="{tidy_numbers(a[k]) if k == "transform" else a[k]}"' for k in KEEP if k in a)
    out.append(f"<{tag}{geo}{pres}/>")


def plain(path):
    root = ET.parse(path).getroot()
    body = []
    for c in root:
        clean(c, body)
    w, h, vb = root.get("width", "16"), root.get("height", "16"), root.get("viewBox", "0 0 16 16")
    return (f'<svg xmlns="{SVG}" width="{w}" height="{h}" viewBox="{vb}">' + "".join(body) + "</svg>\n")


def alpha(svg_path, png):
    subprocess.run(["rsvg-convert", "-w", "32", "-h", "32", "-o", png, svg_path], check=True)
    from PIL import Image
    return Image.open(png).convert("RGBA").getchannel("A")


def same_look(before, after, tmp):
    try:
        from PIL import ImageChops
    except ImportError:
        return True
    if not shutil.which("rsvg-convert"):
        return True
    a, b = alpha(before, os.path.join(tmp, "a.png")), alpha(after, os.path.join(tmp, "b.png"))
    diff = ImageChops.difference(a, b)
    hist = diff.histogram()
    # antialiasing may differ a little along the edges; shapes may not
    big = sum(hist[96:])
    return big <= 6


def stroked(dirs):
    files = []
    for d in dirs:
        for root, _, names in os.walk(d):
            for n in sorted(names):
                p = os.path.join(root, n)
                if n.endswith("-symbolic.svg") and not os.path.islink(p):
                    with open(p) as f:
                        text = f.read()
                    if "stroke=" in text or "stroke:" in text:
                        files.append(p)
    return files


def main(dirs):
    if not shutil.which("inkscape"):
        sys.exit("outline.py: inkscape is needed")
    files = stroked(dirs)
    if not files:
        return
    with tempfile.TemporaryDirectory() as tmp:
        outs = [os.path.join(tmp, f"{i}.svg") for i in range(len(files))]
        cmds = "".join(f"file-open:{src};select-all:all;object-stroke-to-path;export-plain-svg;"
                       f"export-filename:{dst};export-do;file-close\n" for src, dst in zip(files, outs))
        subprocess.run(["inkscape", "--shell"], input=cmds + "quit\n", text=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
        kept = 0
        for src, dst in zip(files, outs):
            if not os.path.exists(dst):
                print(f"outline.py: no output for {src}", file=sys.stderr)
                kept += 1
                continue
            text = plain(dst)
            new = os.path.join(tmp, "new.svg")
            with open(new, "w") as f:
                f.write(text)
            if "stroke" in text or not same_look(src, new, tmp):
                print(f"outline.py: {src} looks different outlined; kept as it was", file=sys.stderr)
                kept += 1
                continue
            with open(src, "w") as f:
                f.write(text)
        print(f"outline.py: {len(files) - kept} icons outlined, {kept} kept")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    if sys.argv[1] == "--check":
        left = stroked(sys.argv[2:])
        for f in left:
            print(f"{f}: has strokes; run tools/artwork/outline.py (GTK recolors fills only)")
        sys.exit(1 if left else 0)
    main(sys.argv[1:])
