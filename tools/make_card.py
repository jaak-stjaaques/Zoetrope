#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The screenshots (docs/screenshots/) and the FM-1 Firmware Hub card (docs/fmhub-card.png: the boot logo and three
pages, 988 x 988, as LOOPHEADS', SWELL's, SINEFX's, LARSEN's, SKIRL's, ROSIN's and CEPHEID's cards), from the host build's screens:

  sh tests/run_host.sh tests/scripts/shots.txt && python3 tools/make_card.py"""
from pathlib import Path

from PIL import Image

root = Path(__file__).resolve().parent.parent
host = root / "build/host"
shots = {"boot": 900, "home": 3150, "edit": 3500, "env": 3900, "lamp": 4300, "shutter": 4700, "rotor": 5100,
         "lfo": 6000, "arp": 7200, "seq": 14000, "glo": 14400, "glo2": 14700}
out = root / "docs/screenshots"
out.mkdir(parents=True, exist_ok=True)
for name, t in shots.items():
    Image.open(host / f"dinghy-{t}.png").convert("RGB").save(out / f"{name}.png")
    print("docs/screenshots/" + name + ".png")

card = Image.new("RGB", (988, 988), (25, 28, 32))
for i, name in enumerate(["boot", "home", "edit", "shutter"]):
    card.paste(Image.open(out / f"{name}.png").resize((480, 480), Image.NEAREST), (8 + (i % 2) * 492, 8 + (i // 2) * 492))
card.save(root / "docs/fmhub-card.png")
print("docs/fmhub-card.png")
