#!/usr/bin/env python3
# RayEngine - the editor's icons (the Explorer, the Inspector, the Hierarchy; 2026-11-18):
# SVGs on a 24 x 24 grid (Lucide's, ISC licence: assets/icons/Lucide-LICENSE.txt; two drawn for the
# engine in its style) turned into the lines and dots the editor draws itself (src/editor/EditorIcons.cpp),
# so they're sharp at any UI scale and add no files. Run from the repository's root after adding or
# changing an icon:
#   python3 tools/icons/make_icons.py
# It writes src/editor/EditorIcons.generated.h. Each SVG's curves and arcs become short straight runs
# (within 0.08 of the grid), each `fill` dot a filled circle. Python 3, nothing to install.

import math
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SVG = os.path.join(ROOT, "tools", "icons", "svg")
OUT = os.path.join(ROOT, "src", "editor", "EditorIcons.generated.h")
TOLERANCE = 0.08

# The editor's name for each icon, and its file.
ICONS = [
    ("Scene", "mountain-snow"),
    ("Prefab", "boxes"),
    ("Material", "sphere-shine"),
    ("Texture", "image"),
    ("Mesh", "wireframe-box"),
    ("AnimatedMesh", "person-standing"),
    ("Sound", "volume-2"),
    ("Script", "file-code-corner"),
    ("Text", "file-text"),
    ("Shader", "square-sparkles"),
    ("Folder", "folder"),
    ("FolderFull", "folder-full"),
    ("Theme", "palette"),
    ("Font", "type"),
    # Components (the Hierarchy and prefabs: 2026-11-18)
    ("Camera", "video"),
    ("Sun", "sun"),
    ("Lightbulb", "lightbulb"),
    ("Flashlight", "flashlight"),
    ("Sky", "cloudy"),
    ("Water", "waves"),
    ("Terrain", "mountain"),
    ("Particles", "flame"),
    ("Decal", "sticker"),
    ("Listener", "ear"),
    ("PostProcessing", "sliders-horizontal"),
    ("Character", "user"),
    ("Animator", "clapperboard"),
    ("Socket", "unplug"),
    ("Ui", "square-mouse-pointer"),
    ("Group", "group"),
    ("Marker", "scan"),
]


def numbers_and_flags(text, command):
    # The numbers after a path command. An arc's two flags are single digits that may run straight into
    # what follows ("a.6.6 0 011.18 0": flags 0 and 1, then 1.18).
    out = []
    i = 0
    arc_index = 0
    number = re.compile(r"[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?")
    while i < len(text):
        c = text[i]
        if c in " ,\t\n":
            i += 1
            continue
        if command in "aA" and arc_index % 7 in (3, 4) and c in "01":
            out.append(float(c))
            i += 1
            arc_index += 1
            continue
        m = number.match(text, i)
        if not m:
            raise ValueError("can't read %r" % text[i:])
        out.append(float(m.group(0)))
        i = m.end()
        arc_index += 1
    return out


def cubic(p0, p1, p2, p3):
    n = max(2, int(math.ceil((math.dist(p0, p1) + math.dist(p1, p2) + math.dist(p2, p3)) / (TOLERANCE * 12))) * 2)
    pts = []
    for k in range(1, n + 1):
        t = k / n
        u = 1 - t
        pts.append((u * u * u * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t * t * t * p3[0],
                    u * u * u * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t * t * t * p3[1]))
    return pts


def quadratic(p0, p1, p2):
    return cubic(p0, (p0[0] + 2 / 3 * (p1[0] - p0[0]), p0[1] + 2 / 3 * (p1[1] - p0[1])),
                 (p2[0] + 2 / 3 * (p1[0] - p2[0]), p2[1] + 2 / 3 * (p1[1] - p2[1])), p2)


