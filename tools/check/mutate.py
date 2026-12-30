"""Shows that the tests notice mistakes: plants one at a time in a temporary copy of the project and runs the tests of its area.

Usage: python3 tools/check/mutate.py AREA [part of a name...]
AREA is a list in tests/mutants/ (link: link.txt). The unit tests run and, if there is a folder tests/parity/AREA, its vector tests; for
the area "simulation", whose mistakes are in the simulated house itself, system_tests.
Start it directly: it calls tools/run/heavy.sh itself, for less than 3 minutes at a time, so that others get their turn. 4 mistakes are tried at
once; with OT3_JOBS=1 one at a time, in the lane for small commands. Not part of the gate; run it before each merge.

Entries of the list are separated by an empty line:
    ## B07 fix always on
    core/src/ot_dhw_boost.cpp
    -    if (ends_for_good_ && !is_active(now_ms)) {
    +    if (!is_active(now_ms)) {
Whole lines as in a diff: "-" goes, "+" comes, " " stays; together they must be in the file exactly once. A mistake that no test can see gets a
line "no visible effect: REASON" below the file name; it is allowed to survive.

Results: caught (with the first failed test of each program), NOT CAUGHT, NOT COMPILED, NOT FOUND (the code has changed: adapt the list),
NO RESULT (a program was still waiting when the machine had given it far too long; that proves nothing: repeat it).
Exit code 0 only if every mistake was caught or has a reason.

"mutate.py --found" only looks whether the lines of every mistake in every list are in the code; part of the step "rules" of the gate."""
import concurrent.futures
import dataclasses
import html
import json
import math
import os
import pathlib
import queue
import re
import resource
import shutil
import signal
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
JOBS = int(os.environ.get('OT3_JOBS', '4'))
NO_EFFECT = 'no visible effect: '
BATCH_S = 120  # no new mistake is started after this time
SHORTEST_LIMIT_S = 20  # of processor time for one program: a mistake can make a test endless
WAITING_FACTOR = 30  # so much more time by the clock, because other work on the machine slows the tests down
COPIES = [f'copy{i:02}' for i in range(JOBS)]


@dataclasses.dataclass
class Mistake:
    name: str
    path: str
    old: str
    new: str
    reason: str  # why no test can see it, or empty


def read_list(path):
    mistakes = {}
    for entry in re.split(r'\n\s*\n', path.read_text(encoding='utf-8').strip()):
        lines = [line for line in entry.split('\n') if not line.startswith('# ')]
        if not lines:
            continue
        reason = lines.pop(2).removeprefix(NO_EFFECT) if len(lines) > 2 and lines[2].startswith(NO_EFFECT) else ''
        name, change = lines[0].removeprefix('## '), lines[2:]
        if name == lines[0] or name in mistakes or not change or any(line[:1] not in ('-', '+', ' ') for line in change):
            sys.exit(f'{path.name}: "{lines[0]}" is not a complete entry or occurs twice')
        old, new = (''.join(line[1:] + '\n' for line in change if line[0] in signs) for signs in ('- ', '+ '))
        mistakes[name] = Mistake(name, lines[1], old, new, reason)
    return mistakes


def is_found(mistake, root):
    path = root / mistake.path
    return path.is_file() and ('\n' + path.read_text(encoding='utf-8')).count('\n' + mistake.old) == 1


def report_outdated():
    """Prints every mistake of every list whose lines are not in the code (any more). Builds nothing."""
    lists = sorted((ROOT / 'tests/mutants').glob('*.txt'))
    outdated = [f'{path.name}: {mistake.name} ({mistake.path})' for path in lists for mistake in read_list(path).values()
                if not is_found(mistake, ROOT)]
    print(*(f'NOT FOUND     {text}' for text in outdated), sep='\n', end='\n' if outdated else '')
    return outdated


