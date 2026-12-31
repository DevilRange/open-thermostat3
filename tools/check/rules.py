"""Project rules the compilers do not know. Usage: rules.py ROOT. Prints every violation; exit code 1 if there is any.

The reasons are in docs/coding-standard.md."""
import pathlib
import re
import sys

MAX_LINES = 400
OWN_CODE = [
    (r'\b(new|delete)\b', 'manual memory management', r'=\s*delete'),
    # heap_caps_get_info() is allowed: it only reads how much memory is free, for the web page.
    (r'\b(malloc|calloc|realloc|free|strdup|alloca|heap_caps_(?!get_info\b)\w+)\s*\(', 'manual memory management', None),
    (r'\b(strcpy|strcat|sprintf|vsprintf|gets|strtok|atoi|atol|atof|sscanf)\s*\(', 'unsafe C function', None),
    (r'\bgoto\b|\bsetjmp\b|\blongjmp\b', 'jump', None),
    (r'^\s*#\s*define\b', 'macro: use constexpr or a function', None),
    (r'^\s*#\s*pragma\s+(?!once)', 'pragma: do not silence the compiler', None),
    (r'\bvolatile\b', 'volatile is not synchronisation', None),
]
CORE_ONLY = [
    (r'#\s*include\s*[<"](esp_|freertos|driver/|nvs|lwip|lvgl)', 'platform code in core/', None),
    (r'#\s*include\s*<(iostream|string|vector|map|unordered_map|list|deque|set|memory|functional|thread|mutex|sstream)>',
     'core/ does not allocate: use std::array and std::span', None),
    (r'\b(reinterpret_cast|const_cast)\b', 'cast that defeats the type system', None),
]
FIRMWARE_ONLY = [
    (r'\bx(Task|Queue|Semaphore|EventGroup|Timer|StreamBuffer)Create(?!\w*Static)\w*\s*\(',
     'use the static variant, so that memory is reserved at build time', None),
]
# What ESP-IDF or the compiler puts into internal RAM, where the image is a few bytes below the limit (size_report.py; for the house 106,000). Both have broken it.
OWN_TAGS_IN = 'firmware/components/app/src/system_services.cpp'
FOR_THE_EMULATOR = 'firmware/components/network/emulator/'
INTERNAL_RAM = [
    (r'\buxTaskGetStackHighWaterMark', 'takes internal RAM: let the emulator measure the stack (emulated_watch.cpp)', None),
    (r'\.exchange\((true|false)\)', 'brings 187 bytes into internal RAM: board::take() (ot3/board/flag.h)', None),
]
# Tasks with their stack in PSRAM. While ESP-IDF reads or writes the flash through these, the cache can be off, and the stack with it.
STACK_IN_PSRAM = ('firmware/components/network/weather/',)
WITHOUT_FLASH = [
    (r'#\s*include\s*[<"](nvs|esp_partition|esp_flash|spi_flash|esp_ota|esp_core_dump)', 'this task has its stack in PSRAM and must not touch the flash', None),
]
# The one exception (coding standard, "Memory", point 2): these tasks end, their stacks come from the heap. Each may be
# started at one place in each of its files.
START = ('firmware/components/app/src/application.cpp',)
SHORT_TASKS = {
    'kInterruptSetup': START, 'kDisplaySetup': START, 'kBoilerSetup': START,
    'kUpdate': ('firmware/components/app/src/update_part.cpp', 'tests/update/emulator/main/main.cpp'),
}
SHORT_TASK_HELPER = 'firmware/components/app/src/task.h'
COMMENTS = [
    (r'\b(TODO|FIXME|XXX|HACK)\b', 'open work belongs in an issue', None),
    (r'NOLINT(?!(NEXTLINE)?\([\w.,-]+\): \S)', 'NOLINT needs a check name and a reason: NOLINT(check): reason', None),
    (r'^\s*//.*;\s*$', 'code in a comment: delete it, git remembers', None),
]
# elapsed_ms() and its neighbours in core/include/ot3/elapsed.h are right across the wrap of the counter and say what a
# stamp from another task means. A bare difference of two time stamps is allowed only inside them.
TIME_FUNCTIONS = 'core/src/elapsed.cpp'
STAMP = r'(?:since|last|began|begun|begin|start|started|asked|sent|tried|counted|stamp|arrived|failed)'
TIME_DIFFERENCE = [
    (rf'\bnow(?:_ms)?(?:\(\))?\s*-\s*[*(\w]|_ms_?\)?\s*-\s*\*?[\w.>-]*\b{STAMP}\w*_ms_?\b',
     'difference of two time stamps: use the functions of ot3/elapsed.h', None),
]
# The emulator has no radio, so its builds send Bluetooth to a serial line (firmware/sdkconfig.emulator). An image for a unit must not.
RADIO_OF_THE_EMULATOR = re.compile(r'^CONFIG_BT_(?:CONTROLLER_DISABLED|NIMBLE_TRANSPORT_UART)=y', re.M)


