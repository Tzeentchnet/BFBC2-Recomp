"""Build a test copy of the game in which MP_006CQ has computer-controlled enemies.

Usage: python -I build_bot_level.py <extracted game folder> <test game folder>
                                    [--at flags|deployment] [--lives N]

Prototype for docs/Implementation/Bots.md. It reads the packages of the
user's own game and writes one changed level package into the test folder:

- LevelData.HasAI is switched on and gets the PathfindingTypes of SP_02.
- Soldier spawners are added for the other team: at its 20 spawn points around
  the three flags, or 8 m in front of the player's six for a quick test.
  Each has N - 1 more spawners behind it, joined OnKill -> Spawn, because a
  spawner is used only once.
- The campaign soldier that they use is copied from sp_common and SP_02.
- The navigation files are those of SP_04. They do not fit this map: they
  only have to exist, and the bots stay where they are.

Every other file in the test folder is a hard link to the original, so both
folders must be on the same drive. Do not edit a linked file in place: that
would change the original too. Deleting the test folder is safe.

Start the result with play_bot_level.py.
"""
import argparse
import copy
import gzip
import os
import pathlib
import shutil
import struct
import sys
import uuid
import zlib

LEVEL = 'mp_006cq'
CAMPAIGN_LEVEL = 'sp_02'
NAVIGATION_LEVEL = 'sp_04'
# "Russian deployment", the spawner that the player starts from.
DEPLOYMENT = '844d6cbc-1d54-4bd7-9f41-57d0b8784e5b'
# The spawners of Team1 at the flags A, B and C.
FLAGS = ('862d7c85', '8c5bba16', '4cca7747')
BOT_TEAM = 'Team1'
BOT_DISTANCE = 8.0
SOLDIER_KIT = ('objects/soldiers/sp_ru/sp_ru_assault/'
               '9b29dedf-ce9f-41e0-a4f1-fe48a94357ec')
SOLDIER_TEMPLATE = ('objects/soldiers/templates/spawntemplate_enemy_grunt/'
                    '2eedbef1-52de-4b20-819c-e71097c15cbe')
LEVELS = pathlib.Path('dist/xenon/levels')
NAVIGATION = pathlib.Path('Output/xenon/ai/levels')
PACKAGE = LEVELS / LEVEL / 'level-00.fbrb'


# FbRB packages: a gzip index and a gzip payload (docs/FileFormats.md).

def read_package(path):
    """Return [(name, active, original_size, type, data)]."""
    raw = path.read_bytes()
    if raw[:4] != b'FbRB':
        raise ValueError(f'{path} is not an FbRB package')
    size, = struct.unpack_from('>I', raw, 4)
    index = zlib.decompressobj(31).decompress(raw[8:8 + size])
    names_size, = struct.unpack_from('>I', index, 4)
    names = index[8:8 + names_size]

    def name(offset):
        return names[offset:names.index(b'\0', offset)].decode('latin1')

    position = 8 + names_size
    count, = struct.unpack_from('>I', index, position)
    position += 4
    payload = raw[8 + size:]
    if index[position + 24 * count]:
        payload = zlib.decompressobj(31).decompress(payload)
    entries = []
    for i in range(count):
        name_at, active, offset, length, original, type_at = struct.unpack_from(
            '>6I', index, position + 24 * i)
        data = payload[offset:offset + length] if active else b''
        entries.append((name(name_at), active, original, name(type_at), data))
    return entries


def write_package(path, entries):
    names, offsets = bytearray(), {}

    def name(text):
        if text not in offsets:
            offsets[text] = len(names)
            names.extend(text.encode('latin1') + b'\0')
        return offsets[text]

    table, position = [], 0
    for entry_name, active, original, kind, data in entries:
        table.append(struct.pack('>6I', name(entry_name), active,
                                 position if active else 0, len(data), original,
                                 name(kind)))
        position += len(data)
    index = gzip.compress(
        struct.pack('>II', 2, len(names)) + bytes(names)
        + struct.pack('>I', len(table)) + b''.join(table)
        + b'\1' + struct.pack('>I', position), 6, mtime=0)
    payload = gzip.compress(b''.join(e[4] for e in entries), 1, mtime=0)
    write_new(path, b'FbRB' + struct.pack('>I', len(index)) + index + payload)