def failed_tests(output):
    """Names of the test cases that failed, or were running when the program ended."""
    cases = re.split(r'<TestCase name="', output)[1:]
    return [html.unescape(case.split('"', 1)[0]) for case in cases
            if 'test_case_success="false"' in case or '<OverallResultsAsserts' not in case]


def processor_time_s():
    """Of all programs that have ended so far."""
    used = resource.getrusage(resource.RUSAGE_CHILDREN)
    return used.ru_utime + used.ru_stime


class Copy:
    """A copy of the project with its own build folder. The working copy is only read."""

    def __init__(self, folder, programs):
        self.root, self.programs, self.limit_s = folder, programs, None

    def fill(self):
        for part in ('core', 'tests', 'third_party', 'specs/vectors', 'firmware/components', 'firmware/patches'):
            shutil.copytree(ROOT / part, self.root / part)
        shutil.copy(ROOT / 'CMakeLists.txt', self.root)
        shutil.copy(ROOT / 'firmware/patch_idf.sh', self.root / 'firmware')

    def fill_from(self, built):
        """Copies what another copy has built. The folders have names of the same length, so that their paths can be exchanged in the files of
        the build; make looks only at the times, and those stay."""
        shutil.copytree(built.root, self.root)
        for path in (self.root / 'build').rglob('*'):
            data = path.read_bytes() if path.is_file() and path.suffix not in ('.o', '.a') and not os.access(path, os.X_OK) else b''
            if bytes(built.root) in data:
                times = path.stat()
                path.write_bytes(data.replace(bytes(built.root), bytes(self.root)))
                os.utime(path, ns=(times.st_atime_ns, times.st_mtime_ns))

    def call(self, *command):
        result = subprocess.run(command, cwd=self.root, capture_output=True, text=True, errors='replace')
        if result.returncode != 0:
            raise RuntimeError(f'{command[0]} failed:\n' + (result.stdout + result.stderr)[-1500:])

    def build(self, jobs=1):
        self.call('make', '-C', 'build', f'-j{jobs}', *(pathlib.Path(program).name for program in self.programs))

    def test(self):
        """One text for each program that failed."""
        findings = []
        for program in self.programs:
            name = pathlib.Path(program).name
            limited = ['bash', '-c', f'ulimit -S -t {math.ceil(self.limit_s)}; exec "$0" "$@"'] if self.limit_s else []
            result = subprocess.run([*limited, self.root / 'build' / program, '-r=xml'], capture_output=True, text=True, errors='replace',
                                    timeout=WAITING_FACTOR * self.limit_s if self.limit_s else None)
            if result.returncode == -signal.SIGXCPU:
                findings.append(f'{name}: no end after {self.limit_s:.0f} s of processor time')
            elif result.returncode != 0:
                failed = failed_tests(result.stdout) or [f'exit code {result.returncode}']
                more = f' (+{len(failed) - 1})' if len(failed) > 1 else ''
                findings.append(f'{name}: {failed[0]}{more}')
        return findings

    def prepare(self):
        """Builds the unchanged code; its tests have to pass. Returns the limit of processor time for one program."""
        self.call('cmake', '-S', '.', '-B', 'build', '-G', 'Unix Makefiles', '-DCMAKE_BUILD_TYPE=None', '-DCMAKE_CXX_FLAGS=-O1 -w')
        self.build(JOBS)
        start = processor_time_s()
        findings = self.test()
        if findings:
            sys.exit('the tests fail without any mistake: ' + '; '.join(findings))
        return max(SHORTEST_LIMIT_S, 10 * (processor_time_s() - start))

    def try_out(self, mistake):
        """Returns (is as expected, text)."""
        path = self.root / mistake.path
        if not is_found(mistake, self.root):
            return False, f'NOT FOUND     {mistake.name}'
        original = '\n' + path.read_text(encoding='utf-8')
        path.write_text(original.replace('\n' + mistake.old, '\n' + mistake.new)[1:], encoding='utf-8')
        try:
            self.build()
        except RuntimeError as error:
            message = next((line for line in str(error).split('\n') if 'error' in line), 'no message')
            return False, f'NOT COMPILED  {mistake.name} | {message.replace(str(self.root), "")[:160]}'
        else:
            try:
                findings = self.test()
            except subprocess.TimeoutExpired:
                return False, f'NO RESULT     {mistake.name}'
        finally:
            path.write_text(original[1:], encoding='utf-8')
        if findings:
            remark = '  <- it has an effect: remove the reason from the list' if mistake.reason else ''
            return True, f'caught        {mistake.name} | {"; ".join(findings)}{remark}'
        if mistake.reason:
            return True, f'no effect     {mistake.name} | {mistake.reason}'
        return False, f'NOT CAUGHT    {mistake.name}'


