#!/usr/bin/env python3
"""Compares two traces of hardware calls and reports the first difference in plain words.

    python3 tools/hw/compare_traces.py specs/vectors/05e-cold-start.json ours.jsonl [--device panel]
    python3 tools/hw/compare_traces.py --show specs/vectors/05e-cold-start.json [--device stm32]     # one time line, readable
    python3 tools/hw/compare_traces.py --self-test                                                   # proves that faults are found

The first trace is the reference. Ours is either the same format or JSON lines: {"t": ms, "task": "main", "call": "gpio_set_level", "gpio": 43, "level": 0}.
Exit code 0: no difference except the tolerated ones; 1: different; 2: a file cannot be used.

What is compared:
- For every task: which calls, in which order, with which values, and the time since the task's call before (tolerance --ms, default 2).
- Between tasks only the order listed in the reference under "order_between_tasks". Any other order between tasks is chance and not compared.
- Differences listed in tools/hw/tolerated.json are accepted; every entry needs a reason. Nothing else is accepted silently: the tool prints how often each was used.
--device looks at one device only: panel, touch, backlight, i2c, aht20, stm32, power, watchdog, tasks, storage, network, bluetooth, update.
"""
import argparse, copy, json, os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
TOLERATED = os.path.join(HERE, 'tolerated.json')
PIN = {1: 'panel', 43: 'panel', 10: 'touch', 38: 'touch', 46: 'backlight', 11: 'stm32', 12: 'stm32', 13: 'stm32', 44: 'stm32', 17: 'i2c', 18: 'i2c'}
ADDRESS = {0x38: 'aht20', 0x14: 'touch', 0x5d: 'touch', 0x48: 'touch'}
START = (('uart', 'stm32'), ('ledc', 'backlight'), ('i2c', 'i2c'), ('esp_lcd', 'panel'), ('panel', 'panel'), ('register', 'panel'), ('esp_cache', 'panel'), ('esp_intr', 'panel'), ('esp_rom_gpio', 'panel'),
         ('esp_pm', 'power'), ('esp_sleep', 'power'), ('esp_deep_sleep', 'power'), ('esp_task_wdt', 'watchdog'), ('xTask', 'tasks'), ('vTaskDelete', 'tasks'), ('xQueue', 'tasks'), ('xSemaphore', 'tasks'),
         ('nvs', 'storage'), ('ble', 'bluetooth'), ('nimble', 'bluetooth'), ('esp_log_level', 'bluetooth'), ('esp_https_ota', 'update'), ('esp_ota', 'update'), ('esp_restart', 'update'), ('esp_reset', 'update'),
         ('wifi', 'network'), ('esp_wifi', 'network'), ('esp_netif', 'network'), ('esp_event', 'network'), ('mdns', 'network'), ('esp_sntp', 'network'), ('httpd', 'network'), ('esp_mqtt', 'network'), ('esp_http', 'network'))
DEVICES = sorted(set(PIN.values()) | set(ADDRESS.values()) | {d for _, d in START})
class BadFile(Exception): pass
DELAYS = ('vTaskDelay', 'esp_rom_delay_us')
def devices_of(events):
    """The device of every call of one task. The first two delays after a call belong to that call's device, further ones to none: they are a waiting loop."""
    device = None; delays = 0
    for e in events:
        if e['call'] in DELAYS: delays += 1
        else: device = device_of(e); delays = 0
        yield device if delays < 3 else 'other', e
def device_of(e):
    a = e['args']; c = e['call']
    if c.startswith('gpio') and a.get('gpio') in PIN: return PIN[a['gpio']]
    if c.startswith('i2c') and a.get('address') in ADDRESS: return ADDRESS[a['address']]
    if a.get('name') in ('stm32-tx', 'stm32-rx') and c.startswith('esp_pm'): return 'stm32'
    if c in ('heap_caps_malloc', 'malloc'): return 'panel'
    return next((d for p, d in START if c.startswith(p)), 'other')
