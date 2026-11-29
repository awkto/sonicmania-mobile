#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Generate web/object-groups.json for the map viewer from the game source:
enemies = objects whose code uses the badnik hit checks (minus a few gimmicks)."""
import json, pathlib, re
root = pathlib.Path(__file__).resolve().parent.parent
objs = root / "SonicMania/Objects"
enemies = set()
for f in objs.rglob("*.c"):
    if f.stem == "Player":
        continue
    if re.search(r"Player_CheckBadnik(Touch|Break)", f.read_text(errors="ignore")):
        enemies.add(f.stem)
not_enemies = {"ItemBox", "CircleBumper", "WallBumper", "PimPom", "Ice", "LoveTester", "Pinata", "FlowerPod", "FBZTrash", "MSHologram"}
out = {
    "enemies": sorted(enemies - not_enemies),
    "rings": ["Ring"],
    "special": ["SpecialRing"],
    "breakable": ["BreakableWall", "CollapsingPlatform", "CollapsingSand", "BreakBar", "Crate"],
    "hidden": ["HUD", "TitleCard", "WaterfallSound", "Music", "DebugMode", "PauseMenu", "ActClear", "Zone", "Camera", "FXFade", "FXRuby", "FXTrail", "Water"],
}
p = root / "web/object-groups.json"
p.write_text(json.dumps(out, indent=1) + "\n")
print("wrote", p, {k: len(v) for k, v in out.items()})
