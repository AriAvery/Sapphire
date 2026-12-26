"""Index the 3.3 client scene functions that own a camera. No Lua is executed.

Run with the path to game/sqpack. The generated list contains only event IDs
and scene numbers. Use --check to verify the checked-in list against a client.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import re
import struct
import zlib


def crc(s):
    return ~zlib.crc32(s.lower().encode()) & 0xffffffff


# The 3.3 PC index points at standard, individually compressed data blocks.
def files(root, category, only=None):
    index = root / 'ffxiv' / f'{category:02x}0000.win32.index'
    b = index.read_bytes()
    start, size = struct.unpack_from('<II', b, 1032)
    datafiles = {}
    for name, directory, entry, _ in struct.iter_unpack('<4I', b[start:start+size]):
        if only and (directory, name) not in only:
            continue
        dat = (entry >> 1) & 7
        if dat not in datafiles:
            datafiles[dat] = index.with_suffix(f'.dat{dat}').read_bytes()
        data = datafiles[dat]
        pos = (entry & ~15) * 8
        header, kind, length, _, _, n = struct.unpack_from('<6I', data, pos)
        if kind != 2:
            continue
        raw = bytearray()
        for i in range(n):
            off = pos + header + struct.unpack_from('<I', data, pos+24+8*i)[0]
            hdr, _, comp, uncomp = struct.unpack_from('<4I', data, off)
            off += hdr
            if comp == 32000:
                raw += data[off:off+uncomp]
            else:
                raw += zlib.decompress(data[off:off+comp], -15)
        if len(raw) != length:
            raise ValueError('Invalid data block')
        yield directory, name, bytes(raw)


def battles(root):
    # The 3.3 QuestBattle sheet starts with Quest, SubNo, LimitTime, SyncLevel.
    key = (crc('exd'), crc('questbattle_0.exd'))
    _, _, data = next(files(root, 10, {key}))
    size = struct.unpack_from('>I', data, 8)[0]
    result = {}
    for battle, offset in struct.iter_unpack('>II', data[32:32+size]):
        quest, number = struct.unpack_from('>I4xB', data, offset + 6 + 800)
        if quest:
            result[quest, number] = 0x80060000 | battle
    # These use an Array handler in QuestBattle. Resolve QUESTBATTLE0 on
    # the originating quest instead (Trial by Wind and Tactical Planning).
    result[65627, 1] = 0x80060036
    result[65992, 1] = 0x80060032
    return result


class LuaChunk:
    """Read only the function tree, instructions and string constants of Lua 5.1."""

    def __init__(self, data):
        self.data = data
        self.pos = data.index(b'\x1bLua')
        if self.take(12) != b'\x1bLuaQ\x00\x01\x04\x04\x04\x08\x00':
            raise ValueError('Expected the 3.3 PC Lua format')

    def take(self, n):
        self.pos += n
        if self.pos > len(self.data):
            raise ValueError('Truncated Lua chunk')
        return self.data[self.pos-n:self.pos]

    def word(self):
        return struct.unpack('<I', self.take(4))[0]

    def string(self):
        return self.take(self.word())[:-1].decode('utf-8', 'replace')

    def constant(self):
        kind = self.take(1)[0]
        if kind == 4:
            return self.string()
        self.take({0: 0, 1: 1, 3: 8}[kind])
        return None

    def function(self):
        self.string()
        self.take(12)  # line range, upvalue/argument counts, vararg and stack size
        code = [self.word() for _ in range(self.word())]
        constants = [self.constant() for _ in range(self.word())]
        children = [self.function() for _ in range(self.word())]
        self.take(4 * self.word())
        for _ in range(self.word()):
            self.string()
            self.take(8)
        for _ in range(self.word()):
            self.string()
        return Function(code, constants, children)


class Function:
    def __init__(self, code, constants, children):
        self.code, self.constants, self.children = code, constants, children

    def strings(self):
        names = set(filter(None, self.constants))
        for child in self.children:
            names.update(child.strings())
        return names

    def definitions(self):
        # Match CLOSURE R(A) child[Bx] to SETTABLE owner K(B) R(C).
        # The order of constants alone is unreliable for nonconsecutive scenes.
        pending = {}
        for op in self.code:
            opcode = op & 63
            if opcode == 36:
                pending[(op >> 6) & 255] = self.children[op >> 14]
            elif opcode == 9:
                key, value = op >> 23, (op >> 14) & 511
                if key >= 256 and value in pending:
                    yield self.constants[key-256], pending.pop(value)
        for child in self.children:
            yield from child.definitions()


CAMERA = {'PlayCamera', 'PlayTwoShotCamera', 'PlayLandscopeCamera', 'PlayLandscapeCamera',
          'PlayCutScene', 'SetCamera', 'PlayHousingCamera'}
DIRECTORIES = {crc(f'game_script/{group}/{i:03d}'): (base, i*100)
               for group, base in [('quest', 0x10000), ('custom', 0xB0000)] for i in range(40)}


def identify(directory, filename, chunk):
    base, first = DIRECTORIES[directory]
    # Check the full indexed filename including its five-digit event suffix.
    for child in chunk.children:
        for name in child.constants[:6]:
            if not name or name in ('require', 'print') or not re.fullmatch(r'\w+', name):
                continue
            for number in range(first, first+100):
                if crc(f'{name}_{number:05d}.luab') == filename:
                    return name, base + number
    raise ValueError(f'Cannot identify camera script {directory:x}/{filename:x}')


def camera_scenes(chunk):
    functions = dict(chunk.definitions())
    owners = set()
    for name, function in functions.items():
        if not name or not re.fullmatch(r'OnScene[0-9]+', name):
            continue
        # Include inline callbacks and shared camera helpers, never another
        # scene that happens to be mentioned in a chain.
        names = function.strings()
        visited = set()
        while True:
            helpers = names.intersection(functions) - visited
            if not helpers:
                break
            for helper in helpers:
                if not helper.startswith('OnScene'):
                    names.update(functions[helper].strings())
            visited.update(helpers)
        if names & CAMERA:
            owners.add(int(name[7:]))
    return owners


def range_messages(chunk):
    # A spawn notification only checks ownership and writes to the log.
    # A scenario message, talk window or camera must keep normal occupation.
    expected = {'IsBattleNpcOwner', 'IsBattleNpcTriggerOwner', 'LogMessage', 'LOG_MSG_EVENT_POP_MESSAGE'}
    return {int(name[7:]) for name, function in chunk.definitions()
            if name and re.fullmatch(r'OnScene[0-9]+', name) and function.strings() == expected}


def generate(root, notifications=False):
    directors = battles(root)
    scenes = defaultdict(set)
    for directory, filename, data in files(root, 11):
        if directory not in DIRECTORIES:
            continue
        chunk = LuaChunk(data).function()
        if notifications and DIRECTORIES[directory][0] != 0x10000:
            continue
        numbers = range_messages(chunk) if notifications else camera_scenes(chunk)
        if not numbers:
            continue
        script, handler = identify(directory, filename, chunk)
        battle = re.search(r'Btl(\d*)$', script)
        if battle:
            if notifications:
                continue
            handler = directors[handler, int(battle[1] or 1)]
        scenes[handler].update(numbers)

    lines = ['// Generated from 3.3 scene metadata by tests/xiv_offline/generateCameraScenes.py.']
    for handler, numbers in sorted(scenes.items()):
        entries = [f'{{ 0x{handler:08X}, {s} }},' for s in sorted(numbers)]
        for i in range(0, len(entries), 5):
            lines.append('  ' + ' '.join(entries[i:i+5]))
    label = 'spawn notifications' if notifications else 'camera scenes'
    print(f'{sum(map(len, scenes.values()))} {label} in {len(scenes)} event handlers')
    return '\n'.join(lines) + '\n'


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('sqpack', type=Path)
    parser.add_argument('--check', action='store_true')
    parser.add_argument('--notifications', action='store_true')
    args = parser.parse_args()
    name = 'RangeMessageScenes.inc' if args.notifications else 'CameraScenes.inc'
    output = Path(__file__).resolve().parents[2] / 'src/world/Event' / name
    content = generate(args.sqpack, args.notifications)
    if args.check:
        if output.read_text() != content:
            raise SystemExit(f'{name} differs from client data')
    else:
        output.write_text(content)
