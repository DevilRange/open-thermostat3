"""Proves that the gate catches faults: plants one at a time in a temporary copy and expects the named step to fail.

Usage: selftest.py [name...]. Run it after every change to the gate."""
import concurrent.futures
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
HEAD = '#include <algorithm>\n#include <array>\n#include <charconv>\n#include <cmath>\n#include <cstddef>\n#include <cstdint>\n#include <cstdlib>\n#include <memory>\n#include <vector>\n'
DECLARE = 'namespace ot3 {{ {0}; }}\n'
TEST = '#include <doctest/doctest.h>\n#include <cstdint>\nnamespace ot3 {{ {0}; }}\nTEST_CASE("planted") {{ {1} }}\n'

# name: (step that must fail, text its log must contain, declaration, function body, unit test statement or None)
FAULTS = {
    'layout': ('format', 'clang-format', 'int f(int a)', '{return a ;}', None),
    'manual new': ('rules', 'manual memory', 'int* f()', '{ return new int(1); }', None),
    'memory from the ESP-IDF': ('rules', 'manual memory', 'void* f()', '{ return heap_caps_malloc(1, 0); }', None),
    'unsafe C function': ('rules', 'unsafe C', 'int f(const char* s)', '{ return atoi(s); }', None),
    'unfinished work': ('rules', 'open work', 'int f()', '{ return 1; /* TODO later */ }', None),
    'another task with its stack on the heap': ('rules', 'only for the tasks named', 'int f()', '{ return start_short_task(kOther); }', None),
    'bare difference of time stamps': ('rules', 'difference of two time stamps', 'unsigned f(unsigned now_ms, unsigned sent_ms)', '{ return now_ms - sent_ms; }', None),
    'silenced warning': ('rules', 'NOLINT', 'int f()', '{ return 1; }  // NOLINT', None),
    'code in a comment': ('rules', 'git remembers', 'int f()', '{\n    // return 2;\n    return 1;\n}', None),
    'lossy conversion': ('gcc', 'conversion', 'int f(float x)', '{ return x; }', None),
    'uninitialised variable': ('gcc', 'uninitialized', 'int f(int a)', '{ int x; if (a > 1) { x = a; } return x; }', None),
    'large stack frame': ('gcc', 'stack usage', 'int f(int a)',
                          '{ std::array<volatile int, 1000> x{}; x[static_cast<std::size_t>(a)] = 1; return x[0]; }', None),
    'memory leak': ('gcc', 'LeakSanitizer', 'int f(int a)',
                    '{ auto* p = static_cast<int*>(std::malloc(8)); if (p == nullptr) { return 0; } *p = a; return *p; }', 'CHECK(ot3::f(3) == 3);'),
    'use after free': ('clang', 'heap-use-after-free', 'int f(int a)',
                       '{ auto p = std::make_unique<int>(a); const int* q = p.get(); p.reset(); return *q; }', 'CHECK(ot3::f(3) == 3);'),
    'read past the end': ('clang', 'stack-buffer-overflow', 'int f(const std::uint8_t* d)', '{ return d[4]; }',
                          'const std::uint8_t d[4] = {1, 2, 3, 4}; CHECK(ot3::f(d) == 0);'),
    'array index': ('gcc', 'Assertion', 'int f(unsigned i)', '{ const std::array<int, 3> a{1, 2, 3}; return a[i]; }', 'CHECK(ot3::f(3) == 0);'),
    'signed overflow': ('gcc', 'signed integer overflow', 'int f(int a)', '{ return a + 1; }', 'CHECK(ot3::f(2147483647) != 0);'),
    'NaN to integer': ('gcc', 'outside the range', 'int f(float x)', '{ return static_cast<int>(x); }',
                       'CHECK(ot3::f(__builtin_nanf("")) == 0);'),
    'types of the device': ('esp32', 'no matching function', 'std::int32_t f(std::int32_t a)', '{ return std::max(a, 0); }', None),
    'heap in core': ('noheap', 'operator new', 'std::size_t f(int a)',
                     '{ const std::vector<int> v(static_cast<std::size_t>(a), a); volatile int x = v.back(); return static_cast<std::size_t>(x); }', None),
    'large number tables': ('noheap', 'std::to_chars', 'bool f(float x)',
                            '{ std::array<char, 20> t{}; return std::to_chars(t.begin(), t.end(), x).ptr == t.end(); }', None),
    'recursion': ('tidy', 'misc-no-recursion', 'int f(int a)', '{ return a < 1 ? 0 : f(a - 1) + 1; }', None),
    'unnamed number': ('tidy', 'magic-numbers', 'int f(int a)', '{ return a * 37; }', None),
    'mutable global': ('tidy', 'non-const-global', 'int f()', '{ return 1; }\nint counter = 0;', None),
    'use after move': ('tidy', 'use-after-move', 'int f(std::unique_ptr<int> p)',
                       '{ const std::unique_ptr<int> q = std::move(p); return *p + *q; }', None),
    'condition always true': ('cppcheck', 'knownConditionTrueFalse', 'int f(int a)',
                              '{ if (a > 5) { if (a > 3) { return 1; } } return 0; }', None),
    'untested code': ('coverage', 'Failed minimum line coverage', 'int f(int a)', '{ return a > 1 ? 2 : 1; }', None),
}
FUZZ = '''#include <cstddef>
#include <cstdint>
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    return size > 2 && data[0] == 0xA5 && data[1] == 0x5A ? data[size] : 0;
}
'''
PARITY = '''#include <doctest/doctest.h>
#include "vectors.h"
TEST_CASE("planted") { CHECK(ot3::test::load_vectors("planted.json")["on"].integer<int>() == 1); }
'''


