# Mockups

The screens of [DESIGN.md](../DESIGN.md), as files for a design canvas on
claude.ai. `gen/` writes them:

```sh
python3 gen/lineicon.py   # project/LineIcon.dc.html, the glyphs
python3 gen/v3cam.py      # every v3 screen, Tile3D, the system board
```

`v3.py` holds the colours and the parts; `v3cam.py` runs it and then writes
the camera, recording and library screens. `Scene.dc.html` is a drawn
stand-in for the camera picture. `Pair.dc.html` and `Takes.dc.html` are from
round 1; `v3.py` reads them.
