#!/usr/bin/env python3
"""Writes THIRD_PARTY_NOTICES.txt for a release: the parts of the finished file that are not ours, and their licence texts.

    python3 -I tools/release/make_notices.py releases/0.9.0 THIRD_PARTY_NOTICES.txt

The folder holds open_thermostat3.map and .elf. The map says which libraries, pictures and fonts are in the image, the ELF file which source
files their code comes from (headers too). Each must belong to a part in parts.toml, or this ends with an error and writes nothing.
The texts and copyright lines come from the publishers' files and from the heads of those source files. Needs the tools the image was built with.
"""
import collections
import fnmatch
import os.path
import pathlib
import re
import subprocess
import sys
import tomllib

ROOT = pathlib.Path(__file__).resolve().parents[2]
TABLE = pathlib.Path(__file__).with_name('parts.toml')
SIZE_LINE = re.compile(r'\s0x[0-9a-f]+\s+0x([0-9a-f]+)\s+(\S+\.a)\((.+)\)$')
NOT_LOADED = re.compile(r'\.(debug|xt|comment|xtensa)')
# Where the wording of a licence begins and ends. A text without any of them is taken as a whole.
WORDING = re.compile(r'''Redistribution\ and\ use\ in.*?POSSIBILITY\s+OF\s+SUCH\s+DAMAGE\.
    | Permission\ is\ hereby\ granted,\ free\ of\ charge.*?(?:DEALINGS\s+IN\s+(?:THE\s+SOFTWARE|THE\s+FONT\s+SOFTWARE)|THE\s+SOFTWARE)\.(?=\s*(?:\Z|\n))
    | Permission\ to\ use,\ copy,\ modify,\ and/or.*?PERFORMANCE\s+OF\s+THIS\s+SOFTWARE\.
    | Permission\ to\ use,\ copy,\ modify,\ distribute\ and\ sell.*?implied\s+warranty\.
    | Permission\ to\ use,\ copy,\ modify,\ and\ distribute\ this\s+software\ is\ freely.*?is\s+preserved\.
    | This\ Font\ Software\ is\ licensed\ under\ the\ SIL.*?DEALINGS\ IN\ THE\s+FONT\s+SOFTWARE\.
    | Apache\ License\s+Version\ 2\.0,\ January\ 2004.*?END\ OF\ TERMS\ AND\ CONDITIONS''', re.S | re.X)
HOLDER = re.compile(r'^.*?((?:SPDX-FileCopyrightText:|Copyright\b|\(c\) (?=[A-Z])).*)$', re.I | re.M)
NO_HOLDER = re.compile(r'copyright (notice|holder|owner|licen|law|interest)|\[(yyyy|year)\]', re.I)
RULE = '=' * 100


def linked_objects(map_text):
    """{library: {object: bytes}} of what the linker kept."""
    found, section = collections.defaultdict(collections.Counter), ''
    for line in map_text[map_text.index('Linker script and memory map'):map_text.index('Cross Reference Table')].splitlines():
        if line[:1] == '.':
            section = line.split()[0]
        match = SIZE_LINE.search(line)
        if match and int(match[1], 16) and not NOT_LOADED.match(section):
            found[match[2]][match[3]] += int(match[1], 16)
    return found


def files_with_code(elf, objdump):
    """Every source file and header of which code is in the image; what the linker left out has addresses near 0."""
    listing = subprocess.run([objdump, '-WL', elf], capture_output=True, text=True, errors='replace', check=True).stdout
    found, current = set(), ''
    for line in listing.splitlines():
        if line.startswith('/'):
            current = os.path.normpath(line.split(':')[0])
        elif re.search(r'\s0x[34][0-9a-f]{7}\b', line):
            found.add(current)
    return found


def plain(comment):
    """A comment without its signs, so that the same licence from two files is the same text."""
    return re.sub(r'(?m)^[ \t]*(?:/\*+|\*+/|\*+|//+)?[ \t]?|[ \t]*\*+/?[ \t]*$', '', comment)


def comments(path):
    """What the head of a source file says about itself."""
    return plain('\n'.join(re.findall(r'/\*.*?\*/|//[^\n]*', path.read_text(errors='replace')[:16000], re.S)))


def holders(text):
    """The copyright lines. If a line ends with a year, the name stands in the next one."""
    text = re.sub(r'(\d{4}),?[ \t]*\n[ \t]*(?=[A-Z][a-z])(?!All rights|Copyright)', r'\1 ', text)
    lines = [' '.join(m[1].replace('SPDX-FileCopyrightText:', 'Copyright (c)').split()) for m in HOLDER.finditer(text) if not NO_HOLDER.search(m[1])]
    return [re.sub(r'(?i)\s*all rights? reserved\.?', '', line) for line in lines]


