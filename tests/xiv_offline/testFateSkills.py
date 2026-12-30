import csv
import json
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DATA = ROOT / "data"
FATES = DATA / "encounterTimelines" / "fates"
LEGACY_UNSCOPED = {120, 136, 142}


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def rule_actions(rule):
    return rule["rotation"] if "rotation" in rule else [rule.get("actionId")]


class FateSkillsTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.effects = read(DATA / "enemySkills.json")["effects"]
        cls.fate_paths = sorted(FATES.glob("*/*.json"))
        cls.zone_names = sorted({path.parent.name for path in cls.fate_paths})
        cls.zone_files = sorted(
            path for path in (DATA / "bnpcs").glob("*/*.json")
            if path.stem == path.parent.name
            and path.parent.name in cls.zone_names
        )
        cls.spawns = {}
        for path in cls.zone_files:
            zone_spawns = cls.spawns.setdefault(path.parent.name, {})
            for group in read(path).values():
                for layout, obj in group.get("bnpcs", {}).items():
                    zone_spawns[layout] = obj["baseInfo"]
        cls.fates = [read(path) for path in cls.fate_paths]
        cls.by_id = {
            fate["fate"]["id"]: (path, fate)
            for path, fate in zip(cls.fate_paths, cls.fates)
        }

    def hostile_identities(self, fate_path, fate):
        zone_spawns = self.spawns[fate_path.parent.name]
        result = {}
        for actor in fate.get("actors", []):
            if actor.get("type") != "bnpc" or actor.get("friendly", False):
                continue
            base = zone_spawns[str(actor["layoutId"])]
            key = (
                actor.get("nameId", base["nameId"]),
                actor.get("baseId", base["baseId"]),
            )
            result.setdefault(key, set()).add(actor.get("name", "").casefold())
        return result

    def friendly_combat_ally_identities(self, fate_path, fate):
        zone_spawns = self.spawns[fate_path.parent.name]
        result = {}
        for actor in fate.get("actors", []):
            if actor.get("type") != "bnpc":
                continue
            if actor.get("friendly") is not True or actor.get("combatAlly") is not True:
                continue
            base = zone_spawns.get(str(actor.get("layoutId")))
            if base is None:
                continue
            key = (base["nameId"], base["baseId"])
            result.setdefault(key, set()).add(actor.get("name", "").casefold())
        return result

    def keys_for_actor_name(self, fate_path, fate, name):
        return {
            key
            for key, names in self.hostile_identities(fate_path, fate).items()
            if name.casefold() in names
        }

    def action_ids_for(self, fate, key):
        return [
            action_id
            for rule in fate.get("ambientActions", [])
            if (rule.get("nameId"), rule.get("baseId")) == key
            for action_id in rule_actions(rule)
        ]

    def test_zone_inventory(self):
        self.assertEqual(len(self.zone_files), 17)
        self.assertTrue(self.spawns)
        self.assertEqual(len(self.fates), 426, "Expected 426 FATE encounters")

    def test_new_ambient_actions(self):
        for fate_path, fate in zip(self.fate_paths, self.fates):
            fid = fate["fate"]["id"]
            hostile = self.hostile_identities(fate_path, fate)
            friendly_combat_allies = self.friendly_combat_ally_identities(fate_path, fate)
            allowed_actors = set(hostile) | set(friendly_combat_allies)
            seen = {}
            rules = fate.get("ambientActions", [])
            self.assertIsInstance(rules, list, f"FATE {fid} ambientActions")
            for rule in rules:
                if fid in LEGACY_UNSCOPED and "baseId" not in rule:
                    continue
                name_id = rule.get("nameId")
                base_id = rule.get("baseId")
                self.assertIs(type(name_id), int, f"FATE {fid} invalid nameId")
                self.assertIs(type(base_id), int, f"FATE {fid} invalid baseId")
                self.assertGreater(name_id, 0, f"FATE {fid} invalid nameId")
                self.assertGreater(base_id, 0, f"FATE {fid} invalid baseId")
                key = (name_id, base_id)
                self.assertIn(key, allowed_actors,
                              f"FATE {fid} rule {key} has no hostile actor or friendly combat ally")
                self.assertIn(type(rule.get("range")), (int, float),
                              f"FATE {fid} invalid range for {key}")
                self.assertGreater(rule.get("range"), 0, f"FATE {fid} invalid range for {key}")
                for field in ("cooldownMs", "initialDelayMs"):
                    value = rule.get(field)
                    self.assertIs(type(value), int, f"FATE {fid} invalid {field} for {key}")
                    threshold = field == "initialDelayMs" and rule.get("once") and "hpMax" in rule
                    self.assertGreaterEqual(value, 0 if threshold else 1, f"FATE {fid} invalid {field} for {key}")
                used = seen.setdefault(key, set())
                for action_id in rule_actions(rule):
                    self.assertIs(type(action_id), int, f"FATE {fid} invalid actionId for {key}")
                    self.assertGreater(action_id, 0, f"FATE {fid} invalid actionId for {key}")
                    self.assertNotIn(action_id, used,
                                     f"FATE {fid} duplicate actionId {action_id} for {key}")
                    signal = action_id == 778 and 196 <= fid <= 207 and key == (887, 882)
                    if str(action_id) not in self.effects and not signal:
                        self.assertGreater(rule.get("fallbackPotency", 0), 0,
                                           f"FATE {fid} missing effect for action {action_id}")
                    used.add(action_id)

    def test_review_table_matches_timelines(self):
        path = ROOT / "docs" / "capture-audit" / "fate-skills.csv"
        with path.open(encoding="utf-8", newline="") as stream:
            rows = list(csv.DictReader(stream))
        actual = {}
        for row in rows:
            key = tuple(int(row[k]) for k in ("fate", "name_id", "base_id"))
            self.assertNotIn(key, actual)
            actual[key] = tuple(set(map(int, row[col].split()))
                                for col in ("auto_attack", "new_skills", "existing_skills"))
        expected = {}
        for fid, (path, fate) in self.by_id.items():
            for n, b in self.hostile_identities(path, fate):
                auto = {r["autoAttackId"] for r in fate.get("combatProfiles", [])
                        if (r["nameId"], r["baseId"]) == (n, b)}
                legacy = {a for r in fate.get("ambientActions", [])
                          if r["nameId"] == n and "baseId" not in r for a in rule_actions(r)}
                expected[fid, n, b] = (auto, set(self.action_ids_for(fate, (n, b))), legacy)
        self.assertEqual(expected, actual)

    def test_native_fate_starters(self):
        # Starter layouts and 3.3 FateEvent Yes/No rows, including seasonal stand-ins.
        prompts = {
            136: (3895606, 19, 0),  # Training Day
            143: (3895962, 31, 0),  # Now I See Bees I Won
            148: (3895967, 20, 21),  # What a Bee Wants
            158: (3920873, 25, 26),  # The Negotiators
            166: (3895687, 22, 23),  # Another Round
            195: (4086684, 33, 0),  # Attack on Highbridge: Denouement
            217: (4082423, 88, 0),  # What Have You Done for Mead Lately
            223: (4086961, 35, 0),  # A Mad, Mad, Mad Sergeant
            225: (4096842, 36, 37),  # Thwack-a-Mole
            226: (4089252, 55, 0),  # Yellow-bellied Greenbacks
            229: (4083179, 32, 0),  # The Orange Boxes
            246: (4103165, 39, 40),  # Fight the Flower
            249: (4104259, 43, 0),  # You Call That a Toad
            251: (4103242, 41, 61),  # Man of the Flour
            260: (4127851, 49, 0),  # Away in a Bilge Hold
            261: (4143928, 56, 0),  # In the Name of Love
            267: (4323551, 170, 0),  # Finding Wine
            271: (4317462, 154, 0),  # Thrill of the Hunt
            289: (4176045, 110, 0),  # Absolutely, Positively
            331: (4321584, 166, 0),  # Peeping Ja uses the sergeant beside the boss.
            334: (4142242, 73, 0),  # Consigned, Sealed, and Undelivered
            344: (4098211, 47, 63),  # Deface the Facts
            354: (4176113, 111, 0),  # Tripped up by the Fruit of Another
            370: (4145853, 57, 0),  # Something to Prove
            374: (4184469, 126, 0),  # Wrecked Rats
            377: (4118457, 48, 65),  # Orobon Part Two: The Spawning
            398: (4154839, 66, 0),  # Bad Camp
            427: (4325027, 182, 183),  # Diamond in the Rough
            432: (4141186, 54, 0),  # From Point A
            434: (4098892, 38, 0),  # Run Like a Flame
            469: (4265911, 129, 0),  # The Grey
            482: (4279914, 130, 0),  # Riddle Me This
            491: (4317644, 153, 0),  # Wish Upon a Star
            501: (4304051, 144, 0),  # Svara's Flight
            512: (4308431, 132, 0),  # Toll Collector
            522: (4308154, 145, 0),  # One Giant Leap
            529: (4300266, 128, 0),  # The Prodigal Son
            545: (4314260, 168, 169),  # Call Me, Mayhaps
            565: (4322472, 194, 195),  # Long Way Home
            587: (4323914, 174, 0),  # Schism
            595: (4324025, 181, 0),  # Overlooking the Obvious
            600: (4321539, 160, 0),  # The Lindwurm Has Turned
            642: (4322756, 167, 0),  # The Ceruleum Road
            643: (4317815, 175, 176),  # Dark Devices - The Plea
            644: (4317831, 178, 0),  # Dark Devices - The Bait
            913: (4323554, 264, 0),  # The Sarong Song
            915: (4323554, 265, 0),  # Sparking Up the Wrong Beach
        }
        seen = {}
        for fid, (path, data) in self.by_id.items():
            fate = data["fate"]
            if fate["start"] != "interaction" or data["completion"]["type"] == "deliverItems":
                self.assertNotIn("introDialogue", fate)
                self.assertNotIn("activeDialogue", fate)
                continue
            layout = fate["startLayout"]
            seen[fid] = (layout, fate["introDialogue"], fate.get("activeDialogue", 0))
            starters = [a for a in data["actors"] if a.get("layoutId") == layout]
            self.assertEqual(len(starters), 1, fid)
            npc = starters[0]
            self.assertTrue(npc.get("friendly"), fid)
            self.assertEqual(npc["binding"]["activation"], "initial", fid)
            self.assertIn(str(layout), self.spawns[path.parent.name], fid)
            self.assertGreater(npc["hp"], 0, fid)
        self.assertEqual(prompts, seen)

    def test_world_boss_time_limits(self):
        for fid in [*range(196, 208), 505, 506]:
            self.assertEqual(self.by_id[fid][1]["fate"]["duration"], 1800, fid)

    def test_auto_attacks_match_combatants(self):
        for fid, (path, fate) in self.by_id.items():
            combatants = set(self.hostile_identities(path, fate)) | set(self.friendly_combat_ally_identities(path, fate))
            seen = set()
            for row in fate.get("combatProfiles", []):
                key = (row["nameId"], row["baseId"])
                self.assertIn(key, combatants, f"FATE {fid} profile {key} has no combatant")
                self.assertNotIn(key, seen)
                seen.add(key)
                self.assertGreater(row["intervalMs"], 0)
                self.assertGreater(row["range"], 0)
                self.assertGreater(row["autoAttackId"], 0)
                self.assertNotIn(row["autoAttackId"], self.action_ids_for(fate, key))

    def test_boss_finishers(self):
        for fid in [*range(196, 208), 506]:
            action, hp = (776, 1) if fid == 506 else (780, 5)
            rules = self.by_id[fid][1]["ambientActions"]
            finisher, = [r for r in rules if action in rule_actions(r)]
            self.assertTrue(finisher["once"])
            self.assertEqual(finisher["hpMax"], hp)
            self.assertEqual(finisher["initialDelayMs"], 0)
            self.assertTrue(finisher["targetSelf"])
        for rule in self.by_id[505][1]["ambientActions"]:
            self.assertNotIn(776, rule_actions(rule))

    def test_behemoth_stages_and_helpers(self):
        for fid, count in ((505, 1), (506, 5)):
            fate = self.by_id[fid][1]
            boss, = fate["actors"]
            self.assertIn("StayAlive", boss["flags"])
            self.assertEqual(boss["hp"], 63000)
            self.assertEqual(boss.get("initialHp", boss["hp"]), 63000 if fid == 505 else 31500)
            self.assertEqual([a["name"] for a in boss["subactors"]],
                             [f"Charybdis{i}" for i in range(count)])
            self.assertIn(772, self.action_ids_for(fate, (655, 733)))

    def test_inert_objectives(self):
        for fid in (159, 498, 587, 633):
            for actor in self.by_id[fid][1]["actors"]:
                self.assertTrue({"Immobile", "AutoAttackDisabled"}.issubset(actor["flags"]))

    def test_gungnir_all_sites(self):
        for fid in range(196, 208):
            fate = self.by_id[fid][1]
            rule, = [r for r in fate["ambientActions"] if r.get("actionId") == 778]
            self.assertEqual((rule["nameId"], rule["baseId"]), (887, 882))
            self.assertTrue(rule["targetSelf"])
            self.assertEqual(rule["hpMin"], 6)
            self.assertNotIn("fallbackPotency", rule)

    def test_training_day_both_sides(self):
        rules = self.by_id[136][1]["ambientActions"]
        self.assertEqual({r["nameId"] for r in rules if 75 in rule_actions(r)}, {517, 518})

    def test_behemoth_uses_thunderbolt(self):
        fate_path, fate = self.by_id[506]
        behemoths = self.keys_for_actor_name(fate_path, fate, "Behemoth")
        self.assertTrue(behemoths, "FATE 506 has no hostile Behemoth")
        actions = {
            action_id for key in behemoths for action_id in self.action_ids_for(fate, key)
        }
        self.assertIn(770, actions, "Behemoth needs Thunderbolt (770)")

    def test_steel_reign_odin_actions(self):
        for fid in range(196, 208):
            self.assertIn(fid, self.by_id, f"Missing Steel Reign FATE {fid}")
            fate_path, fate = self.by_id[fid]
            pairs = self.keys_for_actor_name(fate_path, fate, "Odin")
            self.assertTrue(pairs, f"FATE {fid} has no hostile Odin")
            for key in pairs:
                self.assertTrue(
                    self.action_ids_for(fate, key),
                    f"FATE {fid} has no hostile ambientActions for Odin {key}",
                )

    def test_peeping_ja_friendly_sergeant(self):
        fate_path, fate = self.by_id[331]
        sergeants = [
            actor for actor in fate["actors"]
            if actor.get("layoutId") == 4321584
        ]
        self.assertEqual(len(sergeants), 1, "FATE 331 StormSergeant actor")
        sergeant = sergeants[0]
        self.assertEqual(sergeant.get("name"), "StormSergeant")
        self.assertIs(sergeant.get("friendly"), True)
        self.assertIs(sergeant.get("combatAlly"), True)
        self.assertEqual(sergeant["hp"], 5275)
        self.assertEqual([x["autoAttackId"] for x in fate["combatProfiles"]
                          if (x["nameId"], x["baseId"]) == (1331, 1154)], [870])
        base = self.spawns[fate_path.parent.name].get("4321584")
        self.assertIsNotNone(base, "FATE 331 layout 4321584 is not present in zone spawns")
        self.assertEqual((base["nameId"], base["baseId"]), (1331, 1154))
        overpower_rules = [
            rule for rule in fate.get("ambientActions", [])
            if (rule.get("nameId"), rule.get("baseId")) == (1331, 1154)
            and 720 in rule_actions(rule)
        ]
        self.assertTrue(overpower_rules, "FATE 331 StormSergeant missing Overpower 720")
        spawns = [
            timepoint
            for phase in fate["director"]["phases"]
            for schedule in phase.get("schedules", [])
            for timepoint in schedule.get("timepoints", [])
            if timepoint.get("type") == "bNpcSpawn"
            and timepoint.get("data", {}).get("spawnActor") == "ScarfaceBugaalJa"
        ]
        self.assertEqual(len(spawns), 1, "FATE 331 ScarfaceBugaalJa spawn")
        self.assertEqual(spawns[0]["data"].get("engageActor"), "StormSergeant")

    def test_fate_336_and_499_scoped_skills(self):
        fate_336 = self.by_id[336][1]
        for base_id in range(2950, 2955):
            actions = [
                action_id
                for rule in fate_336.get("ambientActions", [])
                if rule.get("baseId") == base_id
                for action_id in rule_actions(rule)
            ]
            self.assertIn(2628, actions,
                          f"FATE 336 baseId {base_id} missing Mystery Waltz 2628")
        fate_499 = self.by_id[499][1]
        self.assertIn(
            423,
            [
                action_id
                for rule in fate_499.get("ambientActions", [])
                if rule.get("baseId") == 1789
                for action_id in rule_actions(rule)
            ],
            "FATE 499 baseId 1789 missing Coming Storm 423",
        )


if __name__ == "__main__":
    unittest.main()