# Binary DBX: a string table and a tree. Strings keep their order, so a file
# that is read and written again is identical.

def read_varint(data, position):
    result = shift = 0
    while True:
        byte = data[position]
        position += 1
        result |= (byte & 127) << shift
        shift += 7
        if byte < 128:
            return result, position


def varint(value):
    out = bytearray()
    while value > 127:
        out.append(value & 127 | 128)
        value >>= 7
    out.append(value)
    return bytes(out)


CHILDREN, STRING, BOOLEAN, ARRAY = 10, 2, 6, 7


class Element:
    def __init__(self, tag, kind):
        self.tag, self.kind = tag, kind
        self.attributes, self.value, self.children = [], None, None


class Dbx:
    def __init__(self, data):
        if data[:8] != b'{binary}':
            raise ValueError('not a binary DBX file')
        body, self.zero, _, count = struct.unpack_from('>4I', data, 8)
        base = 24 + 4 * count
        self.strings = [
            data[base + o:data.index(b'\0', base + o)].decode('latin1')
            for o in struct.unpack_from(f'>{count}I', data, 24)]
        self.index = {}
        for i, text in enumerate(self.strings):
            self.index.setdefault(text, i)
        self.root, end = self._read(data, body)
        self.tail = data[end:]

    def _read(self, data, position):
        tag, position = read_varint(data, position)
        if tag == 0:
            return None, position
        head = data[position]
        position += 1
        element = Element(tag, head >> 4)
        for _ in range(head & 15):
            key, position = read_varint(data, position)
            value, position = read_varint(data, position)
            element.attributes.append([key, value])
        if element.kind == CHILDREN:
            position += 1
            element.children = []
            while True:
                child, position = self._read(data, position)
                if child is None:
                    break
                element.children.append(child)
        elif element.kind == STRING:
            element.value, position = read_varint(data, position)
        elif element.kind == ARRAY:
            count, position = read_varint(data, position)
            width, position = read_varint(data, position)
            end = position + count * width
            element.value, position = (count, width, data[position:end]), end
        elif element.kind == BOOLEAN:
            element.value = data[position + 1]
            position += 2
        else:
            raise ValueError(f'unknown DBX element kind {element.kind}')
        return element, position

    def _write(self, element, out):
        out += varint(element.tag)
        out.append(element.kind << 4 | len(element.attributes))
        for key, value in element.attributes:
            out += varint(key) + varint(value)
        if element.kind == CHILDREN:
            out.append(0)
            for child in element.children:
                self._write(child, out)
            out.append(0)
        elif element.kind == STRING:
            out += varint(element.value)
        elif element.kind == ARRAY:
            count, width, data = element.value
            out += varint(count) + varint(width) + data
        else:
            out += bytes((1, element.value))

    def write(self):
        body = bytearray()
        self._write(self.root, body)
        table, offsets = bytearray(), []
        for text in self.strings:
            offsets.append(len(table))
            table += text.encode('latin1') + b'\0'
        size = 4 * len(offsets) + len(table)
        return (b'{binary}'
                + struct.pack('>4I', 24 + size, self.zero, size, len(offsets))
                + struct.pack(f'>{len(offsets)}I', *offsets)
                + bytes(table) + bytes(body) + self.tail)

    def string(self, text):
        if text not in self.index:
            self.index[text] = len(self.strings)
            self.strings.append(text)
        return self.index[text]

    def attribute(self, element, name):
        for key, value in element.attributes:
            if self.strings[key] == name:
                return self.strings[value]
        return None

    def set_attribute(self, element, name, text):
        for pair in element.attributes:
            if self.strings[pair[0]] == name:
                pair[1] = self.string(text)
                return
        raise KeyError(name)

    def field(self, element, name):
        for child in element.children:
            if self.attribute(child, 'name') == name:
                return child
        raise KeyError(name)

    def set_float(self, element, name, value):
        field = self.field(element, name)
        field.value = field.value[:2] + (struct.pack('>f', value),)

    def set_text(self, element, name, text):
        self.field(element, name).value = self.string(text)

    def instance(self, type_name):
        return next(i for i in self.root.children
                    if self.attribute(i, 'type').endswith('.' + type_name))

    def references(self):
        """Files that this one refers to."""
        found, todo = set(), [self.root]
        while todo:
            element = todo.pop()
            target = self.attribute(element, 'ref')
            if target and '/' in target:
                found.add(target.rsplit('/', 1)[0].lower() + '.dbx')
            todo += element.children or []
        return found


