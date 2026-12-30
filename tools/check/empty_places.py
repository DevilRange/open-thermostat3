"""Places of the device program that do nothing yet need a mark, so that no step counts as done because a test fills the place itself. Usage: empty_places.py ROOT.

The mark is a comment directly above the place: `// EMPTY(B51, "Hybrid: the calibration"): what is missing for the user`. In the brackets: numbers of bugs, steps of
a plan by their first words, or `on purpose` for a function that has to do nothing. Where the lists of both are missing, only the form of the mark is checked. Prints every place that is still empty. Exit code 1 for a function without effect
and without a mark, a mark that names nothing, and a mark for a bug that is fixed or a step that is done. A function that hands over only a part is not found: mark it by hand."""
import json
import pathlib
import re
import sys

NOTHING = r'\{\s*(?:(?:static_cast<void>\(|\(void\))\w+\)?;\s*)*(?:return\s*(?:[\w:]*\{\}|false|true|0|nullptr|(?:std::)?nullopt|"")?\s*;)?\s*\}'
NO_EFFECT = re.compile(r'\)(?:\s*(?:const|noexcept|override|final))*(?:\s*->\s*[\w:<>]+)?\s*' + NOTHING)
STATEMENTS = {'if', 'for', 'while', 'switch', 'catch', 'return'}
MARK = re.compile(r'//.*\bEMPTY\b(?:\(([^)]*)\): (\S.*))?')
SAYS_SO = re.compile(r'//.*(?:\bnot (?:built|connected) yet\b|\bnot known yet:)|^\s*log_missing\(', re.I)


def blanked(text):
    """Without comments, and with empty literals of the same length, so that no line moves."""
    return re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])\'', lambda m: m[0] if m[0] == '""' else re.sub(r'[^\n]', ' ', m[0]), text, flags=re.S)


def name_before(code, closing):
    """Start and name of the function whose parameters end with the bracket at `closing`. None for a statement, a lambda or a member that is initialised."""
    depth, place = 0, closing
    while place >= 0:
        depth += {')': 1, '(': -1}.get(code[place], 0)
        if depth == 0:
            break
        place -= 1
    name = re.search(r'([\w:~]+)\s*$', code[:max(place, 0)])
    if not name or name[1] in STATEMENTS:
        return None
    before = code[:name.start()].rstrip()
    return None if before.endswith((',', ':')) else (name.start(), name[1])


def functions_without_effect(code):
    """Yield first line, last line and name."""
    for match in NO_EFFECT.finditer(code):
        if found := name_before(code, match.start()):
            yield code.count('\n', 0, found[0]) + 1, code.count('\n', 0, match.end()) + 1, found[1]


def with_comment(lines, first, last):
    """Numbers of these lines and of the whole comment they stand under or in."""
    while first > 1 and lines[first - 2].lstrip().startswith('//'):
        first -= 1
    while lines[last - 1].lstrip().startswith('//') and last < len(lines):
        last += 1
    return set(range(first, last + 1))


def references(text):
    return [part.strip() for part in re.findall(r'"[^"]*"|[^,"]+', text) if part.strip()]


class Records:
    """What counts as done. Without the documents (selftest.py) nothing does."""

    def __init__(self, docs):
        table, status = docs / 'bug-coverage.md', docs / 'status.json'
        self.bugs = dict(re.findall(r'^\| (B\d+[a-f]?) \| (\w+) \|', table.read_text(encoding='utf-8'), re.M)) if table.exists() else None
        steps = [step for part in json.loads(status.read_text(encoding='utf-8'))['milestones'] for step in part['steps']] if status.exists() else None
        self.steps = steps

    def objection(self, reference):
        if reference == 'on purpose':
            return None
        if re.fullmatch(r'B\d+[a-f]?', reference):
            if self.bugs is None:
                return None
            state = self.bugs.get(reference)
            return f'{reference} has no row in docs/bug-coverage.md' if state is None else f'{reference} counts as fixed' if state == 'fixed' else None
        if not re.fullmatch(r'"[^"]+"', reference):
            return f'{reference} is neither a bug, nor a step in quotes, nor `on purpose`'
        if self.steps is None:
            return None
        words = reference[1:-1]
        found = [step for step in self.steps if step['text'] == words] or [step for step in self.steps if step['text'].startswith(words)]
        if len(found) != 1:
            return f'docs/status.json has {len(found) or "no"} step{"s" if found else ""} {reference}'
        return f'the step {reference} counts as done' if found[0].get('state') == 'done' else None


def check(text, records):
    """Yield line, text and whether it is a fault."""
    lines = text.split('\n')
    marked = set()
    for number, line in enumerate(lines, 1):
        mark = MARK.search(line)
        if not mark:
            continue
        marked.add(number)
        named = references(mark[1] or '')
        objections = [o for o in map(records.objection, named) if o] if named else ['the form is EMPTY(bug, "step" or on purpose): what is missing']
        yield from ((number, objection, True) for objection in objections)
        if not objections and named != ['on purpose']:
            yield number, f'{mark[1]}: {mark[2]}', False
    for first, last, name in functions_without_effect(blanked(text)):
        if not with_comment(lines, first, last) & marked:
            yield first, f'{name}() has no effect: build it, or mark it with EMPTY', True
    for number, line in enumerate(lines, 1):
        if SAYS_SO.search(line) and not with_comment(lines, number, number) & marked:
            yield number, 'says that something is missing: mark it with EMPTY', True


def main():
    root = pathlib.Path(sys.argv[1])
    records = Records(root / 'docs')
    faults, places = [], []
    for path in sorted((root / 'firmware').rglob('*')):
        if path.suffix in {'.h', '.cpp'} and 'build' not in path.parts:
            for line, text, is_fault in check(path.read_text(encoding='utf-8'), records):
                (faults if is_fault else places).append(f'{path.relative_to(root)}:{line}: {text}')
    print(f'{len(places)} places of the device program are still empty', *places, *faults, sep='\n')
    sys.exit(1 if faults else 0)


main()