def run_batch(folder):
    """In a slot of heavy.sh: goes on with what state.json lists as left, until the time is up."""
    end = time.monotonic() + BATCH_S
    state = json.loads((folder / 'state.json').read_text())
    copies = [Copy(folder / name, state['programs']) for name in COPIES]
    if state['limit_s'] is None:
        state['limit_s'] = copies[0].prepare()
        for copy in copies[1:]:
            copy.fill_from(copies[0])
    mistakes = read_list(copies[0].root / state['list'])
    left = queue.Queue()
    for name in state['left']:
        left.put(name)

    def work(copy):
        copy.limit_s = state['limit_s']
        unexpected = 0
        while time.monotonic() < end:
            try:
                name = left.get_nowait()
            except queue.Empty:
                break
            is_expected, text = copy.try_out(mistakes[name])
            print(text, flush=True)
            unexpected += not is_expected
        return unexpected

    with concurrent.futures.ThreadPoolExecutor(JOBS) as pool:
        state['unexpected'] += sum(pool.map(work, copies))
    state['left'] = list(left.queue)
    (folder / 'state.json').write_text(json.dumps(state))


def run_in_slot(folder):
    command = [ROOT / 'tools/run/heavy.sh', sys.executable, __file__, '--batch', folder]
    lane = {'OT3_SMALL': '1', 'OT3_LIST': '1'} if JOBS == 1 else {}
    with subprocess.Popen(command, start_new_session=True, env=os.environ | lane) as process:
        try:
            code = process.wait()
        except BaseException:
            os.killpg(process.pid, signal.SIGTERM)
            raise
    if code != 0:
        sys.exit('stopped: a batch did not finish')


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    if sys.argv[1] == '--batch':
        run_batch(pathlib.Path(sys.argv[2]))
        return
    if sys.argv[1] == '--found':
        sys.exit(1 if report_outdated() else 0)
    area, wanted = sys.argv[1], sys.argv[2:]
    list_path = f'tests/mutants/{area}.txt'
    names = [name for name in read_list(ROOT / list_path) if not wanted or any(part in name for part in wanted)]
    if not names:
        sys.exit('no mistake with such a name')
    programs = ['unit_tests'] + ([f'parity/parity_{area}'] if (ROOT / 'tests/parity' / area).is_dir() else [])
    if area == 'simulation':
        programs = ['system_tests']
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(143))  # so that the temporary folder is removed
    with tempfile.TemporaryDirectory(prefix='ot3-mutate-') as temporary:
        folder = pathlib.Path(temporary)
        Copy(folder / COPIES[0], programs).fill()
        state = {'list': list_path, 'programs': programs, 'left': names, 'unexpected': 0, 'limit_s': None}
        (folder / 'state.json').write_text(json.dumps(state))
        while state['left']:
            run_in_slot(folder)
            state = json.loads((folder / 'state.json').read_text())
    print(f'{len(names) - state["unexpected"]} of {len(names)} mistakes as expected')
    sys.exit(1 if state['unexpected'] else 0)


if __name__ == '__main__':
    main()
