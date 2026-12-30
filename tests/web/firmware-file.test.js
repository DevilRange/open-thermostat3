// The page's own look into a firmware file (F08). Example files come from the simulated thermostat, which has the same rules.
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';
import { HEAD_BYTES, SLOT_BYTES, chipFileFault, compareWith, readThermostatFile } from '../../firmware/web/js/firmware-file.js';

const FOLDER = fileURLToPath(new URL('../../tools/web', import.meta.url));
const SCRIPT = `import json, sys; sys.path.insert(0, ${JSON.stringify(FOLDER)}); import mock_update
print(json.dumps({name: [data[:${HEAD_BYTES}].hex(), len(data)] for name, data in mock_update.example_files().items()}))`;
const FILES = JSON.parse(execFileSync('python3', ['-c', SCRIPT], { encoding: 'utf8', maxBuffer: 1e8 }));
const headOf = name => new Uint8Array(Buffer.from(FILES[name][0], 'hex'));
const read = (name, slot) => readThermostatFile(headOf(name), FILES[name][1], slot);

test('a good file tells its version, build time and build', () => {
  const wanted = { version: '1.3.0', built: '2026-12-29 18:20', build: '11'.repeat(32), isVendors: false };
  assert.deepEqual(read('good'), wanted);
  assert.deepEqual(read('padded'), wanted, 'a slot read out by USB is filled up');
  assert.equal(read('vendor').isVendors, true);
});

test('each refusal that the first 33 KB show', () => {
  for (const code of ['size', 'stm32', 'packed', 'full', 'notfw', 'chip', 'project', 'nosum']) assert.equal(read(code).code, code);
  assert.equal(read('project').project, 'smart-lamp');
  assert.equal(read('good', 20000).code, 'size', 'a smaller slot');
  assert.equal(readThermostatFile(headOf('good'), SLOT_BYTES).code, undefined, 'as large as the slot');
  for (const code of ['cut', 'damaged', 'unit']) assert.equal(read(code).code, undefined, `${code}: only the thermostat sees it`);
});

test('no length is too short to be read', () => {
  const good = headOf('good');
  for (let length = 0; length <= 400; length += 1) {
    const { code } = readThermostatFile(good.subarray(0, length), length);
    assert.equal(code, length < 288 ? 'notfw' : undefined, String(length));
    chipFileFault(good.subarray(0, length));
  }
});

test('the file of the other section', () => {
  assert.equal(chipFileFault(headOf('stm32')), null);
  assert.equal(chipFileFault(headOf('good')), 'esp32');
  for (const name of ['packed', 'notfw']) assert.equal(chipFileFault(headOf(name)), 'other');
  const words = (stack, start) => new Uint8Array(new Uint32Array([stack, start]).buffer);
  const isChip = (stack, start) => chipFileFault(words(stack, start)) === null;
  assert.deepEqual([isChip(0x20000000, 0x08000001), isChip(0x2003FFFF, 0x0801FFFF)], [true, true]);
  assert.deepEqual([isChip(0x1FFFFFFF, 0x08000001), isChip(0x20040000, 0x08000001), isChip(0x20005000, 0x08020001), isChip(0x20005000, 0x08000100)], [false, false, false, false]);
});

test('comparison with the installed version', () => {
  const compare = (version, installed, builds = ['a', 'b']) => compareWith({ version: installed, build: builds[1] }, { version, build: builds[0] });
  assert.equal(compare('1.10.0', '1.9.0'), 'newer');
  assert.equal(compare('1.9.0', '1.10.0'), 'older');
  assert.equal(compare('1.3.0-beta', '1.3.0'), 'older');
  assert.equal(compare('1.3.0', '1.3.0-beta2'), 'newer');
  assert.equal(compare('1.3.0-beta', '1.2.9'), 'newer');
  assert.equal(compare('1.3', '1.3.0'), 'unknown');
  assert.equal(compare('1.3.0-beta1', '1.3.0-beta2'), 'unknown');
  assert.equal(compare('1.3.0-4-gabcdef', '1.3.0'), 'unknown');
  for (const commit of ['1234567', '1']) assert.deepEqual([compare(commit, '0.9.0'), compare('0.9.0', commit)], ['unknown', 'unknown'], commit);
  assert.equal(compare('1.3.0', '1.3.0'), 'otherBuild');
  assert.equal(compare('1.3.0', '1.3.0', ['a', 'a']), 'same');
  assert.equal(compareWith(null, { version: '1.3.0' }), 'unknown');
  assert.equal(compareWith({ version: '3.0.0' }, { version: '3.0.0', isVendors: true }), 'vendor');
});