# ---- files
def unfold(rows, t0=0):
    for r in rows:
        if r[0] == 'repeat':
            for i in range(r[1]): yield from unfold(r[3], t0 + i * r[2])
        else: yield {'t': round(t0 + r[0], 3), 'call': r[1], 'args': r[2] if len(r) > 2 else {}}
def fold(events, longest=24):
    """Writes repeated groups of calls once: ["repeat", times, period in ms, [calls]]."""
    rows = []; i = 0; n = len(events); same = lambda x, y, d: x['call'] == y['call'] and x['args'] == y['args'] and abs(y['t'] - x['t'] - d) < 0.0005
    row = lambda e: [e['t'], e['call']] + ([e['args']] if e['args'] else [])
    while i < n:
        best = (0, 0, 0)
        for k in range(1, min(longest, (n - i) // 2) + 1):
            d = events[i + k]['t'] - events[i]['t']; m = 0
            while i + m + k < n and same(events[i + m], events[i + m + k], d * 1): m += 1
            times = m // k + 1
            if times >= 3 and (times - 1) * k > best[0]: best = ((times - 1) * k, k, times)
        if best[0] >= 4:
            _, k, times = best; rows.append(['repeat', times, round(events[i + k]['t'] - events[i]['t'], 3), [row(e) for e in events[i:i + k]]]); i += k * times
        else: rows.append(row(events[i])); i += 1
    return rows
def lanes(events):
    out = {}
    for e in events: out.setdefault(e['task'], []).append({'t': e['t'], 'call': e['call'], 'args': {k: v for k, v in e.items() if k not in ('t', 'task', 'call')}})
    return out
def load(path):
    with open(path) as f: text = f.read()
    try: d = json.loads(text)
    except json.JSONDecodeError: d = None
    if isinstance(d, dict) and 'tasks' in d: d['tasks'] = {t: list(unfold(r)) for t, r in d['tasks'].items()}; return d
    try: return {'tasks': lanes([json.loads(l) for l in text.splitlines() if l.strip()])}
    except (json.JSONDecodeError, KeyError, TypeError) as e: raise BadFile(f'{path}: neither a trace file nor JSON lines ({e!r})')
def save(path, head, events, order=()):
    """One call per line, so that a change of the vector can be read in a diff."""
    j = lambda x: json.dumps(x, ensure_ascii=False)
    def rows(rs, pad): return ',\n'.join(f'{pad}["repeat", {r[1]}, {j(r[2])}, [\n{rows(r[3], pad + " ")}\n{pad}]]' if r[0] == 'repeat' else pad + j(r) for r in rs)
    with open(path, 'w') as f:
        f.write('{\n' + ''.join(f' {j(k)}: {j(v)},\n' for k, v in head.items()))
        f.write(' "order_between_tasks": [' + ','.join('\n  ' + j(o) for o in order) + ('\n ' if order else '') + '],\n "tasks": {\n')
        f.write(',\n'.join(f'  {j(t)}: [\n{rows(fold(es), "   ")}\n  ]' for t, es in lanes(events).items()) + '\n }\n}\n')
# ---- comparison
def words(e):
    a = ', '.join(f'{k}={v}' for k, v in e['args'].items()); return f'{e["call"]}({a if len(a) < 160 else a[:157] + "..."})'
class Tolerated:
    def __init__(s, entries):
        for x in entries:
            if not str(x.get('reason', '')).strip() or 'call' not in x: raise BadFile(f'tolerated.json: every entry needs a call and a reason: {x}')
        s.entries = entries; s.used = {}
    def _find(s, task, e, test):
        for i, x in enumerate(s.entries):
            if x['call'] == e['call'] and x.get('task', task) == task and e['t'] <= x.get('until_ms', e['t']) and all(e['args'].get(k) == v for k, v in x.get('where', {}).items()) and test(x):
                s.used[i] = s.used.get(i, 0) + 1; return True
        return False
    def skip(s, task, e): return s._find(task, e, lambda x: x.get('ignore') == 'call')                          # the call is left out on both sides
    def value(s, task, e, field): return s._find(task, e, lambda x: field in x.get('fields', ()))
def pick(events, device, task, tol):
    return [e for d, e in devices_of(events) if device in (None, d) and not tol.skip(task, e)]
def differs(task, a, b, tol):
    if a['call'] != b['call']: return [('call', a['call'], b['call'])]
    if a['args'] == b['args']: return []
    ks = list(a['args']) + [k for k in b['args'] if k not in a['args']]
    return [(k, a['args'].get(k), b['args'].get(k)) for k in ks if a['args'].get(k) != b['args'].get(k) and not tol.value(task, a, k)]
def compare_lane(task, A, B, tol, ms):
    """First difference of one task as (time, text), or None."""
    eq = lambda i, j: i < len(A) and j < len(B) and not differs(task, A[i], B[j], tol); before = None
    for i in range(max(len(A), len(B))):
        where = f'after {words(before)}' if before else 'at the very beginning'
        if i >= len(B): return A[i]['t'], f'our trace ends here ({where}). Missing: {words(A[i])}' + (f' and {len(A) - i - 1} more' if len(A) - i > 1 else '')
        if i >= len(A): return B[i]['t'], f'extra call at the end ({where}): {words(B[i])}' + (f' and {len(B) - i - 1} more' if len(B) - i > 1 else '')
        a, b = A[i], B[i]
        if eq(i, i):
            if i:
                want, got = a['t'] - A[i - 1]['t'], b['t'] - B[i - 1]['t']
                if abs(want - got) > ms: return a['t'], f'{words(a)} comes {got:g} ms after the call before it, the original waits {want:g} ms ({where})'
            before = a; continue
        def run(x, y):
            """How many calls in a row agree from here, at most 30."""
            n = 0
            while n < 30 and (x + n >= len(A) and y + n >= len(B) or eq(x + n, y + n)): n += 1
            return n
        guess = {'swapped': run(i + 2, i + 2) if eq(i, i + 1) and eq(i + 1, i) else -1, 'missing': run(i + 1, i) if eq(i + 1, i) else -1, 'extra': run(i, i + 1) if eq(i, i + 1) else -1,
                 'changed': run(i + 1, i + 1) if a['call'] == b['call'] else -1}
        what = max(guess, key=guess.get) if max(guess.values()) > 0 else None                                  # the explanation after which the traces agree the longest
        if what == 'swapped': return a['t'], f'two calls are swapped ({where}): the original does {words(a)} first, then {words(b)}'
        if what == 'missing': return a['t'], (f'missing delay of {a["args"].get("ms")} ms' if a['call'] == 'vTaskDelay' else f'missing call {words(a)}') + f' ({where}, before {words(b)})'
        if what == 'extra': return b['t'], f'extra call {words(b)} ({where}, before {words(a)})'
        d = differs(task, a, b, tol)
        if d[0][0] == 'call': return a['t'], f'different call ({where}): the original does {words(a)}, ours does {words(b)}'
        return a['t'], f'{a["call"]} has other values ({where}): ' + '; '.join(f'{k} is {y!r}, the original has {x!r}' for k, x, y in d)
def position(tasks, spec):
    """Time of the first call described as {"task":, "call":, more fields}."""
    return next((e['t'] for e in tasks.get(spec['task'], ()) if e['call'] == spec['call'] and all(e['args'].get(k) == v for k, v in spec.items() if k not in ('task', 'call'))), None)
def compare(ref, ours, tolerated=(), device=None, ms=2):
    """First difference of every task, sorted by time: [(time, task, text)]; and the use of the tolerated entries."""
    tol = Tolerated(list(tolerated)); out = []
    for task in list(ref['tasks']) + [t for t in ours['tasks'] if t not in ref['tasks']]:
        A = pick(ref['tasks'].get(task, []), device, task, tol); B = pick(ours['tasks'].get(task, []), device, task, tol)
        if not A and not B: continue
        if not B: out.append((A[0]['t'], task, f'this task makes no call at all; the original makes {len(A)}, first {words(A[0])}')); continue
        if not A: out.append((B[0]['t'], task, f'the original has no calls from a task of this name; ours makes {len(B)}, first {words(B[0])}')); continue
        d = compare_lane(task, A, B, tol, ms)
        if d: out.append((d[0], task, d[1]))
    for o in ref.get('order_between_tasks', ()) if device is None else ():
        x, y = position(ours['tasks'], o['first']), position(ours['tasks'], o['then'])
        if x is not None and y is not None and x > y: out.append((y, f'{o["first"]["task"]} / {o["then"]["task"]}', f'wrong order between tasks: {o["first"]["call"]} must come before {o["then"]["call"]} ({o["why"]})'))
    return sorted(out, key=lambda x: x[0]), tol
def report(diffs, tol, show_all=False):
    for i, n in sorted(tol.used.items()): print(f'tolerated {n}x: {tol.entries[i]["call"]} - {tol.entries[i]["reason"]}')
    if not diffs: print('No difference.'); return 0
    t, task, text = diffs[0]; print(f'First difference at {t:g} ms in task "{task}": {text}')
    if show_all:
        for t, task, text in diffs[1:]: print(f'  also at {t:g} ms in task "{task}": {text}')
    elif len(diffs) > 1: print(f'({len(diffs) - 1} more differ: ' + ', '.join(d[1] for d in diffs[1:]) + '; --all shows them)')
    return 1
def show(d, device):
    es = [(e['t'], task, e) for task, L in d['tasks'].items() for x, e in devices_of(L) if device in (None, x)]
    for t, task, e in sorted(es, key=lambda x: x[0]): print(f'{t:>10g}  {task:<14} {words(e)}')
# ---- self-test
def self_test():
    """Changes a small reference trace, and every vector 05e, in each way the tool must notice."""
    small = {'tasks': {'main': list(unfold([[0, 'gpio_config', {'gpio': 43, 'mode': 'output_od'}], [0, 'gpio_set_level', {'gpio': 43, 'level': 0}], [0, 'vTaskDelay', {'ms': 2}], [2, 'gpio_set_level', {'gpio': 43, 'level': 1}],
        [2, 'vTaskDelay', {'ms': 120}], [122, 'panel_command', {'cmd': 'ff', 'data': '7701000010'}], ['repeat', 3, 50, [[122, 'esp_task_wdt_reset'], [122, 'vTaskDelay', {'ms': 50}]]]])),
        'OT': list(unfold([[500, 'uart_write_bytes', {'uart': 1, 'data': 'a060'}]]))},
        'order_between_tasks': [{'first': {'task': 'main', 'call': 'panel_command'}, 'then': {'task': 'OT', 'call': 'uart_write_bytes'}, 'why': 'test'}]}
    folder = os.path.join(HERE, '../../specs/vectors'); refs = [('small example', small)]
    refs += [(f, load(os.path.join(folder, f))) for f in sorted(os.listdir(folder)) if f.startswith('05e-') and f.endswith('.json')]
    count = 0; same = lambda x, y: x['call'] == y['call'] and x['args'] == y['args']
    def expect(name, ref, change, text):
        nonlocal count
        x = {'tasks': copy.deepcopy(ref['tasks'])}; change(x['tasks']); d, _ = compare(ref, x)
        assert d and text in d[0][2], f'{name}: expected "{text}", got {d[:1]}'
        count += 1
    for name, ref in refs:
        assert compare(ref, copy.deepcopy(ref))[0] == [], f'{name}: a trace differs from itself'
        assert {t: list(unfold(fold(L))) for t, L in ref['tasks'].items()} == ref['tasks'], f'{name}: folding changes the trace'
        task, L = max(ref['tasks'].items(), key=lambda kv: len(kv[1])); n = len(L)
        find = lambda ok: next((i for i in ((n // 3 + k) % n for k in range(n)) if ok(i)), None)
        i = find(lambda i: i < n - 2 and not same(L[i], L[i + 1]) and not same(L[i], L[i + 2]) and L[i]['t'] == L[i + 1]['t'] and 'vTaskDelay' not in (L[i]['call'], L[i + 1]['call']))
        def swap(T): T[task][i], T[task][i + 1] = T[task][i + 1], T[task][i]
        if i is not None: expect(f'{name}, swapped order', ref, swap, 'swapped')
        v = find(lambda i: L[i]['call'] != 'vTaskDelay' and any(type(x) is int for x in L[i]['args'].values()))
        def value(T): a = T[task][v]['args']; k = next(k for k, x in a.items() if type(x) is int); a[k] += 1000
        if v is not None: expect(f'{name}, changed value', ref, value, 'other values')
        w = find(lambda i: L[i]['call'] == 'vTaskDelay' and i < n - 1 and L[i + 1]['call'] != 'vTaskDelay' and L[i]['args']['ms'] > 5)
        if w is not None:
            def delay(T):
                ms = T[task][w]['args']['ms']; del T[task][w]
                for e in T[task][w:]: e['t'] -= ms
            expect(f'{name}, missing delay', ref, delay, 'missing delay')
            def shorter(T):
                for e in T[task][w + 1:]: e['t'] -= 5
            expect(f'{name}, delay too short', ref, shorter, 'the original waits')
        m = find(lambda i: 0 < i < n - 3 and L[i]['call'] != 'vTaskDelay' and not any(same(L[i], L[j]) for j in (i - 1, i + 1, i + 2)) and L[i]['t'] == L[i + 1]['t'])
        if m is not None: expect(f'{name}, missing call', ref, lambda T: T[task].pop(m), 'missing call')
        x = find(lambda i: i < n - 1 and not same(L[i], L[i + 1]))
        if x is None: x = 0
        expect(f'{name}, extra call', ref, lambda T: T[task].insert(x, copy.deepcopy(T[task][x])), 'extra call')
        expect(f'{name}, call of an unknown kind', ref, lambda T: T[task].insert(x, {'t': T[task][x]['t'], 'call': 'gpio_reset_pin', 'args': {'gpio': 1}}), 'extra call gpio_reset_pin')
        expect(f'{name}, missing task', {'tasks': {task: L}}, lambda T: T.pop(task), 'no call at all')
    def late(T): T['OT'][0]['t'] = 1
    expect('small example, order between tasks', small, late, 'wrong order between tasks')
    d, tol = compare(small, {'tasks': {**small['tasks'], 'OT': [{'t': 500, 'call': 'uart_write_bytes', 'args': {'uart': 1, 'data': 'other'}}]}}, [{'call': 'uart_write_bytes', 'fields': ['data'], 'reason': 'test'}])
    assert d == [] and tol.used == {0: 1}, 'a tolerated difference is not tolerated'
    try: Tolerated([{'call': 'x', 'reason': ''}])
    except BadFile: pass
    else: raise AssertionError('entry without a reason accepted')
    print(f'Self-test passed: {count} changes found in {len(refs)} traces ({", ".join(r[0] for r in refs)}).'); return 0
def main():
    p = argparse.ArgumentParser(description='Compares two traces of hardware calls.'); p.add_argument('reference', nargs='?'); p.add_argument('ours', nargs='?')
    p.add_argument('--device', choices=DEVICES); p.add_argument('--ms', type=float, default=2, help='allowed difference of a waiting time'); p.add_argument('--all', action='store_true', help='first difference of every task')
    p.add_argument('--show', metavar='TRACE'); p.add_argument('--self-test', action='store_true'); p.add_argument('--tolerated', default=TOLERATED); a = p.parse_args()
    try:
        if a.self_test: return self_test()
        if a.show: show(load(a.show), a.device); return 0
        if not a.ours: p.print_usage(); return 2
        with open(a.tolerated) as f: entries = json.load(f)['tolerated']
        ref, ours = load(a.reference), load(a.ours); return report(*compare(ref, ours, entries, a.device, a.ms), a.all)
    except (BadFile, OSError) as e: print(e, file=sys.stderr); return 2
if __name__ == '__main__':
    try: sys.exit(main())
    except BrokenPipeError: sys.exit(0)
