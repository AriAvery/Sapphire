"""Regression fixtures for the 3.3 skill importer. Run with python -B."""
import csv
import io
import re
import struct
import unittest

import mapEnemySkills as mapper


class EnemySkillTests(unittest.TestCase):
    def test_impact_delays_match_capture_medians(self):
        root = mapper.DATA.parent
        header = (root / "src/world/Action/NpcTiming.h").read_text()
        delays = {int(i): int(ms) for i, ms in re.findall(r"case (\d+): return (\d+);", header)}
        with (root / "docs/capture-audit/npc-timing.csv").open(newline="") as stream:
            rows = {int(r["action_id"]): r for r in csv.DictReader(stream)
                    if r["interval"] == "result_to_first_integrity"}
        for action, row in rows.items():
            if int(row["pairs"]) >= 30:
                self.assertIn(action, delays)
        # Impact frames in the 30 fps client timelines for uncaptured attacks.
        frames = {650: 22, 652: 64, 901: 17, 902: 40, 903: 30, 1017: 30, 1018: 22,
                  1020: 5, 1021: 22, 1022: 30, 1023: 32, 1024: 5, 1025: 19, 1026: 20,
                  1027: 46, 1028: 36, 1030: 22,
                  # Cape Westwind. 1143 launches the non-damaging missile effect.
                  1137: 20, 1138: 20, 1139: 20, 1140: 26, 1141: 31, 1142: 40, 1144: 14,
                  # Garuda normal 3.3 actions.
                  656: 40, 657: 23, 658: 33, 659: 32, 660: 8,
                  661: 24, 662: 37, 663: 5, 664: 5, 665: 15, 667: 8}
        for action, frame in frames.items():
            self.assertEqual(delays[action], round(frame * 1000 / 30), action)
        for action, delay in delays.items():
            if action in frames and action not in rows:
                continue
            row = rows[action]
            self.assertEqual(delay, int(float(row["median_ms"]) + 0.5), action)
            if int(row["pairs"]) < 30:
                spread = int(row["p90_ms"]) - int(row["p10_ms"])
                if int(row["pairs"]) >= 10:
                    self.assertLessEqual(spread, 250)
                else:
                    self.assertGreaterEqual(int(row["pairs"]), 6)
                    self.assertLessEqual(spread, 100)

    def test_dungeon_behaviors(self):
        _, _, groups, _ = mapper.inventory()
        catalogue = mapper.read(mapper.DATA / "enemySkills.json")
        actions = {int(i): a["name"] for path in (mapper.DATA / "actions").glob("*.json")
                   for i, a in mapper.read(path).items()}
        ambient = mapper.ambient()
        enabled, _ = mapper.validate(catalogue, groups, ambient, actions)
        special = mapper.dungeon_behaviors(catalogue, groups, enabled, ambient, actions)
        # The shalloweye's low-HP action moves it out of the auto-only category.
        reef = mapper.read(mapper.DATA / "encounterTimelines/dungeons/sastasha/Reef.json")
        self.assertEqual(ambient[157, 344], {865})
        self.assertEqual([p["autoAttackId"] for p in reef["combatProfiles"]
                          if p["nameId"] == 344 and p.get("baseId") == 982], [872])
        self.assertEqual(special[217, 2206, 1885], ("static cannon", 0))
        self.assertEqual(special[161, 629, 1395], ("auto-attack", 870))
        self.assertEqual(special[161, 984, 1399], ("auto-attack", 872))
        self.assertEqual(enabled[161, 631, 1396], {401, 402})
        self.assertEqual(enabled[161, 1342, 1421], {399, 400})
        self.assertEqual(enabled[161, 986, 1402], {913, 914})
        self.assertEqual(enabled[161, 987, 1401], {601})
        self.assertEqual(ambient[161, 117], {968})
        self.assertEqual(special[172, 1535, 1473], ("auto-attack", 872))
        self.assertEqual(special[172, 1540, 1475], ("auto-attack", 871))
        self.assertEqual(enabled[172, 1538, 1472], {604, 606})
        self.assertEqual(len(groups[172, 1538, 1472]), 3)
        self.assertEqual(enabled[172, 1541, 1476], {977})
        self.assertEqual(enabled[172, 1543, 1478], {347, 1006, 976, 1057})
        self.assertEqual(enabled[172, 1544, 1479], {701})
        self.assertEqual(enabled[168, 114, 1465], {967})
        self.assertEqual(enabled[168, 1672, 1462], {920})
        self.assertEqual(enabled[168, 1674, 1464], {504, 507})
        self.assertEqual(enabled[168, 1675, 1466], {737, 738})
        self.assertEqual(len(groups[168, 114, 1465]), 9)
        self.assertEqual(enabled[171, 2152, 1550], {970})
        self.assertEqual(enabled[171, 1654, 1551], {970, 585})
        self.assertEqual(enabled[171, 1652, 1554], {517})
        self.assertEqual(enabled[171, 1653, 1556], {347, 1130})
        self.assertEqual(special[171, 2154, 1547], ("hazard", 1167))
        self.assertEqual(len(groups[171, 2154, 1547]), 13)
        self.assertEqual(special[166, 432, 1364], ("auto-attack", 872))
        self.assertEqual(special[166, 435, 1367], ("auto-attack", 872))
        self.assertEqual(enabled[166, 633, 276], {488, 705})
        self.assertEqual(enabled[166, 433, 1365], {977})
        for name, base in ((1289, 1043), (1291, 1046), (1295, 1049)):
            self.assertEqual(special[158, name, base], ("auto-attack", 870))
        self.assertEqual(enabled[158, 1294, 1048], {981, 982})
        self.assertEqual(enabled[158, 1296, 1050], {507})
        self.assertEqual(ambient[163, 1573], {928})
        self.assertEqual(enabled[163, 1577, 1765], {939})
        self.assertEqual(enabled[163, 1575, 1763], {919})
        self.assertEqual(special[169, 437, 261], ("hazard", 730))
        self.assertEqual(special[169, 153, 1354], ("auto-attack", 872))
        self.assertEqual(enabled[169, 438, 1357], {977})
        self.assertEqual(ambient[169, 154], {344, 346})
        self.assertEqual(ambient[169, 155], {344, 345})
        self.assertEqual(ambient[169, 158], {970})
        maws = mapper.read(mapper.DATA / "encounterTimelines/dungeons/totorak/Maws.json")
        self.assertEqual([(a.get("baseId"), a["actionId"]) for a in maws["ambientActions"]
                          if a["nameId"] == 441], [(1355, 364)])
        self.assertEqual(special[170, 1806, 1628], ("hazard", 953))
        self.assertEqual(special[170, 1596, 1619], ("auto-attack", 872))
        self.assertEqual(enabled[170, 1591, 1616], {523})
        self.assertEqual(enabled[170, 1593, 1617], {497})
        self.assertEqual(enabled[170, 1799, 1618], {337})
        for base, action in [(1493, 720), (1494, 475), (1495, 722)]:
            self.assertEqual(enabled[167, 1681, base], {action})
        gaps = [k for k in groups if k[0] in mapper.DUTIES and k[:2] not in ambient
                and k not in special and k not in enabled]
        self.assertEqual(gaps, [])
        catalogue["hazards"].append(catalogue["hazards"][0])
        with self.assertRaises(ValueError):
            mapper.dungeon_behaviors(catalogue, groups, enabled, ambient, actions)

    def test_castrum_patrols(self):
        _, _, groups, _ = mapper.inventory()
        catalogue = mapper.read(mapper.DATA / "enemySkills.json")
        # Territory 217 direct actions by BNpcBase, excluding DOT ticks and allied scripts.
        expected = {
            1865: (870, {717, 10}),
            1866: (870, {720}),
            1867: (871, {722}),
            1869: (0, {968, 1441, 1440}),
            1870: (873, {100, 113}),
            1871: (0, {969, 120}),
            1878: (870, {510, 511}),
            1879: (870, {1433, 1434}),
            2248: (0, {1431, 1432}),
            2249: (870, {1425, 1426, 1427}),
            2250: (870, {607, 608, 609}),
        }
        seen = set()
        for row in catalogue["profiles"]:
            if row["territory"] != 217:
                continue
            base = row["baseId"]
            if base not in expected:
                continue
            self.assertTrue(groups[217, row["nameId"], base])
            self.assertEqual((row["minLevel"], row["maxLevel"]), (50, 50))
            self.assertEqual((row["autoAttackId"], {s["actionId"] for s in row["skills"]}), expected[base])
            seen.add(base)
        self.assertEqual(seen, set(expected))
        self.assertEqual({lid for lid, _ in groups[217, 269, 1879]},
                         {4249441, 4249467, 4249469, 4296218})
        self.assertEqual(len(groups[217, 2120, 1867]), 4)
        self.assertEqual(len(groups[217, 2206, 1885]), 8)
        perimeter = mapper.read(mapper.DATA / "encounterTimelines/dungeons/castrumMeridianum/Searchlights.json")
        centurion = {a["actionId"] for a in perimeter["actions"] if a.get("baseId") == 1881}
        self.assertEqual(centurion, {10, 17, 20, 403, 404, 717, 718})
        self.assertTrue(all(str(a) in catalogue["effects"] for a in centurion))
        self.assertEqual(catalogue["effects"]["607"]["statuses"][0]["id"], 151)
        self.assertEqual(catalogue["effects"]["608"]["statuses"][0]["id"], 2)

    def test_stone_vigil_packs_follow_layout(self):
        layout = mapper.read(mapper.DATA / "bnpcs/r1d1/r1d1.json")
        regular = {int(lid): npc for group, section in layout.items() if group.startswith("LVD_BNPC_")
                   for lid, npc in section["bnpcs"].items() if not npc["popInfo"]["nonpop"]}
        route = mapper.DATA / "encounterTimelines/dungeons/stoneVigil"
        seen = set()
        for pack, count in (("Gatehouse", 20), ("Barracks", 18), ("Strongroom", 12)):
            actors = mapper.read(route / (pack + ".json"))["actors"]
            self.assertEqual(len(actors), count, pack)
            for actor in actors:
                lid = actor["layoutId"]
                self.assertNotIn(lid, seen, pack)
                seen.add(lid)
                path = regular[lid]["Behaviour"]["serverPathId"]
                self.assertEqual("NoRoam" in actor["flags"], not path, lid)
        self.assertEqual(seen, set(regular))

    def test_field_coverage(self):
        _, _, groups, _ = mapper.inventory()
        catalogue = mapper.read(mapper.DATA / "enemySkills.json")
        actions = {int(i): a["name"] for path in (mapper.DATA / "actions").glob("*.json")
                   for i, a in mapper.read(path).items()}
        enabled, _ = mapper.validate(catalogue, groups, mapper.ambient(), actions)
        self.assertIn(718, enabled[138, 420, 348])
        self.assertEqual(enabled[138, 420, 349], {720, 474})
        self.assertEqual(enabled[152, 65, 763], {968, 313, 120})
        self.assertEqual(enabled[138, 2530, 2835], {2138})
        self.assertIn((134, 405, 118), enabled)
        self.assertFalse(enabled[134, 405, 118])
        fields = {k: v for k, v in groups.items() if k[0] not in mapper.DUTIES}
        self.assertEqual(sum(len(v) for k, v in fields.items() if mapper.field_exclusion(k)), 105)
        covered = {(r["territory"], lid) for r in catalogue["profiles"]
                   for lid, level in fields.get((r["territory"], r["nameId"], r["baseId"]), [])
                   if r["minLevel"] <= level <= r["maxLevel"] and r.get("layoutId", lid) == lid}
        gaps = [(k, lid) for k, entries in fields.items() if not mapper.field_exclusion(k)
                for lid, _ in entries if (k[0], lid) not in covered]
        self.assertEqual(gaps, [])

    def test_field_auto_only_requires_a_real_attack(self):
        profile = {"territory": 134, "nameId": 405, "baseId": 118, "minLevel": 5,
                   "maxLevel": 7, "combatRange": 3, "autoAttackId": 872, "skills": []}
        table = {"profiles": [profile]}
        groups = {(134, 405, 118): [(42, 5)]}
        mapper.validate(table, groups, {}, {872: "attack"})
        for attack in (0, 718, None):
            profile["autoAttackId"] = attack
            with self.assertRaises(ValueError):
                mapper.validate(table, groups, {}, {718: "Shield Bash"})

    def test_packet_lifetimes_and_timestamps(self):
        def packet(op, unix, fields, size=64, direction="S"):
            buf = bytearray(size)
            struct.pack_into("<I", buf, 4, 0x40000001)
            struct.pack_into("<H", buf, 18, op)
            for offset, value in fields:
                struct.pack_into("<I", buf, 32 + offset, value)
            return (f"<PacketEntry><Direction>{direction}</Direction><Message>{op:04X}</Message>"
                    f"<SystemMsTime>10</SystemMsTime><PacketUnixTime>{unix}</PacketUnixTime>"
                    f"<Data>{buf.hex()}</Data></PacketEntry>")

        zone = packet(0x19A, 100, [(0, 148 << 16)])
        mob = packet(0x190, 101, [(0, 42), (4, 56), (8, 59), (104, 5 << 16),
                                  (108, 500), (116, 500)], 680)
        start = packet(0x196, 102, [(0, 971), (12, 125)])
        again = packet(0x196, 105, [(0, 971), (12, 125)])
        hit = packet(0x147, 103, [(8, 971), (20, 314)])
        health = packet(0x140, 104, [(4, 200), (8, 500)])
        cancel = packet(0x142, 106, [(0, 15), (12, 971)])
        remove = packet(0x191, 107, [(4, 0x40000001)])
        client = packet(0x196, 108, [(0, 971)], direction="C")
        xml = ("<Capture>" + zone + mob + client + start + hit + health + again + cancel +
               remove + hit + mob + zone + hit + "</Capture>")
        events = list(mapper.packet_events(io.StringIO(xml), {(148, 42): (148, 56, 59)}))
        self.assertEqual([e[2] for e in events], ["start", "result", "start", "interrupt"])
        self.assertEqual(events[0][3][2], "102")
        self.assertEqual(events[2][3][2], "105")
        self.assertEqual(events[2][-1], (200, 500))
        self.assertEqual(list(mapper.packet_events(io.StringIO(xml), {(148, 42): (148, 56, 99)})), [])

    def test_act_aoe_and_despawn(self):
        class Log:
            def open(self, **kwargs):
                lines = ["01|start|94|Central Shroud", "03|spawn|4001|Sprite|00|05|0|0||56|59",
                         "20|cast|4001|Sprite|3CB|Water|125"]
                for index in ("0", "1"):
                    lines.append("|".join(["22", "hit", "4001", "Sprite", "3CB", "Water", "125"] +
                                          [""] * 34 + ["1234", index, "2"]))
                lines += ["04|remove|4001", "21|stale|4001|Sprite|3CB|Water|125"]
                return io.StringIO("\n".join(lines))
        events = list(mapper.act_events(Log(), {(148, 56, 59): []}))
        self.assertEqual([(e[1], e[2]) for e in events], [(971, "start"), (971, "result")])

    def test_collect_uses_local_ids_and_exact_duty(self):
        payload = {"results": [{"id": 9999, "name": "Loop", "sources": [
            {"text": "Painted Colibri - Brayflox's Longstop (Hard)"},
            {"text": "Painted Colibri - Brayflox's Longstop"}]}]}
        key = (158, 1289, 1043)
        args = (payload, {1289: "painted colibri"}, {158: ("s1d2", "Brayflox's Longstop")})
        self.assertEqual(list(mapper.collect_leads(*args, {key: []}, {"loop": [923]})), [(key, 923)])
        ambiguous = {key: [], (158, 1289, 99): []}
        self.assertEqual(list(mapper.collect_leads(*args, ambiguous, {"loop": [923]})), [])

    def test_ambient_conflicts_and_auto_attacks(self):
        profile = {"territory": 148, "nameId": 56, "baseId": 59, "minLevel": 5,
                   "maxLevel": 9, "skills": [{"actionId": 971, "range": 25, "initialDelayMs": 1500, "cooldownMs": 7000}]}
        table = {"effects": {"971": {"name": "Water"}}, "profiles": [profile]}
        groups = {(148, 56, 59): [(42, 5)]}
        with self.assertRaises(ValueError):
            mapper.validate(table, groups, {(148, 56): {971}}, {971: "Water"})
        with self.assertRaises(ValueError):
            mapper.validate(table, groups, {}, {971: "attack"})
        skill = profile["skills"][0]
        for minimum in (-1, 2.5, 25, 26):
            skill["minRange"] = minimum
            with self.assertRaises(ValueError):
                mapper.validate(table, groups, {}, {971: "Water"})
        skill["minRange"] = 5
        mapper.validate(table, groups, {}, {971: "Water"})
        table["profiles"].append(profile)
        with self.assertRaises(ValueError):
            mapper.validate(table, groups, {}, {971: "Water"})


if __name__ == "__main__":
    unittest.main()
