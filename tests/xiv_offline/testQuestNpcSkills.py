"""Check the NPC effects and their links without a server or private log data."""
import json
import unittest
from pathlib import Path


DATA = Path(__file__).resolve().parents[2] / "data"


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


class QuestNpcSkillsTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        catalogue = read(DATA / "enemySkills.json")
        cls.quest = catalogue["questEffects"]
        cls.field = catalogue["effects"]
        cls.battles = {
            path.stem: read(path).get("ambientActions", [])
            for path in (DATA / "encounterTimelines" / "questbattles").glob("*.json")
        }

    def test_followups_have_same_caster_and_no_cycle(self):
        for battle, rules in self.battles.items():
            for child in rules:
                if "afterAction" not in child:
                    continue
                with self.subTest(battle=battle, action=child["actionId"]):
                    caster = (child["nameId"], child["baseId"])
                    seen = set()
                    node = child
                    while "afterAction" in node:
                        self.assertTrue(node["npcSkill"])
                        self.assertNotIn(node["actionId"], seen)
                        seen.add(node["actionId"])
                        self.assertGreaterEqual(node["initialDelayMs"], 0)
                        parents = [r for r in rules if r.get("npcSkill")
                                   and (r["nameId"], r.get("baseId")) == caster
                                   and r.get("actionId") == node["afterAction"]]
                        self.assertEqual(len(parents), 1)
                        node = parents[0]

    def test_pulse_and_focus_are_separate_branches(self):
        rules = self.battles["FiveEasyPieces"]
        links = {r["actionId"]: (r["afterAction"], r["initialDelayMs"])
                 for r in rules if r.get("baseId") == 1600 and "afterAction" in r}
        self.assertEqual(links, {1093: (1094, 6000), 1095: (1094, 4100), 1443: (1095, 650)})

    def test_wave_assistance_requires_a_self_cast(self):
        for rules in self.battles.values():
            for rule in rules:
                if "assistBases" in rule:
                    self.assertTrue(rule["npcSkill"] and rule["targetSelf"])
                    self.assertNotIn("support", rule)
                    self.assertNotIn("afterAction", rule)
                    self.assertTrue(rule["assistBases"])
                    self.assertNotIn(rule["baseId"], rule["assistBases"])

    def test_effects_replace_fallback_damage(self):
        for catalogue, statuses in [(self.quest, {496: 28, 868: 227, 1002: 172, 3991: 667}),
                                    (self.field, {2625: 18, 2627: 19})]:
            for action, status in statuses.items():
                entry = catalogue[str(action)]
                self.assertEqual(entry["potency"], 0)
                self.assertEqual(entry["statuses"][0]["id"], status)
                self.assertFalse(entry["statuses"][0].get("caster"))
        for rules in self.battles.values():
            for rule in rules:
                if rule.get("npcSkill") and str(rule.get("actionId")) in self.quest:
                    self.assertFalse(rule.get("fallbackPotency"), rule)

    def test_damage_scales(self):
        for action, potency in {580: 220, 865: 340, 974: 335, 1099: 140, 1135: 315,
                                2175: 175, 3157: 330, 4365: 320, 4812: 105}.items():
            self.assertEqual(self.quest[str(action)]["potency"], potency)
        self.assertEqual(self.field["2622"]["potency"], 100)


if __name__ == "__main__":
    unittest.main()