def arc(p0, rx, ry, angle, large, sweep, p1):
    # SVG's endpoint arc to its centre and angles (the SVG specification's appendix), then points.
    if rx == 0 or ry == 0 or p0 == p1:
        return [p1]
    phi = math.radians(angle)
    cp, sp = math.cos(phi), math.sin(phi)
    dx, dy = (p0[0] - p1[0]) / 2, (p0[1] - p1[1]) / 2
    x1 = cp * dx + sp * dy
    y1 = -sp * dx + cp * dy
    rx, ry = abs(rx), abs(ry)
    scale = (x1 * x1) / (rx * rx) + (y1 * y1) / (ry * ry)
    if scale > 1:
        rx *= math.sqrt(scale)
        ry *= math.sqrt(scale)
    num = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1
    den = rx * rx * y1 * y1 + ry * ry * x1 * x1
    co = math.sqrt(max(0.0, num / den)) if den else 0.0
    if large == sweep:
        co = -co
    cxp = co * rx * y1 / ry
    cyp = -co * ry * x1 / rx
    cx = cp * cxp - sp * cyp + (p0[0] + p1[0]) / 2
    cy = sp * cxp + cp * cyp + (p0[1] + p1[1]) / 2

    def ang(ux, uy, vx, vy):
        a = math.atan2(ux * vy - uy * vx, ux * vx + uy * vy)
        return a

    t1 = ang(1, 0, (x1 - cxp) / rx, (y1 - cyp) / ry)
    dt = ang((x1 - cxp) / rx, (y1 - cyp) / ry, (-x1 - cxp) / rx, (-y1 - cyp) / ry)
    if not sweep and dt > 0:
        dt -= 2 * math.pi
    elif sweep and dt < 0:
        dt += 2 * math.pi
    r = max(rx, ry)
    step = 2 * math.acos(max(-1.0, min(1.0, 1 - TOLERANCE / r))) if r > TOLERANCE else math.pi / 2
    n = max(2, int(math.ceil(abs(dt) / max(step, 1e-3))))
    pts = []
    for k in range(1, n + 1):
        t = t1 + dt * k / n
        x = rx * math.cos(t)
        y = ry * math.sin(t)
        pts.append((cp * x - sp * y + cx, sp * x + cp * y + cy))
    pts[-1] = p1
    return pts


def path_strokes(d):
    strokes = []
    current = []
    pos = (0.0, 0.0)
    start = (0.0, 0.0)
    last_control = None
    last_command = ""

    def finish(closed):
        nonlocal current
        if len(current) > 1:
            strokes.append((current, closed))
        current = []

    for command, args in re.findall(r"([MmLlHhVvCcSsQqTtAaZz])([^MmLlHhVvCcSsQqTtAaZz]*)", d):
        values = numbers_and_flags(args, command)
        relative = command.islower()
        c = command.upper()
        if c == "Z":
            if current:
                current.append(start)
            finish(True)
            pos = start
            last_command = c
            continue
        size = {"M": 2, "L": 2, "H": 1, "V": 1, "C": 6, "S": 4, "Q": 4, "T": 2, "A": 7}[c]
        for k in range(0, len(values), size):
            v = values[k:k + size]
            ox, oy = pos if relative else (0.0, 0.0)
            if c == "M":
                finish(False)
                pos = (v[0] + ox, v[1] + oy)
                start = pos
                current = [pos]
                c = "L"   # (pairs after a move are lines)
                last_control = None
                continue
            if not current:
                current = [pos]
            if c == "L":
                pos = (v[0] + ox, v[1] + oy)
                current.append(pos)
                last_control = None
            elif c == "H":
                pos = (v[0] + (pos[0] if relative else 0.0), pos[1])
                current.append(pos)
                last_control = None
            elif c == "V":
                pos = (pos[0], v[0] + (pos[1] if relative else 0.0))
                current.append(pos)
                last_control = None
            elif c == "C":
                p1 = (v[0] + ox, v[1] + oy)
                p2 = (v[2] + ox, v[3] + oy)
                p3 = (v[4] + ox, v[5] + oy)
                current += cubic(pos, p1, p2, p3)
                last_control = p2
                pos = p3
            elif c == "S":
                p1 = (2 * pos[0] - last_control[0], 2 * pos[1] - last_control[1]) if last_control and last_command in "CS" else pos
                p2 = (v[0] + ox, v[1] + oy)
                p3 = (v[2] + ox, v[3] + oy)
                current += cubic(pos, p1, p2, p3)
                last_control = p2
                pos = p3
            elif c == "Q":
                p1 = (v[0] + ox, v[1] + oy)
                p2 = (v[2] + ox, v[3] + oy)
                current += quadratic(pos, p1, p2)
                last_control = p1
                pos = p2
            elif c == "T":
                # (a smooth quadratic: its control the last one mirrored, the flame's)
                p1 = (2 * pos[0] - last_control[0], 2 * pos[1] - last_control[1]) if last_control and last_command in "QT" else pos
                p2 = (v[0] + ox, v[1] + oy)
                current += quadratic(pos, p1, p2)
                last_control = p1
                pos = p2
            elif c == "A":
                p1 = (v[5] + ox, v[6] + oy)
                current += arc(pos, v[0], v[1], v[2], int(v[3]), int(v[4]), p1)
                pos = p1
                last_control = None
            last_command = c
    finish(False)
    return strokes


