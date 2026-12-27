"""Compare 3.3 XML packet evidence with the offline test runner's quest coverage."""
import argparse
from collections import Counter, defaultdict
import csv
from pathlib import Path
import struct

from auditArrCaptures import streams


def word(body, offset):
    return struct.unpack_from("<I", body, offset)[0]


def self_control(body, category):
    return len(body) >= 12 and struct.unpack_from("<H", body)[0] == category


def audit(packets, counts, quests, sequences):
    gauge = None
    clears = []
    currencies = []
    music = defaultdict(list)
    for i, (direction, opcode, body) in enumerate(packets):
        if direction == "C" and opcode == 0x191 and len(body) >= 32:
            command = word(body, 0)
            if command == 0x132:
                counts["name requests"] += 1
                # Compare the 64-bit target locally. Never emit identifiers or names.
                reply = next((b for d, op, b in packets[i + 1:i + 4]
                              if d == "S" and op == 0x1A7 and len(b) == 40 and b[:8] == body[24:32]), None)
                if reply is not None:
                    counts["name replies matching target within 3 packets"] += 1
                    counts["populated name replies" if reply[8] else "empty name replies"] += 1
            elif command == 0x6A4:
                counts["buddy commands"] += 1
                if any(d == "S" and op == 0x143 and self_control(b, 0x108) and word(b, 8) == word(body, 4)
                       for d, op, b in packets[i + 1:i + 6]):
                    counts["buddy echoes within 5 packets"] += 1
            elif command == 0x1BE:
                counts["command 0x1BE"] += 1
                if any(d == "S" and op == 0x1A3 and len(b) == 16 for d, op, b in packets[i + 1:i + 5]):
                    counts["condition packets within 4 packets of 0x1BE"] += 1

        if direction == "S" and opcode == 0x142 and len(body) >= 12:
            category = struct.unpack_from("<H", body)[0]
            if category in (0x47, 0x48) and word(body, 4) in (200, 203, 4238):
                counts[f"LB action controls {category:#x}"] += 1
            if category == 0x1F7:
                if word(body, 8) == 0xE0000000:
                    counts["empty enemy letters"] += 1
                    clears.append(word(body, 4))
                    continue
                counts["assigned enemy letters"] += 1
        if clears:
            if direction == "S" and opcode == 0x1A1 and clears == list(range(len(clears))):
                counts["ascending letter resets before BaseParam"] += 1
                counts["empty letters in those resets"] += len(clears)
            clears.clear()

        if direction == "S" and opcode == 0x143 and self_control(body, 0x17A):
            currencies.append((word(body, 4), word(body, 8)))
            counts["currency mappings"] += 1
            if currencies == list(enumerate((10308, 10309, 10310, 10311, 10307))):
                counts["complete currency sequences"] += 1
                if i >= 5:
                    before = packets[i - 5]
                    tail = packets[i + 1:i + 3]
                    if (before[:2] == ("S", 0x143) and self_control(before[2], 0x320)
                            and len(tail) == 2 and all(
                                d == "S" and op == 0x143 and self_control(b, 0x17B)
                                and word(b, 4) == slot and not any(b[8:28])
                                for slot, (d, op, b) in enumerate(tail))):
                        counts["gearsets then currency mappings and both trailing controls"] += 1
            continue
        currencies.clear()

        if direction != "S":
            continue
        if opcode == 0x190 and len(body) >= 0x280 and body[50] == 2:
            layout, name, base = struct.unpack_from("<III", body)
            # Compare claim type with the independent battle display flags.
            # Do not log player or party identifiers from the capture.
            if body[51] == 5 and word(body, 0x10) >> 16 == 1:
                claim, flags = body[0x7F], word(body, 0x90)
                counts[f"field quest Create claim {claim}, flags {flags:#x}"] += 1
            if body[51] == 3 and base == 952 and name == 780:
                counts["battle chocobo spawns"] += 1
            if layout in (5777779, 5777981, 5778002) or (body[51] == 1 and base in (4276, 4277)):
                model = struct.unpack_from("<H", body, 98)[0]
                slot = f" part {body[0x27F]}" if body[51] == 1 else ""
                counts[f"Create layout {layout} name {name} base {base} model {model} HP {word(body, 116)}{slot}"] += 1
        elif opcode == 0x1E1 and len(body) >= 7:
            quest = 0x10000 + struct.unpack_from("<H", body, 4)[0]
            sequences[quest].add(body[6])
        elif opcode == 0x1E3 and len(body) >= 4 and body[2:4] == b"\x01\x01":
            quests["completed"][0x10000 + struct.unpack_from("<H", body)[0]] += 1
        elif opcode == 0x1CC and len(body) >= 12 and word(body, 8) >> 16 == 1:
            quests["started"][word(body, 8)] += 1
        elif opcode == 0x143 and len(body) >= 12:
            category, first, second = struct.unpack_from("<H2xII", body)
            if category == 0x0C:
                counts[f"EXP chain {first}, timer {second}"] += 1
                if i + 2 < len(packets) and all(
                        d == "S" and op == 0x143 and self_control(b, expected)
                        for (d, op, b), expected in zip(packets[i + 1:i + 3], (7, 0x2B))):
                    counts["chain then gain and UI EXP"] += 1
            elif category == 0xFB and len(body) >= 20:
                counts[f"buddy EXP bonus {word(body, 12)}%"] += 1
                if i >= 2 and i + 1 < len(packets):
                    gain = packets[i - 2]
                    if (gain[:2] == ("S", 0x143) and self_control(gain[2], 7) and len(gain[2]) >= 20
                            and word(gain[2], 16) == word(body, 16)
                            and packets[i - 1][:2] == ("S", 0x143) and self_control(packets[i - 1][2], 0x2B)
                            and packets[i + 1][:2] == ("S", 0x143) and self_control(packets[i + 1][2], 0xFD)):
                        counts["same enemy player EXP then buddy EXP and progress"] += 1
            elif category == 0x1F9:
                counts["LB gauge updates"] += 1
                if gauge is None:
                    counts["streams with LB gauge"] += 1
                elif first == gauge[0] and second - gauge[1] in (75, 180):
                    counts[f"same-cap LB +{second - gauge[1]}"] += 1
                gauge = first, second
            elif category == 0x6D and first >> 16 == 0x8003 and len(body) >= 16:
                counts[f"duty control {second:#x}"] += 1
                if second == 0x80000001:
                    music[first & 0xFFFF].append(word(body, 12))
                elif second == 0x80000004:
                    counts[f"duty timer {word(body, 12)}s"] += 1
                elif second == 0x40000007 and len(body) >= 20:
                    counts[f"duty availability {word(body, 12)}={word(body, 16)}"] += 1
                elif second == 0x40000003:
                    # Ignore unrelated notifications such as a first-clear flag.
                    following = []
                    for d, op, b in packets[i + 1:i + 8]:
                        if d != "S":
                            continue
                        if op == 0x306 and len(b) == 56:
                            following.append("commendations")
                        elif op == 0x143 and len(b) >= 20 and self_control(b, 0x6D) and word(b, 4) == first:
                            if word(b, 8) == 0x80000004:
                                following.append(word(b, 12))
                                break
                            if word(b, 8) == 0x40000007:
                                following.append((word(b, 12), word(b, 16)))
                    if following == [(0, 0), (1, 0), "commendations", 599]:
                        counts["clear with availability reset, commendations and timer"] += 1
    for duty, tracks in music.items():
        counts[f"duty {duty} BGM sequence {tracks}"] += 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, help="directory of 3.3 XML exports")
    parser.add_argument("coverage", type=Path, help="log/quest-coverage.tsv from the build under review")
    args = parser.parse_args()
    with args.coverage.open(encoding="utf-8-sig", newline="") as src:
        coverage = {int(row["quest"]): row for row in csv.DictReader(src, delimiter="\t")}
    counts = Counter()
    quests = {"started": Counter(), "completed": Counter()}
    sequences = defaultdict(set)
    for _, packets in streams(args.folder):
        counts["streams"] += 1
        counts["IPC messages"] += len(packets)
        audit(packets, counts, quests, sequences)
    if not counts["streams"]:
        parser.error("no IPC streams in the supplied directory")
    for label, total in sorted(counts.items()):
        print(label, total)
    print("distinct completion flags", len(quests["completed"]))
    for quest in sorted(quests["started"].keys() | quests["completed"].keys()):
        row = coverage.get(quest)
        if row is None:
            print("absent from coverage", quest)
        elif row["loaded"] == "0":
            print("unloaded", quest, row["name"], "starts", quests["started"][quest],
                  "completion flags", quests["completed"][quest], "sequence values", sorted(sequences[quest]),
                  "missing prior scripts", row["missing_prerequisite_scripts"].strip() or "-")


if __name__ == "__main__":
    main()