def without_comments_and_strings(text):
    """Blank out comments and literals but keep the line structure."""
    pattern = r'//[^\n]*|/\*.*?\*/|(?<!include )"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])\''
    return re.sub(pattern, lambda m: re.sub(r'[^\n]', ' ', m.group(0)), text, flags=re.S)


def short_tasks(code, name):
    """start_short_task() only for the known tasks, each at its place."""
    seen = set()
    for call in re.finditer(r'\bstart_short_task\s*\(\s*(\w*)', code):
        task = call.group(1)
        if name == SHORT_TASK_HELPER and task == 'const':
            continue    # its definition
        if name not in SHORT_TASKS.get(task, ()) or task in seen:
            yield code.count('\n', 0, call.start()) + 1, 'start_short_task() is only for the tasks named in rules.py, each once'
        seen.add(task)


def violations(path, area, name):
    text = path.read_text(encoding='utf-8')
    lines = text.split('\n')
    if len(lines) > MAX_LINES:
        yield len(lines), f'file longer than {MAX_LINES} lines: split it'
    if path.suffix == '.h' and '#pragma once' not in text:
        yield 1, 'header without #pragma once'
    code_rules = OWN_CODE + {'core': CORE_ONLY, 'firmware': FIRMWARE_ONLY}.get(area, []) if area != 'tests' else []
    if any(folder in path.as_posix() for folder in STACK_IN_PSRAM):
        code_rules = code_rules + WITHOUT_FLASH
    if area != 'tests' and not name.startswith(FOR_THE_EMULATOR):
        code_rules = code_rules + INTERNAL_RAM
    if area != 'tests' and name != TIME_FUNCTIONS:
        code_rules = code_rules + TIME_DIFFERENCE
    code = without_comments_and_strings(text)
    if name == SHORT_TASK_HELPER:
        code = code.replace('xTaskCreatePinnedToCore(body, plan.name, ', '', 1)
    yield from short_tasks(code, name)
    code_lines = code.split('\n')
    for rules, source in ((code_rules, code_lines), (COMMENTS, lines)):
        for number, line in enumerate(source, 1):
            for pattern, reason, allowed in rules:
                if re.search(pattern, line) and not (allowed and re.search(allowed, line)):
                    yield number, reason


def hidden_lines(root):
    """ESP-IDF's level is WARN, so a line of ours at INFO is only written if its tag is in kOwnTags (firmware/sdkconfig.defaults)."""
    services = root / OWN_TAGS_IN
    shown = re.search(r'kOwnTags = \{(.*?)\}', services.read_text(encoding='utf-8'), re.S) if services.exists() else None
    if shown is None:
        return
    tags = set(re.findall(r'"([^"]+)"', shown.group(1)))
    for path in sorted((root / 'firmware/components').rglob('*.cpp')):
        text = path.read_text(encoding='utf-8')
        names = dict(re.findall(r'\bconst char\* (\w+) =\s*"([^"]+)"', text))
        for call in re.finditer(r'\bESP_LOGI\(\s*(?:"([^"]+)"|(\w+))', text):
            tag = call.group(1) or names.get(call.group(2), call.group(2))
            if tag not in tags:
                yield path, text.count('\n', 0, call.start()) + 1, f'nobody sees this line: "{tag}" is not in kOwnTags ({OWN_TAGS_IN})'


def main():
    root = pathlib.Path(sys.argv[1])
    count = 0
    options = root / 'firmware/sdkconfig.defaults'
    for option in RADIO_OF_THE_EMULATOR.findall(options.read_text(encoding='utf-8')) if options.exists() else []:
        print(f'{options.relative_to(root)}: {option}: the unit would have no Bluetooth')
        count += 1
    for area in ('core', 'firmware', 'tests'):
        for path in sorted((root / area).rglob('*')):
            if path.suffix in {'.h', '.cpp', '.c', '.hpp'} and 'build' not in path.parts:
                for number, reason in violations(path, area, path.relative_to(root).as_posix()):
                    print(f'{path.relative_to(root)}:{number}: {reason}')
                    count += 1
    for path, number, reason in hidden_lines(root):
        print(f'{path.relative_to(root)}:{number}: {reason}')
        count += 1
    sys.exit(1 if count else 0)


main()