def attrs(tag):
    return dict(re.findall(r'([a-zA-Z-]+)="([^"]*)"', tag))


def rounded_rect(x, y, w, h, r):
    r = min(r, w / 2, h / 2)
    if r <= 0:
        return [((x, y), (x + w, y), (x + w, y + h), (x, y + h), (x, y))]
    d = "M%f %f H%f A%f %f 0 0 1 %f %f V%f A%f %f 0 0 1 %f %f H%f A%f %f 0 0 1 %f %f V%f A%f %f 0 0 1 %f %fZ" % (
        x + r, y, x + w - r, r, r, x + w, y + r, y + h - r, r, r, x + w - r, y + h, x + r, r, r, x, y + h - r, y + r, r, r, x + r, y)
    return [s for s, closed in path_strokes(d)]


def read_icon(name):
    text = open(os.path.join(SVG, name + ".svg")).read()
    strokes, dots, circles = [], [], []
    for tag in re.findall(r"<(?:path|circle|rect|line|polyline|polygon|ellipse)\b[^>]*>", text):
        a = attrs(tag)
        kind = re.match(r"<(\w+)", tag).group(1)
        if kind == "path":
            strokes += path_strokes(a["d"])
            # A shaded shape (the full folder): its closed outline filled, faint (fill-opacity).
            if a.get("fill", "none") != "none":
                filled.update(range(len(strokes) - 1, len(strokes)))
        elif kind == "circle":
            cx, cy, r = float(a["cx"]), float(a["cy"]), float(a["r"])
            # A dot (filled, or a stroked circle so small its line fills it): drawn filled, the line's
            # half width round it.
            if a.get("fill", "none") != "none" or r <= 1.01:
                dots.append((cx, cy, r + 1.0))
            else:
                circles.append((cx, cy, r))
        elif kind == "rect":
            x, y = float(a.get("x", 0)), float(a.get("y", 0))
            w, h = float(a["width"]), float(a["height"])
            r = float(a.get("rx", a.get("ry", 0)))
            strokes += [(s, True) for s in rounded_rect(x, y, w, h, r)]
        elif kind == "line":
            strokes.append(([(float(a["x1"]), float(a["y1"])), (float(a["x2"]), float(a["y2"]))], False))
        elif kind in ("polyline", "polygon"):
            v = [float(n) for n in re.findall(r"[-+]?(?:\d+\.?\d*|\.\d+)", a["points"])]
            pts = [(v[i], v[i + 1]) for i in range(0, len(v), 2)]
            strokes.append((pts + ([pts[0]] if kind == "polygon" else []), kind == "polygon"))
        elif kind == "ellipse":
            cx, cy, rx, ry = float(a["cx"]), float(a["cy"]), float(a["rx"]), float(a["ry"])
            d = "M%f %f A%f %f 0 1 1 %f %f A%f %f 0 1 1 %f %fZ" % (cx - rx, cy, rx, ry, cx + rx, cy, rx, ry, cx - rx, cy)
            strokes += path_strokes(d)
        # A dashed line (the wireframe box's hidden edges): cut into its dashes.
        dash = a.get("stroke-dasharray")
        if dash and strokes:
            on, off = [float(n) for n in re.findall(r"[\d.]+", dash)][:2]
            pts, closed = strokes.pop()
            pieces, piece, left, drawing = [], [pts[0]], on, True
            for p0, p1 in zip(pts, pts[1:]):
                seg = math.dist(p0, p1)
                at = 0.0
                while seg - at > left:
                    at += left
                    t = at / seg
                    q = (p0[0] + (p1[0] - p0[0]) * t, p0[1] + (p1[1] - p0[1]) * t)
                    if drawing:
                        piece.append(q)
                        pieces.append(piece)
                    piece = [q]
                    drawing = not drawing
                    left = on if drawing else off
                left -= seg - at
                if drawing:
                    piece.append(p1)
                else:
                    piece = [p1]
            if drawing and len(piece) > 1:
                pieces.append(piece)
            strokes += [(p, False) for p in pieces]
            # (dashes are drawn thinner, as the SVG says)
            for k in range(len(pieces)):
                thin.add(len(strokes) - 1 - k)
    return strokes, dots, circles


