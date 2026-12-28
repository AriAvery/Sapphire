"""Cross-check early ARR duties against the supplied 3.3 actor export."""
import csv
import json
import re
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
DUTIES = {157: ("sastasha", "s1d1"), 164: ("tamtara", "f1d1"), 161: ("copperbell", "w1d1"),
          192: ("stingingBack", "go006"), 202: ("IfritNormal", "w1fa")}


def load(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def audit(territory, duty, zone, rows):
    groups = load(ROOT / "data" / "bnpcs" / zone / (zone + ".json"))
    layouts = {int(key): npc["baseInfo"] for group in groups.values()
               for key, npc in group["bnpcs"].items()}
    participants = {}
    profiles = {}
    actions = set()
    timelines = ROOT / "data/encounterTimelines"
    paths = ([timelines / "trials/IfritNormal.json"] if territory == 202
             else (timelines / "dungeons" / duty).glob("*.json"))
    for path in paths:
        timeline = load(path)
        for actor in timeline.get("actors", []):
            if actor["type"] == "bnpc":
                participants[actor["layoutId"]] = actor
        for profile in timeline.get("combatProfiles", []):
            profiles[profile["nameId"], profile.get("baseId"), profile.get("layoutId")] = profile
        for key in ("actions", "ambientActions"):
            for action in timeline.get(key, []):
                actions.add((action["nameId"], action["actionId"]))

    checked = set()
    for row in rows:
        if int(row["territory"]) != territory:
            continue
        layout = int(row["layout"])
        name, base = int(row["name_id"]), int(row["base_id"])
        info = layouts[layout]
        if (info["nameId"], info["baseId"], info["level"]) != (name, base, int(row["level"])):
            raise ValueError(f"{duty} layout {layout} identity mismatch")
        profile = (profiles.get((name, base, layout)) or profiles.get((name, base, None))
                   or profiles.get((name, None, None), {}))
        actor = participants.get(layout, {})
        hp = actor.get("hp") if int(row["director_low16"]) else profile.get("roamingHp")
        if hp != int(row["max_hp"]):
            raise ValueError(f"{duty} layout {layout} HP {hp} differs from {row['max_hp']}")
        if territory == 192 and actor["binding"]["activation"] != "initial":
            raise ValueError(f"Stinging Back layout {layout} must be present at entry")
        if layout == 4126284 and 1 + len(actor["subactors"]) != int(row["creates"]):
            raise ValueError("Ifrit helper group size differs from the entry capture")
        scheduled = {point["data"]["actionId"] for phase in actor.get("phases", [])
                     for schedule in phase["schedules"] for point in schedule["timepoints"]
                     if point["type"] == "castAction"}
        for action in map(int, re.findall(r"(\d+) x", row["action_result_ids_and_counts"])):
            if (action != profile.get("autoAttackId") and action not in scheduled
                    and (name, action) not in actions):
                raise ValueError(f"{duty} layout {layout} missing action {action}")
        checked.add(layout)
    if not checked:
        raise ValueError(f"No capture rows for {duty}")
    print(f"{duty} matched identity, HP and observed action IDs for {len(checked)} layouts")


if __name__ == "__main__":
    with (ROOT / "docs/capture-audit/actors.csv").open(encoding="utf-8-sig", newline="") as stream:
        samples = list(csv.DictReader(stream))
    for territory, (duty, zone) in DUTIES.items():
        audit(territory, duty, zone, samples)
