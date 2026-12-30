"""Build a review queue for ARR enemy skills. Never write directly to the live catalogue."""
import argparse
import csv
import json
import re
import struct
import sys
import xml.etree.ElementTree as ET
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
AUDIT = ROOT / "docs/capture-audit"
DATA = ROOT / "data"
DUTIES = {157: "sastasha", 164: "tamtara", 161: "copperbell", 169: "totorak",
          162: "halatali", 166: "haukke", 158: "brayflox", 163: "theSunkenTempleofQarn",
          170: "cuttersCry", 168: "stoneVigil", 171: "dzemaelDarkhold", 172: "theAurumVale",
          159: "theWanderersPalace", 167: "amdaporKeep", 217: "castrumMeridianum"}


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def records(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        yield from csv.DictReader(stream)


def inventory():
    """Recheck current spawn identity and level at every layout, including new placements."""
    names, zones, groups, layouts = {}, {}, defaultdict(list), {}
    for row in records(AUDIT / "enemy-skill-review.csv"):
        zones[int(row["territory"])] = (row["zone"], row["area"])
        names[int(row["name_id"])] = row["enemy"]
    # The original capture review predates the Castrum patrol audit.
    zones.setdefault(217, ("w1d4", "Castrum Meridianum"))
    for territory, (zone, _) in zones.items():
        for group in read(DATA / "bnpcs" / zone / (zone + ".json")).values():
            for layout, obj in group.get("bnpcs", {}).items():
                b = obj["baseInfo"]
                key = territory, b["nameId"], b["baseId"]
                # Match EnemySkills::ordinarySpawn for Stone Vigil's triggered window packs.
                window_sprite = key == (168, 114, 1465)
                if ((obj["popInfo"]["nonpop"] == 1 and not window_sprite) or b["fateLayoutLabelId"] or
                        not all(key) or not b["level"]):
                    continue
                groups[key].append((int(layout), b["level"]))
                layouts[territory, int(layout)] = key
    return names, zones, groups, layouts


def ambient():
    result = defaultdict(set)
    for territory, directory in DUTIES.items():
        for file in (DATA / "encounterTimelines/dungeons" / directory).glob("*.json"):
            for rule in read(file).get("ambientActions", []):
                result[territory, rule["nameId"]].update(rule.get("rotation") or [rule["actionId"]])
    return result


def dungeon_behaviors(catalogue, groups, enabled, existing, actions):
    """Report hazards and explicit auto-only profiles separately from combat rotations."""
    result = {}
    reserved = {}
    for territory, directory in DUTIES.items():
        auto = {}
        for file in (DATA / "encounterTimelines/dungeons" / directory).glob("*.json"):
            definition = read(file)
            if definition.get("completion", {}).get("type") == "ambient":
                for rule in definition.get("combatProfiles", []):
                    auto[rule["nameId"], rule.get("baseId", 0)] = rule["autoAttackId"]
            for actor in definition.get("actors", []):
                if "layoutId" in actor:
                    reserved[territory, actor["layoutId"]] = definition
        for key in groups:
            zone, name, base = key
            if zone != territory or enabled.get(key) or existing.get(key[:2]):
                continue
            aid = auto.get((name, base), auto.get((name, 0)))
            if aid:
                if aid not in actions:
                    raise ValueError(f"Unknown auto-attack {aid} for {key}")
                result[key] = ("auto-attack", aid)

    # The eight Mark XLIII mini cannons have no senses or outgoing casts in the reports.
    for key in groups:
        if key == (217, 2206, 1885):
            result[key] = ("static cannon", 0)

    for rule in catalogue["hazards"]:
        key = rule["territory"], rule["nameId"], rule["baseId"]
        aid = rule["actionId"]
        if (key not in groups or key in result or key in enabled or existing.get(key[:2])
                or aid not in actions or not 1 <= rule["triggerRange"] <= 50
                or not 1 <= rule["potency"] <= 1000 or not 0 <= rule.get("fuseMs", 0) <= 30000
                or rule["cooldownMs"] and not 1000 <= rule["cooldownMs"] <= 600000):
            raise ValueError(f"Invalid or duplicate dungeon hazard {key}")
        if any((key[0], layout) in reserved for layout, _ in groups[key]):
            raise ValueError(f"Dungeon hazard {key} reserved as an encounter participant")
        result[key] = ("hazard", aid)

    for key in enabled:
        for layout, _ in groups[key]:
            timeline = reserved.get((key[0], layout))
            if (timeline and not timeline.get("useEnemySkills") and
                    not any(rule["nameId"] == key[1] for rule in timeline.get("actions", []))):
                raise ValueError(f"Encounter suppresses mapped skills for {key} layout {layout}")
    return result


# BNpcBase.Battalion == 0 in the installed ARR sheets. Scope these to field
# layouts so new bases stay visible in the queue until someone reviews them.
FRIENDLY_BASES = {*range(580, 587), *range(783, 799), 1342, *range(1773, 1779)}


def field_exclusion(key):
    territory, name, base = key
    if territory not in DUTIES:
        if name == 541:
            return "striking dummy"
        if base in FRIENDLY_BASES:
            return "friendly"
    return None


def validate(catalogue, groups, existing, actions):
    enabled = defaultdict(set)
    covered = set()
    bands = defaultdict(list)
    for profile in catalogue["profiles"]:
        key = profile["territory"], profile["nameId"], profile["baseId"]
        band = profile["minLevel"], profile["maxLevel"]
        previous = bands[key, profile.get("layoutId", 0)]
        if any(low <= band[1] and high >= band[0] for low, high in previous):
            raise ValueError(f"Overlapping level bands for {key}")
        previous.append(band)
        hits = [(key[0], layout) for layout, level in groups.get(key, [])
                if profile["minLevel"] <= level <= profile["maxLevel"]
                and profile.get("layoutId", layout) == layout]
        if not hits or existing.get(key[:2]):
            raise ValueError(f"{key} has no eligible spawn or already has ambient skills")
        for territory, layout in hits:
            identity = territory, layout, "layoutId" in profile
            if identity in covered:
                raise ValueError(f"Conflicting profiles for {identity}")
            covered.add(identity)
        if field_exclusion(key):
            raise ValueError(f"Non-combat field profile {key}")
        attack = profile.get("autoAttackId")
        if {"autoAttackId", "combatRange", "stationary"} & profile.keys():
            reach = profile.get("combatRange")
            if (type(attack) is not int or (attack and actions.get(attack, "").casefold() != "attack")
                    or type(reach) is not int or not 1 <= reach <= 50
                    or type(profile.get("stationary", False)) is not bool):
                raise ValueError(f"Invalid combat profile for {key}")
        if not profile["skills"] and not attack:
            raise ValueError(f"Empty skill set for {key}")
        used = set()
        for skill in profile["skills"]:
            aid = skill["actionId"]
            if aid in used or aid not in actions or actions[aid].casefold() == "attack":
                raise ValueError(f"Invalid action {aid} for {key}")
            effect = catalogue["effects"][str(aid)]
            if actions[aid].casefold() != effect["name"].casefold():
                raise ValueError(f"Action name mismatch for {aid}")
            if effect.get("selfDestruct") and not skill.get("once"):
                raise ValueError(f"Repeatable suicide action {aid}")
            if not (type(skill.get("minRange", 0)) is int and type(skill["range"]) is int
                    and 0 <= skill.get("minRange", 0) < skill["range"] <= 50
                    and 1000 <= skill["cooldownMs"] <= 600000
                    and 0 <= skill["initialDelayMs"] <= 600000
                    and 0 <= skill.get("hpMin", 0) <= skill.get("hpMax", 100) <= 100):
                raise ValueError(f"Invalid timing, range or HP gate for {key} action {aid}")
            used.add(aid)
        enabled[key].update(used)
    return enabled, len({i[:2] for i in covered})


def packet_events(path, layouts):
    """3.3 server IPC only. Bind source actor IDs to their current layout lifetime."""
    actors = {}
    health = {}
    zone = 0
    for _, node in ET.iterparse(path):
        if node.tag != "PacketEntry":
            continue
        direction, opcode = node.findtext("Direction"), node.findtext("Message")
        # SystemMsTime can be the export time shared by unrelated casts.
        raw, stamp = node.findtext("Data"), node.findtext("PacketUnixTime")
        node.clear()
        if direction != "S" or opcode not in {"019A", "0190", "0191", "0196", "0146", "0147", "0140", "0141", "0142"}:
            continue
        packet = bytes.fromhex(raw or "")
        if len(packet) < 36 or packet[18:20] != int(opcode, 16).to_bytes(2, "little"):
            continue
        stamp = stamp or str(struct.unpack_from("<I", packet, 24)[0])
        source = struct.unpack_from("<I", packet, 4)[0]
        if opcode == "019A":
            zone = struct.unpack_from("<H", packet, 34)[0]
            actors.clear()
            health.clear()
        elif opcode == "0191" and len(packet) >= 40:
            removed = struct.unpack_from("<I", packet, 36)[0]
            actors.pop(removed, None)
            health.pop(removed, None)
        elif opcode == "0190":
            actors.pop(source, None)
            if len(packet) != 680:
                continue
            layout, name, base, director = struct.unpack_from("<4I", packet, 32)
            key = zone, name, base
            if not director and layouts.get((zone, layout)) == key:
                actors[source] = key, layout, packet[138]
                health[source] = struct.unpack_from("<I4xI", packet, 140)
        elif opcode == "0140" and source in actors and len(packet) >= 44:
            health[source] = struct.unpack_from("<II", packet, 36)
        elif opcode == "0141" and len(packet) >= 56:
            victim = struct.unpack_from("<I", packet, 36)[0]
            if victim in actors:
                health[victim] = struct.unpack_from("<I4xI", packet, 44)
        elif source in actors and len(packet) >= 56:
            key, layout, level = actors[source]
            if opcode == "0142":
                if struct.unpack_from("<H", packet, 32)[0] == 15:
                    action = struct.unpack_from("<I", packet, 44)[0]
                    yield key, action, "interrupt", (source, layout, stamp, 0), "", level, health[source]
                continue
            if opcode not in ("0196", "0146", "0147"):
                continue
            start = opcode == "0196"
            action = struct.unpack_from("<H", packet, 32 if start else 40)[0]
            target = struct.unpack_from("<I", packet, 44 if start else 32)[0]
            result = 0 if start else struct.unpack_from("<I", packet, 52)[0]
            yield key, action, "start" if start else "result", (source, layout, stamp, result), target, level, health[source]


def act_events(path, groups):
    """ACT network log. Spawn names and bases are decimal, zone and skill IDs are hex."""
    actors = {}
    zone = 0
    with path.open(encoding="utf-8-sig", errors="replace") as stream:
        for line in stream:
            f = line.rstrip().split("|")
            if len(f) < 3:
                continue
            kind, time, actor = f[:3]
            if kind == "01":
                actors.clear()
                zone = int(actor, 16) if re.fullmatch(r"[0-9a-fA-F]+", actor) else 0
            elif kind in ("03", "04"):
                actors.pop(actor, None)
                if kind == "03" and len(f) > 10 and f[9].isdigit() and f[10].isdigit():
                    key = zone, int(f[9]), int(f[10])
                    if key in groups and re.fullmatch(r"[0-9a-fA-F]+", f[5]):
                        actors[actor] = key, int(f[5], 16)
            elif actor in actors and kind in ("20", "21", "22") and len(f) > 6:
                if not re.fullmatch(r"[0-9a-fA-F]+", f[4]):
                    continue
                key, level = actors[actor]
                phase = "start" if kind == "20" else "result"
                # Sequence is shared by all target lines of an AoE in current ACT logs.
                seq = f[41] if kind in ("21", "22") and len(f) > 43 else ""
                if kind == "22" and seq and f[42].lstrip("0"):
                    continue
                yield key, int(f[4], 16), phase, (actor, "", time, seq), f[6], level, ("", "")
            elif actor in actors and kind == "23" and len(f) > 4 and re.fullmatch(r"[0-9a-fA-F]+", f[4]):
                key, level = actors[actor]
                yield key, int(f[4], 16), "interrupt", (actor, "", time, ""), "", level, ("", "")


def collect_leads(payload, names, zones, groups, by_name):
    sources = defaultdict(list)
    for key in groups:
        sources[zones[key[0]][1], names.get(key[1], "").casefold()].append(key)
    for spell in payload["results"]:
        for source in spell["sources"]:
            who, _, area = source["text"].partition(" - ")
            area = re.sub(r"\s+\(\d+,\s*\d+\)$", "", area.strip())
            matches = sources.get((area, who.casefold()), [])
            if len(matches) == 1:
                for aid in by_name.get(spell["name"].casefold(), []):
                    yield matches[0], aid


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--xml", nargs="+", type=Path, help="3.3 PacketEntry XML captures")
    parser.add_argument("--act", nargs="+", type=Path, help="ACT network logs")
    parser.add_argument("--collect", type=Path, help="saved https://ffxivcollect.com/api/spells JSON")
    parser.add_argument("--output", type=Path, help="write candidate CSV to a new file")
    parser.add_argument("--events", type=Path, help="write deduplicated local events to a new file")
    parser.add_argument("--check", action="store_true", help="validate only")
    args = parser.parse_args()
    names, zones, groups, layouts = inventory()
    existing = ambient()
    actions = {int(i): a["name"] for path in (DATA / "actions").glob("*.json")
               for i, a in read(path).items()}
    by_name = defaultdict(list)
    for aid, name in actions.items():
        by_name[name.casefold()].append(aid)
    catalogue = read(DATA / "enemySkills.json")
    enabled, count = validate(catalogue, groups, existing, actions)
    special = dungeon_behaviors(catalogue, groups, enabled, existing, actions)
    for mode in ("auto-attack", "hazard"):
        total = sum(len(groups[k]) for k, (kind, _) in special.items() if kind == mode)
        print(f"{total} dungeon {mode} placements", file=sys.stderr)
    print(f"{len(enabled)} profiles, {sum(map(len, enabled.values()))} assignments, "
          f"{count} default placements, {len(groups)} groups scanned", file=sys.stderr)
    fields = {k: len(v) for k, v in groups.items() if k[0] not in DUTIES}
    counts = defaultdict(int)
    for k, size in fields.items():
        state = field_exclusion(k) or ("scheduled" if enabled.get(k) else
                                       "auto-attack" if k in enabled else "unresearched")
        counts[state] += size
    print("Field placements: " + ", ".join(f"{n} {s}" for s, n in sorted(counts.items())), file=sys.stderr)
    if args.check:
        return

    leads, events = defaultdict(set), {}
    # Some 3.3 sheet rows have no entry in the local action LUT. Keep these visible for review.
    sheet_names = {}
    for row in records(AUDIT / "enemy-skill-review.csv"):
        for name, ids in zip(row["research_leads"].split(" / "), row["local_action_id_candidates"].split(" / ")):
            if name:
                for aid in map(int, ids.split("|")):
                    if aid not in actions and aid not in sheet_names:
                        sheet_names[aid] = name
                        by_name[name.casefold()].append(aid)
    for row in records(AUDIT / "enemy-skill-review.csv"):
        key = tuple(int(row[x]) for x in ("territory", "name_id", "base_id"))
        if key in groups:
            for name in row["research_leads"].split(" / "):
                if name:
                    for aid in by_name[name.casefold()]:
                        leads[key, aid].add("name match")
    for row in records(AUDIT / "actors.csv"):
        key = tuple(int(row[x]) for x in ("territory", "name_id", "base_id"))
        if not int(row["director_low16"]) and layouts.get((key[0], int(row["layout"]))) == key:
            for aid in re.findall(r"(\d+) x", row["action_result_ids_and_counts"]):
                leads[key, int(aid)].add("actor export")
    if args.collect:
        for pair in collect_leads(read(args.collect), names, zones, groups, by_name):
            leads[pair].add("collect")
    for kind, files in [("3.3", args.xml), ("ACT", args.act)]:
        for path in files or []:
            iterator = packet_events(path, layouts) if kind == "3.3" else act_events(path, groups)
            for key, aid, phase, identity, target, level, health in iterator:
                # A result with multiple targets counts once. Keep starts even without a result.
                events.setdefault((kind, key, aid, phase, identity), (path.name, target, level, health))
                leads[key, aid].add(kind + " " + phase)
    if args.xml or args.act:
        print(f"{len(events)} distinct events on eligible spawns", file=sys.stderr)
    if args.events:
        with args.events.open("x", encoding="utf-8", newline="") as out:
            writer = csv.writer(out)
            writer.writerow(["format", "territory", "name", "base", "action", "phase", "source", "layout", "time", "result_id",
                             "file", "target", "level", "hp", "max_hp"])
            for (kind, key, aid, phase, identity), (filename, target, level, health) in events.items():
                writer.writerow([kind, *key, aid, phase, *identity, filename, target, level, *health])

    def report(out):
        writer = csv.writer(out)
        writer.writerow(["territory", "name", "base", "enemy", "placements", "action", "skill", "evidence", "state"])
        attacks = {(r["territory"], r["nameId"], r["baseId"]): r["autoAttackId"]
                   for r in catalogue["profiles"] if r.get("autoAttackId")}
        for key in sorted(groups):
            assigned = existing[key[:2]] | enabled[key]
            mode, special_id = special.get(key, ("scheduled", 0))
            if special_id:
                assigned.add(special_id)
            if key in attacks:
                assigned.add(attacks[key])
            ids = {aid for k, aid in leads if k == key and actions.get(aid, "").casefold() != "attack"} | assigned
            for aid in sorted(ids) or [0]:
                state = (field_exclusion(key) or ("auto-attack" if aid == attacks.get(key) else
                         mode if aid in assigned or (not aid and key in special) else "unresearched" if not aid else
                         "unknown ID" if aid not in actions and aid not in sheet_names else
                         "missing LUT" if aid not in actions else "review"))
                writer.writerow([*key, names.get(key[1], ""), len(groups[key]), aid or "", actions.get(aid, sheet_names.get(aid, "")),
                                 " | ".join(sorted(leads.get((key, aid), ()))), state])
    if args.output:
        with args.output.open("x", encoding="utf-8", newline="") as out:
            report(out)
    else:
        # Windows pipes default to the system code page. Match --output for all sheet names.
        if hasattr(sys.stdout, "reconfigure"):
            sys.stdout.reconfigure(encoding="utf-8", newline="")
        report(sys.stdout)


if __name__ == "__main__":
    main()