def licences_in(text):
    """[(copyright lines, wording)]: in a file the lines stand above the wording they belong to. Without a wording: [(lines, '')]."""
    parts, position = [], 0
    for match in WORDING.finditer(text):
        parts.append((holders(text[position:match.start()]), match[0]))
        position = match.end()
    return parts or [(holders(text), '')]


def by_object(path, objects):
    """picolibc's list says for each of its files whose it is and which licence it has; its objects are named after the files."""
    stanzas = [dict(re.findall(r'(?ms)^([\w-]+): ?(.*?)(?=^[\w-]+:|\Z)', s)) for s in path.read_text(errors='replace').split('\n\n')]
    texts = {s['License'].split('\n')[0]: s['License'].partition('\n')[2] for s in stanzas if s.get('License', '').count('\n') > 1}
    for name in objects:
        stanza = [s for s in stanzas if 'Files' in s and any(fnmatch.fnmatch(name.removesuffix('.o'), p.replace('/', '_')) for p in s['Files'].split())][-1]
        yield ['Copyright ' + ' '.join(line.split()) for line in stanza['Copyright'].strip().splitlines()], re.sub(r'(?m)^ \.?', '', texts[stanza['License'].strip()])


def same(line):
    return re.sub(r'\W+', ' ', line).strip().lower()


def merged_years(lines):
    """One line per holder, from the first to the last year named."""
    names, years = {}, collections.defaultdict(set)
    for line in lines:
        name = re.sub(r'(?i)^.*?copyright( \(c\))?[\s\d,-]*', '', line)
        names.setdefault(same(name), name)
        years[same(name)].update(re.findall(r'\b\d{4}\b', line))
    return [' '.join(f'Copyright (c) {"-".join(sorted({*sorted(y)[:1], *sorted(y)[-1:]}))} {names[key]}'.split()) for key, y in years.items()]


class Notices:
    """Collects what belongs to each part, and each licence text once."""

    def __init__(self, table, places):
        self.places, self.own, self.parts = places, table['own'], table['part']
        self.bytes = collections.Counter()
        self.lines = collections.defaultdict(list)       # part -> copyright lines of files without a wording
        self.texts = {}                                  # wording without spaces and signs -> (wording, {part: copyright lines})
        self.objects = collections.defaultdict(set)
        self.problems = []

    def path(self, name):
        return ROOT / name.format(**self.places)

    def add_text(self, part, lines, wording):
        key = re.sub(r'https?://\S+|\W+', '', wording).lower()
        self.texts.setdefault(key, (wording, {}))[1].setdefault(part['name'], []).extend(lines)

    def take_objects(self, linked):
        for library, objects in linked.items():
            component = re.match(r'esp-idf/([^/]+)/', library)
            of_library = [p for p in self.parts if re.search(p.get('libraries', '$^'), library)]
            known = bool(of_library) or component is not None and (component[1] in self.own or self.path('{idf}/components/' + component[1]).is_dir())
            if not known:
                self.problems.append(f'library without a part: {library}')
            for name, size in objects.items():
                parts = of_library + [p for p in self.parts if re.search(p.get('objects', '$^'), f'{library}({name})')]
                if re.match(r'ot3_\w+\.c\.obj', name):
                    parts += self.of_picture(name, parts)
                for part in parts or [p for p in self.parts if p['name'] == 'ESP-IDF' and known and component[1] not in self.own]:
                    self.bytes[part['name']] += size
                    self.objects[part['name']].add(name)

    def of_picture(self, name, parts):
        """The first line of a picture made by tools/assets says from which folder of third_party/ it comes; "shapes" are ours."""
        file = next((ROOT / 'firmware/components/screen').glob('*/' + name.removesuffix('.obj')))
        folder = re.search(r'from the icon "[^"]+" of ([\w-]+)', file.read_text())
        found = [p for p in self.parts if folder and p.get('folder') == folder[1]]
        if not (folder[1] == 'shapes' or found if folder else parts):
            self.problems.append(f'picture or font without a part: {name}')
        return found

    def take_file(self, shown):
        """A source file belongs to the part with the longest matching beginning."""
        path = pathlib.Path(shown.replace('/toolchain', self.places['toolchain'], 1)) if shown.startswith('/toolchain/') else ROOT / shown.split('/', 2)[2]
        candidates = [(len(str(self.path(f))), p) for p in self.parts for f in p.get('files', []) if str(path).startswith(str(self.path(f)))]
        if not candidates:
            if not re.match(r'/open-thermostat3/(core|firmware)/', shown):
                self.problems.append(f'source file without a part: {shown}')
            return
        part = max(candidates, key=lambda c: c[0])[1]
        self.bytes[part['name']] += 0
        copied = shown.startswith('/open-thermostat3/firmware/build/')     # by patch_idf.sh from ESP-IDF, whose licence covers the folder; gone after the build
        if not path.is_file():
            if not copied:
                self.problems.append(f'source file missing: {path}')
            return
        found = licences_in(comments(path))
        if part['name'] == 'ESP-IDF' and not found[0][0] and not copied:
            self.problems.append(f'{shown}: does not say whose it is')
        for lines, wording in found:
            strange = [line for line in lines if part.get('holders', '') not in line]
            if strange:
                self.problems.append(f'{shown}: "{strange[0]}" is not of {part["name"]}')
            if wording:
                self.add_text(part, lines, wording)
            else:
                self.lines[part['name']] += lines

    def take_texts(self, part):
        """The licence files of a part. Copyright lines of its source files that name no wording go to the first of them."""
        name = part['name']
        folder = sorted((ROOT / 'third_party' / part['folder']).glob('LICEN*')) if 'folder' in part else []
        for place in [self.path(t) for t in part['texts']] if 'texts' in part else folder:
            if not place.is_file():
                self.problems.append(f'{name}: licence text missing: {place}')
                continue
            text = plain(place.read_text(errors='replace'))
            found = licences_in(text)
            whole = part.get('verbatim') or not found[0][1]
            for lines, wording in [([], text)] if whole else found:
                self.add_text(part, self.lines.pop(name, []) + lines, wording)
        if 'by_object' in part:
            for lines, wording in by_object(self.path(part['by_object']), self.objects[name]):
                self.add_text(part, lines, wording)

    def version(self, part):
        place = part.get('version', '')
        if place in ('{idf}', '{gcc}'):
            return re.search(r'(?:esp-idf-v|/esp-)([\d.]+)', self.places[place[1:-1]])[1]
        if '/' not in place:
            return place
        return re.search(r'(?i)(?<!newlib_)version_*["\']?:?\s*[\'"]?([\d.]+)', self.path(place).read_text())[1]

    def written(self):
        parts = [p for p in self.parts if p['name'] in self.bytes]
        merge = {p['name'] for p in parts if p.get('merge_years')}
        used = collections.defaultdict(list)
        for number, (_, users) in enumerate(self.texts.values(), 1):
            for name in users:
                used[name].append(str(number))
        out = ['Open Thermostat 3: licences', '',
               'The finished file contains our own code and the parts listed here. Whoever passes it on passes this file on with it.',
               'Our own code has the MIT licence, text 1. Each part keeps its own licence. Names and marks belong to their owners.', '', 'PARTS', '']
        for part in parts:
            numbers = used[part['name']]
            texts = f' [text {", ".join(numbers)}]' if numbers else ''
            out += [f'- {part["name"]} {self.version(part)}'.strip() + f': {part["licence"]}{texts}', '  ' + part['url']]
            out += ['  ' + part['note']] if 'note' in part else []
        for number, (wording, users) in enumerate(self.texts.values(), 1):
            out += ['', RULE, f'TEXT {number}', '']
            for name, lines in users.items():
                lines = merged_years(lines) if name in merge else {same(line): line for line in lines}.values()
                out += [name + (':' if lines else '')] + ['    ' + line for line in sorted(lines)]
            out += ['', wording.strip('\n')]
        return re.sub(r'[ \t]+\n', '\n', '\n'.join(out)) + '\n', len(parts)