# Places of the device program without effect. name: (text the log must contain, mark above the function); B01 is fixed and "A step" is done
EMPTY = {
    'empty without a mark': ('planted() has no effect', '// Follows later.'),
    'empty, but the bug is fixed': ('B01 counts as fixed', '// EMPTY(B02, B01): planted'),
    'empty, but the step is done': ('the step "A step" counts as done', '// EMPTY("A step"): planted'),
    'mark for a step that does not exist': ('docs/status.json has no step "Another step"', '// EMPTY("Another step"): planted'),
    'mark whose words fit two steps': ('docs/status.json has 2 steps "Two"', '// EMPTY("Two"): planted'),
    'mark without a reason': ('the form is EMPTY', '// EMPTY: planted'),
}


def plant_empty(name, root):
    expected, mark = EMPTY[name]
    (root / 'docs').mkdir()
    (root / 'docs/original-bugs.md').write_text(''.join(f'| {bug} | example | 0x42000000 | planted | R |\n' for bug in ('B01', 'B02')))
    (root / 'docs/bug-coverage.md').write_text('| B01 | fixed |\n| B02 | open |\n')
    (root / 'docs/status.json').write_text('{"milestones": [{"steps": [{"text": "A step", "state": "done"}, {"text": "Two, the first"}, {"text": "Two, the second"}]}]}')
    (root / 'firmware/components/app/src/planted.h').write_text(f'#pragma once\n{mark}\ninline bool planted(int /*value*/) {{\n    return false;\n}}\n')
    return 'rules', expected


def plant(name, root):
    step, expected, declaration, body, test = FAULTS[name]
    text = HEAD + '#include <utility>\n' + 'namespace ot3 {\n' + declaration + ';\n' + declaration + ' ' + body + '\n}\n'
    (root / 'core/src/planted.cpp').write_text(text)
    if test:
        (root / 'tests/unit/planted_test.cpp').write_text(TEST.format(declaration, test))
    return step, expected


def run(name):
    with tempfile.TemporaryDirectory(prefix='ot3-selftest-') as folder:
        root = pathlib.Path(folder)
        for part in ('core', 'firmware', 'tests', 'tools/check', 'third_party/doctest', 'specs/vectors'):
            shutil.copytree(ROOT / part, root / part, ignore=shutil.ignore_patterns('build'))
        for part in ('CMakeLists.txt', '.clang-format', '.clang-tidy'):
            shutil.copy(ROOT / part, root / part)
        if name == 'crash on odd input':
            step, expected = 'fuzz', 'heap-buffer-overflow'
            (root / 'tests/fuzz').mkdir(exist_ok=True)  # git keeps no empty folder
            (root / 'tests/fuzz/planted.cpp').write_text(FUZZ)
        elif name == 'difference from the vectors':
            step, expected = 'gcc', 'is NOT correct'
            (root / 'tests/parity/planted').mkdir(parents=True)
            (root / 'tests/parity/planted/planted_test.cpp').write_text(PARITY)
            (root / 'specs/vectors/planted.json').write_text('{"on": 0}')
        elif name == 'bug without evidence':
            step, expected = 'rules', 'B01 has no evidence'
            (root / 'docs').mkdir()
            (root / 'docs/original-bugs.md').write_text('### B01 Example\n- **Cause:** 0x42000000\n- **Fix:** none needed\n')
            (root / 'docs/bug-coverage.md').write_text('| B01 | open |\n')
        elif name == 'unit without its radio':
            step, expected = 'rules', 'no Bluetooth'
            with open(root / 'firmware/sdkconfig.defaults', 'a', encoding='utf-8') as options:
                options.write('CONFIG_BT_CONTROLLER_DISABLED=y\n')
        elif name == 'line that nobody sees':
            step, expected = 'rules', 'nobody sees this line'
            (root / 'firmware/components/app/src/planted.cpp').write_text('void f() {\n    ESP_LOGI("planted", "text");\n}\n')
        elif name in EMPTY:
            step, expected = plant_empty(name, root)
        else:
            step, expected = plant(name, root)
        tools = os.environ.get('OT3_CHECK_TOOLS', str(ROOT / '.toolchain/check/bin'))
        env = dict(os.environ, OT3_CHECK_TOOLS=tools, OT3_CHECK_OUT=str(root / 'build/check'), OT3_CHECK_SCREEN='OFF')
        code = subprocess.run([root / 'tools/check/check.sh', step], env=env, capture_output=True, text=True).returncode
        log = (root / f'build/check/{step}.log').read_text(errors='replace')
        if code == 1 and expected in log:
            return True, f'caught  {name} ({step})'
        return False, f'MISSED  {name} ({step}, exit code {code}, expected "{expected}")\n' + '\n'.join('        ' + l[:200] for l in log.split('\n')[-14:])


names = sys.argv[1:] or [*FAULTS, *EMPTY, 'crash on odd input', 'difference from the vectors', 'unit without its radio', 'line that nobody sees']
if not sys.argv[1:] and (ROOT / 'tools/check/bug_list.py').exists():
    names.append('bug without evidence')
with concurrent.futures.ThreadPoolExecutor(6) as pool:
    results = list(pool.map(run, names))
print('\n'.join(text for _, text in results))
caught = sum(ok for ok, _ in results)
print(f'{caught} of {len(results)} planted faults caught')
sys.exit(caught != len(results))