thin = set()
filled = set()


def main():
    lines = [
        "// RayEngine - the editor's icons, made by tools/icons/make_icons.py from tools/icons/svg (do not edit:",
        "// run it again). Lucide's (ISC licence, assets/icons/Lucide-LICENSE.txt) and two drawn for the engine.",
        "// Points on a 24 x 24 grid; strokes 2 wide (a thin one 1.5), round-ended.",
        "#pragma once",
        "",
        "namespace ray::icons",
        "{",
        "    struct Stroke { int first, count; bool closed, thin, filled; };   // (filled: shaded inside, faint)",
        "    struct Dot { float x, y, r; };",
        "    struct Shape { const char* name; int firstStroke, strokes, firstDot, dots, firstCircle, circles; };",
        "",
    ]
    points, strokes_out, dots_out, circles_out, shapes = [], [], [], [], []
    global thin, filled
    for editor_name, file in ICONS:
        thin = set()
        filled = set()
        strokes, dots, circles = read_icon(file)
        first_stroke = len(strokes_out)
        for k, (pts, closed) in enumerate(strokes):
            # (Points within 0.01 of the last dropped.)
            kept = [pts[0]]
            for p in pts[1:]:
                if math.dist(p, kept[-1]) > 0.01:
                    kept.append(p)
            if len(kept) < 2:
                continue
            strokes_out.append((len(points) // 2, len(kept), closed, k in thin, k in filled))
            for p in kept:
                points += [p[0], p[1]]
        shapes.append((editor_name, first_stroke, len(strokes_out) - first_stroke, len(dots_out), len(dots), len(circles_out), len(circles)))
        dots_out += dots
        circles_out += circles
    fmt = lambda v: ("%.2f" % v).rstrip("0").rstrip(".") + "f" if "." in ("%.2f" % v).rstrip("0").rstrip(".") else ("%.2f" % v).rstrip("0").rstrip(".") + ".f"
    lines.append("    inline constexpr float kPoints[] = {")
    for i in range(0, len(points), 16):
        lines.append("        " + ", ".join(fmt(v) for v in points[i:i + 16]) + ",")
    lines.append("    };")
    lines.append("    inline constexpr Stroke kStrokes[] = {")
    for s in strokes_out:
        lines.append("        { %d, %d, %s, %s, %s }," % (s[0], s[1], *("true" if v else "false" for v in s[2:5])))
    lines.append("    };")
    lines.append("    inline constexpr Dot kDots[] = {")
    for d in dots_out:
        lines.append("        { %s, %s, %s }," % (fmt(d[0]), fmt(d[1]), fmt(d[2])))
    if not dots_out:
        lines.append("        { 0.f, 0.f, 0.f },")
    lines.append("    };")
    lines.append("    inline constexpr Dot kCircles[] = {")
    for d in circles_out:
        lines.append("        { %s, %s, %s }," % (fmt(d[0]), fmt(d[1]), fmt(d[2])))
    if not circles_out:
        lines.append("        { 0.f, 0.f, 0.f },")
    lines.append("    };")
    lines.append("    // In the order of EditorIcons.h's Icon.")
    lines.append("    inline constexpr Shape kShapes[] = {")
    for s in shapes:
        lines.append("        { \"%s\", %d, %d, %d, %d, %d, %d }," % s)
    lines.append("    };")
    lines.append("}")
    with open(OUT, "w", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print("%d icons, %d strokes, %d points: %s" % (len(shapes), len(strokes_out), len(points) // 2, os.path.relpath(OUT, ROOT)))


if __name__ == "__main__":
    sys.exit(main())