def places_of(map_text):
    """Where the image was built, as the linker names it."""
    idf = re.search(r'^LOAD (/\S+/esp-idf-v[\d.]+)/', map_text, re.M)[1]
    gcc = re.search(r'^LOAD (/\S+/xtensa-esp-elf)/bin/', map_text, re.M)[1]
    toolchain = str(pathlib.Path(idf).parent)
    return {'idf': idf, 'gcc': gcc, 'toolchain': toolchain, 'extra': toolchain + '/components'}


def make(map_text, files, table):
    """All that belongs into the file. notices.problems says what has no part."""
    notices = Notices(table, places_of(map_text))
    notices.add_text({'name': 'Open Thermostat 3'}, *licences_in((ROOT / 'LICENSE').read_text())[0])
    notices.take_objects(linked_objects(map_text))
    for file in files:
        notices.take_file(file)
    for part in notices.parts:
        if part['name'] in notices.bytes:
            notices.take_texts(part)
    return notices


def read_release(folder):
    map_text = (folder / 'open_thermostat3.map').read_text(errors='replace')
    objdump = places_of(map_text)['gcc'] + '/bin/xtensa-esp32s3-elf-objdump'
    return map_text, sorted(files_with_code(folder / 'open_thermostat3.elf', objdump))


def main(release, target):
    notices = make(*read_release(release), tomllib.loads(TABLE.read_text()))
    if notices.problems:
        sys.exit('No notices written.\n' + '\n'.join(sorted(set(notices.problems))))
    text, count = notices.written()
    target.write_text(text)
    for name, size in notices.bytes.most_common():
        print(f'{size:>9}  {name}')
    print(f'{target}: {count} parts, {len(notices.texts)} texts, {target.stat().st_size} bytes. In the table, but not in this image:',
          ', '.join(p['name'] for p in notices.parts if p['name'] not in notices.bytes) or 'none')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]))