def import_element(target, source, element):
    """Copy an element of another DBX file, with its strings."""
    def text(i):
        return target.string(source.strings[i])
    result = Element(text(element.tag), element.kind)
    result.attributes = [[text(k), text(v)] for k, v in element.attributes]
    result.value = (text(element.value) if element.kind == STRING
                    else element.value)
    if element.children is not None:
        result.children = [import_element(target, source, c)
                           for c in element.children]
    return result


def connect(level, events, source, source_event, target, target_event):
    event = copy.deepcopy(events.children[0])
    level.set_attribute(level.field(event, 'Source'), 'ref', source)
    level.set_attribute(level.field(event, 'Target'), 'ref', target)
    level.set_text(level.field(event, 'SourceEvent'), 'Name', source_event)
    level.set_text(level.field(event, 'TargetEvent'), 'Name', target_event)
    events.children.append(event)


def add_bots(data, campaign_data, at_flags, lives):
    level, campaign = Dbx(data), Dbx(campaign_data)
    by_guid = {level.attribute(i, 'guid').lower(): i
               for i in level.root.children}
    level_data = level.instance('LevelData')
    level.field(level_data, 'HasAI').value = 1
    paths = campaign.field(campaign.instance('LevelData'), 'PathfindingTypes')
    old = level.field(level_data, 'PathfindingTypes')
    level_data.children[level_data.children.index(old)] = import_element(
        level, campaign, paths)

    human = level.attribute(level.instance('HumanPlayerEntityData'), 'guid')
    deployment = by_guid[DEPLOYMENT]
    objects = level.field(level_data, 'Objects')
    events = level.field(level_data, 'EventConnections')
    spawners = ([i for guid, i in by_guid.items() if guid[:8] in FLAGS]
                if at_flags else [deployment])
    spawn_points = [level.attribute(p, 'ref') for s in spawners
                    for p in level.field(s, 'AlternativeSpawnPoints').children]
    for point in spawn_points:
        m = struct.unpack('>16f', level.field(
            by_guid[point.lower()], 'Transform').value[2])
        if not at_flags:  # in front of the player and facing them
            m = (-m[10], 0, m[8], 0, 0, 1, 0, 0, -m[8], 0, -m[10], 0,
                 m[12] + m[8] * BOT_DISTANCE, m[13] + 0.6,
                 m[14] + m[10] * BOT_DISTANCE, 0)
        transform = struct.pack('>16f', *m)
        before, event = human.lower(), 'OnPlayerEnter'
        for life in range(lives):
            guid = str(uuid.uuid5(uuid.NAMESPACE_OID, f'{point} {life}'))
            bot = copy.deepcopy(deployment)
            level.set_attribute(bot, 'guid', guid.upper())
            field = level.field(bot, 'Transform')
            field.value = field.value[:2] + (transform,)
            level.set_text(bot, 'Name', 'Bot')
            level.set_text(bot, 'Team', BOT_TEAM)
            level.set_float(bot, 'SpawnDelay', 0)
            level.set_float(bot, 'LodDistance', 0)
            level.set_text(bot, 'LocationNameSid', '')
            alternatives = level.field(bot, 'AlternativeSpawnPoints')
            alternatives.kind, alternatives.children = STRING, None
            alternatives.value = level.string('')
            level.set_attribute(level.field(bot, 'SoldierKit'), 'ref',
                                SOLDIER_KIT)
            level.set_attribute(level.field(bot, 'Template'), 'ref',
                                SOLDIER_TEMPLATE)
            level.root.children.append(bot)
            item = copy.deepcopy(objects.children[0])
            level.set_attribute(item, 'ref', guid)
            objects.children.append(item)
            connect(level, events, before, event, guid, 'Spawn')
            before, event = guid, 'OnKill'
    return level.write(), len(spawn_points) * lives


