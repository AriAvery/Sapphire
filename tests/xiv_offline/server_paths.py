"""Run with python -B tests/xiv_offline/server_paths.py from Sapphire."""

import json
import math
from pathlib import Path


DATA = Path(__file__).resolve().parents[2] / "data"
TIMELINES = DATA / "encounterTimelines"


def load(file):
    return json.loads(file.read_bytes())


def position(coords, label):
    if not isinstance(coords, list) or len(coords) != 3 or not all(
        type(c) in (float, int) and math.isfinite(c) for c in coords
    ):
        raise ValueError(f"{label} invalid position {coords}")
    return coords


def load_routes():
    routes = {}
    for file in (DATA / "bnpcs").glob("*/*_paths.json"):
        zone = file.parent.name
        if file.stem != zone + "_paths":
            raise ValueError(f"Unreachable path file {file}")
        for key, route in load(file).items():
            label = (zone, int(key))
            if not 0 < int(key) <= 0xFFFFFFFF or str(int(key)) != key or not route["controlPoints"]:
                raise ValueError(f"Invalid route {zone}/{key}")
            origin = position(route["position"], label)
            routes[label] = [
                tuple(a + b for a, b in zip(origin, position(p["position"], label)))
                for p in route["controlPoints"]
            ]
    return routes


def check_layouts(routes):
    count = 0
    for zone in (DATA / "bnpcs").iterdir():
        file = zone / (zone.name + ".json")
        if not file.exists():
            continue
        for group in load(file).values():
            for layout, npc in group.get("bnpcs", {}).items():
                path = npc["Behaviour"]["serverPathId"]
                if path:
                    if (zone.name, path) not in routes:
                        raise ValueError(f"{zone.name}/{layout} missing server path {path}")
                    if layout == "4000401" and (zone.name, path) != ("r1r1", 4235920):
                        raise ValueError("Unexpected All-seeing Eye route")
                    count += 1
    return count


def check_escorts(routes):
    escorts = set()
    for file in (TIMELINES / "fates").glob("*/*.json"):
        encounter = load(file)
        completion = encounter.get("completion", {})
        if "escortDestination" in completion:
            raise ValueError(f"{file} still uses a fixed escort destination")
        path = completion.get("escortPathId")
        if not path:
            continue
        fate = encounter["fate"]
        escort = next(a for a in encounter["actors"] if a.get("layoutId") == fate["startLayout"])
        start = escort["binding"]["position"]
        arena = encounter["arena"]
        cx, cy, cz = arena["center"]
        last = start
        for x, y, z in routes[file.parent.name, path]:
            if abs(y - cy) > arena["height"] or math.hypot(x - cx, z - cz) > arena["radius"]:
                break
            last = (x, y, z)
        if math.dist(start, last) <= 4:
            raise ValueError(f"{file} has no distinct in-bounds escort destination")
        escorts.add(fate["id"])
    missing = {217, 289, 334, 354, 432, 434, 491, 501, 529, 642} - escorts
    if missing:
        raise ValueError(f"Missing escort bindings {missing}")
    return len(escorts)


def check_dungeons(routes):
    # Minimum lengths used by scripts, including all twelve Isgebind lanes.
    required = {
        "s1d1": {4092910: 2, 4092927: 2},
        "r1r1": {4235920: 11},
        "w1d1": {85001001: 2, 85001002: 3},
        "r1d1": {85011001: 2, **dict.fromkeys(range(85011010, 85011022), 2)},
        "f1d3": {4246719: 7},
        "s1d4": {85017001: 2},
        "w1d6": {85018001: 40, 85018002: 40},
        "f1d4": {85019001: 12},
    }
    for zone, paths in required.items():
        for path, minimum in paths.items():
            if len(routes[zone, path]) < minimum:
                raise ValueError(f"{zone}/{path} needs at least {minimum} points")


if __name__ == "__main__":
    routes = load_routes()
    bindings = check_layouts(routes)
    escorts = check_escorts(routes)
    check_dungeons(routes)
    print(f"Checked {len(routes)} routes, {bindings} NPC bindings, {escorts} escorts and scripted dungeon routes")
