#!/usr/bin/env python3
"""Writes the app's line glyphs into its asset catalog, from the same paths
the mockups draw (mockups/gen/lineicon.py), so the two cannot drift apart.

    python3 apps/ios/scripts/make_glyphs.py

Each glyph is a template image (tinted by the app), kept as vectors: 24-unit
grid, 2-unit stroke, round ends, as on the mockups' tiles (apps/ios/DESIGN.md).
"""
import ast
import json
import os
import shutil

here = os.path.dirname(os.path.abspath(__file__))
source = os.path.join(here, "..", "mockups", "gen", "lineicon.py")
out = os.path.join(here, "..", "App", "Resources", "Assets.xcassets", "Glyphs")

# Read the paths without running the generator (it writes a file when run).
tree = ast.parse(open(source).read())
paths = next(ast.literal_eval(node.value) for node in tree.body
             if isinstance(node, ast.Assign) and getattr(node.targets[0], "id", "") == "P")

shutil.rmtree(out, ignore_errors=True)
os.makedirs(out)
json.dump({"info": {"author": "xcode", "version": 1}, "properties": {"provides-namespace": True}},
          open(os.path.join(out, "Contents.json"), "w"), indent=2)
for name, body in paths.items():
    folder = os.path.join(out, name + ".imageset")
    os.makedirs(folder)
    svg = ('<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" '
           'stroke="#000000" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">' + body + "</svg>\n")
    open(os.path.join(folder, name + ".svg"), "w").write(svg)
    json.dump({
        "images": [{"filename": name + ".svg", "idiom": "universal"}],
        "info": {"author": "xcode", "version": 1},
        "properties": {"preserves-vector-representation": True, "template-rendering-intent": "template"},
    }, open(os.path.join(folder, "Contents.json"), "w"), indent=2)
print(f"{len(paths)} glyphs: {', '.join(paths)}")