def read_level(game, name):
    files = {}
    for path in sorted((game / LEVELS / name).glob('*.fbrb')):
        for entry in read_package(path):
            if entry[1]:
                files[entry[0].lower()] = entry
    return files


def soldier_files(sources, present):
    """The files of the campaign soldier that the multiplayer map lacks."""
    todo = [ref.rsplit('/', 1)[0] + '.dbx'
            for ref in (SOLDIER_KIT, SOLDIER_TEMPLATE)]
    needed = set()
    while todo:
        name = todo.pop()
        if name in needed or name in present or name not in sources:
            continue
        needed.add(name)
        todo += Dbx(sources[name][4]).references()
    stems = {name[:-4] for name in needed}
    return [sources[name] for name in sorted(sources) if name not in present
            and (name[:-4] in stems or name.split('_lod')[0] in stems)]


def write_new(path, data):
    """Replace a file without writing into a hard link."""
    temporary = path.with_name(path.name + '.tmp')
    temporary.write_bytes(data)
    os.replace(temporary, path)


def link_game(game, output):
    for folder, _, names in os.walk(game):
        target = output / pathlib.Path(folder).relative_to(game)
        target.mkdir(parents=True, exist_ok=True)
        for name in names:
            if not (target / name).exists():
                os.link(pathlib.Path(folder) / name, target / name)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('game', type=pathlib.Path)
    parser.add_argument('output', type=pathlib.Path)
    parser.add_argument('--at', choices=('flags', 'deployment'),
                        default='flags', help='where the bots stand')
    parser.add_argument('--lives', type=int, default=5,
                        help='times that each bot appears')
    arguments = parser.parse_args()
    game, output = arguments.game.resolve(), arguments.output.resolve()
    if not (game / PACKAGE).is_file():
        sys.exit(f'{game} has no {PACKAGE}')
    if game == output or game in output.parents or output in game.parents:
        sys.exit('The test folder must be outside the game folder.')
    if arguments.lives < 1:
        sys.exit('--lives must be at least 1')

    link_game(game, output)
    for kind in ('infantry', 'vehicle'):
        source = game / NAVIGATION / NAVIGATION_LEVEL / kind / 'pathdata.hpd'
        target = output / NAVIGATION / LEVEL / kind / 'pathdata.hpd'
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)

    campaign = read_level(game, CAMPAIGN_LEVEL)
    entries = read_package(game / PACKAGE)
    name = f'levels/{LEVEL}.dbx'
    position = next(i for i, e in enumerate(entries) if e[0].lower() == name)
    data, bots = add_bots(entries[position][4],
                          campaign[f'levels/{CAMPAIGN_LEVEL}.dbx'][4],
                          arguments.at == 'flags', arguments.lives)
    old = entries[position]
    entries[position] = (old[0], old[1], len(data), old[3], data)
    present = set(read_level(game, 'mp_common')) | set(read_level(game, LEVEL))
    added = soldier_files({**campaign, **read_level(game, 'sp_common')}, present)
    entries += [(e[0], 0x10000, *e[2:]) for e in added]
    write_package(output / PACKAGE, entries)
    print(f'{bots} spawners and {len(added)} campaign files added to '
          f'{output / PACKAGE}')


if __name__ == '__main__':
    main()
