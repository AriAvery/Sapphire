"""Verify the 3.3-era movie and enemy skill evidence offline, without exporting packets."""
import argparse
from collections import Counter
from pathlib import Path
import re
import struct
import xml.etree.ElementTree as ET

from auditArrCaptures import streams
from generateCameraScenes import crc, files


def check_scenes(folder):
    observed = Counter()
    starts = Counter()
    range_starts = Counter()
    locks = Counter()
    prompts = Counter()
    table = Path(__file__).resolve().parents[2] / 'src/world/Event/RangeMessageScenes.inc'
    messages = {(int(h, 16), int(s)) for h, s in re.findall(r'0x(\w+), (\d+)', table.read_text())}
    count = 0
    for _, packets in streams(folder):
        count += 1
        active = {}
        pending_range = False
        conditions = ()
        for direction, opcode, body in packets:
            if direction != 'S':
                continue
            if opcode == 0x1CC:
                handler, event, flags = struct.unpack_from('<IBB', body, 8)
                active[handler] = event
                starts[handler >> 16, event, flags] += 1
                pending_range = handler >> 16 == 1 and event == 10
            elif opcode == 0x1CD:
                pending_range = False
                active.pop(struct.unpack_from('<I', body)[0], None)
            elif opcode == 0x1A3:
                conditions = tuple(i for i in (22, 23, 24, 25, 27, 42, 56) if body[i // 8] & (1 << (i % 8)))
                if pending_range:
                    range_starts[conditions] += 1
                    pending_range = False
            if not 0x1C2 <= opcode <= 0x1CA:
                continue
            handler, scene, mask, n = struct.unpack_from('<IH2xQB', body, 8)
            params = struct.unpack_from(f'<{n}I', body, 28)
            observed[handler, scene, mask, params] += 1
            group = handler >> 16
            if group in (1, 2, 4, 5, 9, 11, 15, 18, 19, 22, 24, 28, 29):
                assert mask & 0x2000, (handler, scene, mask)
            if group == 0x8006 and scene in (60000, 60001):
                assert mask == 0x40000 and params == ()
                prompts[scene] += 1
            if handler not in active:
                continue
            if group == 0x8003 or handler == 0x130002:
                base = 25 if group == 0x8003 else 24
                assert conditions == ((base, 27) if mask & 0x400 else (base,)), (handler, scene, conditions)
            if group == 1 and active[handler] == 10:
                expected = (56,) if (handler, scene) in messages else (24,)
                assert conditions == expected, (handler, scene, conditions)
                locks[expected] += 1

    assert prompts == {60000: 13, 60001: 10}, prompts
    assert starts[1, 10, 0] == 25 and not starts[1, 10, 1]
    assert range_starts == {(56,): 24, (24,): 1}, range_starts
    assert locks == {(56,): 17, (24,): 1}, locks
    print('Verified dialogue HUD, opening and director conditions, range messages and battle prompts')
    for duty, intro, music, ending in [(2, 26, 38, 27), (4, 175, 38, 176), (37, 916, 309, 917)]:
        handler = 0x80030000 | duty
        assert observed[handler, 3, 0x08502403, (intro, 1, music, 1)]
        assert observed[handler, 3, 0x08502403, (ending, 1, 18, 0)]
    for duty, music in [(2, 0), (3, 0), (4, 0), (37, 301), (20001, 120), (10006, 40)]:
        mask = 0x08502401 if duty == 10006 else 0x0853A401
        assert observed[0x80030000 | duty, 1, mask, (music, 0, 14400, 0, 0, 0, 128)]
    assert observed[0x80030004, 2, 0x2001, (0, 0, 14400, 0, 0, 0, 128, 5366)]
    assert observed[0x130002, 0, 0x4BAC05, (0,)]
    assert observed[0x130002, 40, 0x2001, (1,)]
    assert observed[0x130002, 30, 0x2001, (2,)]
    for handler, scene, mask in [
        (65575, 2, 0x2000), (65575, 4, 0x402C02), (65575, 5, 0x2000),
        (0x130002, 0, 0x4BAC05), (0x130002, 40, 0x2001), (0xB0094, 3, 0xF8482EF1)
    ]:
        assert {f for h, s, f, _ in observed if (h, s) == (handler, scene)} == {mask}
    print(count, 'distinct streams, verified six movies, entry, rejoin and special scene masks')


def check_galvanth(path):
    boss = None
    results = Counter()
    for _, entry in ET.iterparse(path):
        if entry.tag != 'PacketEntry':
            continue
        data = bytes.fromhex(entry.findtext('Data') or '')
        direction = entry.findtext('Direction')
        entry.clear()
        if direction != 'S' or len(data) < 48 or data[12:14] != bytes((3, 0)):
            continue
        source, opcode = struct.unpack_from('<I10xH', data, 4)
        if opcode == 0x190 and struct.unpack_from('<I', data, 32)[0] == 1332316:
            boss = source
        if source == boss and opcode in (0x146, 0x147):
            key, repeated = struct.unpack_from('<H2xI', data, 40)
            assert key == repeated
            results[key] += 1
    assert results == {971: 33, 987: 1, 988: 5}, results
    print('Galvanth result counts', dict(results))


def check_client(root):
    names = ['action_0_en', 'actiontimeline_0', 'bnpcbase_0', 'modelchara_0']
    wanted = {(crc('exd'), crc(name + '.exd')): name for name in names}
    rows = {}
    for directory, name, data in files(root, 10, wanted):
        size = struct.unpack_from('>I', data, 8)[0]
        rows[wanted[directory, name]] = {
            key: data[offset+6:offset+6+struct.unpack_from('>I', data, offset)[0]]
            for key, offset in struct.iter_unpack('>II', data[32:32+size])
        }
    actions = rows['action_0_en']
    for key, name, cast, recast in [(855, b'Void Fire II', 30, 150), (702, b'Deadly Thrust', 20, 200),
                                    (707, b'Void Fire', 0, 0), (987, b'Mind Blast', 50, 600)]:
        assert name + bytes(1) in actions[key]
        assert struct.unpack_from('>HH', actions[key], 24) == (cast, recast)

    def motion(key):
        index = struct.unpack_from('>H', actions[key], 30)[0]
        return rows['actiontimeline_0'][index][16:].split(bytes(1))[0]

    def model(base):
        index = struct.unpack_from('>H', rows['bnpcbase_0'][base], 10)[0]
        return struct.unpack_from('>H', rows['modelchara_0'][index])[0]

    assert model(259) == 1 and model(266) == 0
    assert motion(702) == b'mon_sp/m0001/mon_sp008'
    assert motion(707) == b'mon_sp/gimmick/f1d2_boss_lamphatudou'
    print('Client actions, recasts, Graffias model and Haukke lamp animation verified')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('captures', type=Path)
    parser.add_argument('sqpack', type=Path)
    args = parser.parse_args()
    check_client(args.sqpack)
    check_galvanth(args.captures / 'df_sastasha_ttd_register_ttd_entry_cap.xml')
    check_scenes(args.captures)
