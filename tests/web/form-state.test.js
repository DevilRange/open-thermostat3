// Changed fields and requests of a settings page (spec 03e, 5.3).
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { FIXES } from '../../firmware/web/js/fixes.js';
import { FormState } from '../../firmware/web/js/form-state.js';

const LEVEL = { address: '/save-max-mod-level', together: ['level', 'repeat'] };
const FIELDS = [
  { name: 'chMax', kind: 'number', together: ['chMin'] },
  { name: 'chMin', kind: 'number', together: ['chMax'] },
  { name: 'kp', kind: 'number' },
  { name: 'level', kind: 'number', ...LEVEL },
  { name: 'repeat', kind: 'switch', ...LEVEL },
  { name: 'keepOn', kind: 'switch', readAs: 'keepOnRead' },
  { name: 'user', kind: 'text' },
  { name: 'secret', kind: 'password', readAs: 'hasSecret' },
  { name: 'format', kind: 'choice' },
  { name: 'kp', kind: 'number' }, // a second row of the same setting
];
const VALUES = { chMax: 0, chMin: 0, kp: 30, level: 100, repeat: true, keepOnRead: true, user: '', hasSecret: false, format: 2 };
const newForm = (values = {}) => new FormState(FIELDS, { ...VALUES, ...values });

test('loaded values are not changes', () => {
  const form = newForm();
  assert.deepEqual(form.changedNames, []);
  assert.deepEqual(form.requests(), []);
  assert.equal(form.value('kp'), '30');
  assert.equal(form.value('keepOn'), true);
  assert.equal(form.value('secret'), '');
  assert.equal(newForm({ kp: null }).value('kp'), '');
});

test('changed is what differs; a number is read first', () => {
  const form = newForm();
  form.set({ kp: '30' });
  assert.equal(form.isChanged('kp'), false);
  for (const same of ['30.0', '030', '3e1']) {
    form.set({ kp: same });
    assert.equal(form.isChanged('kp'), false, same);
  }
  for (const other of ['30.1', '', '0']) {
    form.set({ kp: other });
    assert.equal(form.isChanged('kp'), true, other);
  }
  form.set({ user: '7.0' });
  assert.equal(form.isChanged('user'), true);
  form.set({ user: '' });
  form.set({ kp: 30, repeat: false });
  assert.deepEqual(form.changedNames, ['repeat']);
});

test('one request per address, with the fields that go along, the general address first', () => {
  const form = newForm();
  form.set({ level: '60', kp: '20', chMin: '40', format: 0 });
  assert.deepEqual(form.requests(), [
    { address: '/save-config', body: { chMax: 0, chMin: 40, kp: 20, format: 0 } },
    { address: '/save-max-mod-level', body: { level: 60, repeat: true } },
  ]);
  assert.equal(JSON.stringify(form.requests()[0].body), '{"chMax":0,"chMin":40,"kp":20,"format":0}');
  const other = new FormState([{ name: 'id', kind: 'number', address: '/save-member-id' }, { name: 'kp', kind: 'number' }], { id: 1, kp: 2 });
  other.set({ id: 3 });
  assert.deepEqual(other.requests().map(({ address }) => address), ['/save-member-id']);
  other.set({ kp: 4 });
  assert.deepEqual(other.requests().map(({ address }) => address), ['/save-config', '/save-member-id'], 'a refusal of the other one does not hold it up');
});

test('a value that was never stored', () => {
  const fields = [{ name: 'floor', kind: 'number', unset: 0 }, { name: 'detect', kind: 'switch', unset: true }];
  for (const values of [{}, { floor: null, detect: null }]) {
    const form = new FormState(fields, values);
    assert.deepEqual([form.value('floor'), form.value('detect'), form.changedNames], ['0', true, []]);
  }
  assert.equal(new FormState(fields, { floor: 37, detect: false }).value('detect'), false);
});

test('kinds of values in a request; an empty number is null', () => {
  const form = newForm();
  form.set({ user: '7', keepOn: false, kp: '' });
  assert.equal(JSON.stringify(form.requests()[0].body), '{"kp":null,"keepOn":false,"user":"7"}');
});

test('discard', () => {
  const form = newForm();
  form.set({ kp: '20', secret: 'x' });
  form.discard();
  assert.deepEqual(form.changedNames, []);
  assert.equal(form.value('kp'), '30');
  assert.equal(form.value('secret'), '');
});

test('after saving the present values are the loaded ones, and a typed password is a stored one', () => {
  const form = newForm();
  assert.equal(form.hasStoredPassword('secret'), false);
  form.set({ secret: 'pass word', kp: '20' });
  assert.deepEqual(form.requests()[0].body, { kp: 20, secret: 'pass word' });
  form.accept();
  assert.deepEqual(form.changedNames, []);
  assert.equal(form.value('secret'), '');
  assert.equal(form.hasStoredPassword('secret'), true);
  form.set({ kp: '30' });
  form.discard();
  assert.equal(form.value('kp'), '20');
  assert.equal(newForm({ hasSecret: true }).hasStoredPassword('secret'), true);
});

test('listeners hear every change', () => {
  const form = newForm();
  let calls = 0;
  form.onChange(() => { calls += 1; });
  form.set({ kp: '1' });
  form.discard();
  form.accept();
  assert.equal(calls, 3);
});

test('numbers are checked before saving, only the changed ones (B92)', () => {
  const fields = [{ name: 'chMin', kind: 'number', min: 0, max: 80 }, { name: 'slope', kind: 'number' }, { name: 'user', kind: 'text' }];
  const check = changes => {
    const form = new FormState(fields, { chMin: 95, slope: -1.2, user: '' });
    form.set(changes);
    return [form.check(), ...fields.map(field => field.name).filter(name => Boolean(form.problemOf(name)))];
  };
  assert.deepEqual(check({ user: 'home' }), [true], 'the stored 95 does not stop another field');
  for (const right of ['0', '80', '12.5']) assert.deepEqual(check({ chMin: right }), [true], right);
  for (const wrong of ['', '-1', '80.1', '-', 'nan']) assert.deepEqual(check({ chMin: wrong }), [false, 'chMin'], wrong);
  assert.deepEqual(check({ slope: '-99' }), [true], 'no limits');
  assert.deepEqual(check({ slope: '' }), [false, 'slope']);
});

test('whole numbers', () => {
  const form = new FormState([{ name: 'port', kind: 'number', min: 1, max: 65535, whole: true }], { port: 1883 });
  for (const [text, right] of [['8883', true], ['8883.0', true], ['8883.5', false], ['0', false]]) {
    form.set({ port: text });
    assert.equal(form.check(), right, text);
  }
  assert.equal(form.problemOf('port'), 'Enter a whole number from 1 to 65535');
});

test('while a number is empty the loaded one counts', () => {
  const form = newForm();
  form.set({ kp: '12.5' });
  assert.equal(form.number('kp'), 12.5);
  form.set({ kp: '' });
  assert.equal(form.number('kp'), 30);
});

test('what was changed while saving stays a change (B136)', () => {
  for (const fixed of [true, false]) {
    FIXES.keepChangesWhileSaving = fixed;
    const form = newForm();
    form.set({ chMin: '40', secret: 'x' });
    const sent = form.changes();
    form.set({ kp: '12', secret: 'xy' });
    form.accept(sent);
    assert.deepEqual(form.changedNames, fixed ? ['kp', 'secret'] : [], `fix ${fixed}`);
    assert.equal(form.hasStoredPassword('secret'), true);
  }
});

test('after a save refused in part only the refused fields stay changes (B157)', () => {
  const form = newForm();
  form.set({ chMin: '95', kp: '20.04', user: 'home', format: 0, secret: 'x' });
  const sent = form.changes();
  form.set({ user: 'house' }); // typed while saving
  form.reload({ ...VALUES, kp: 20, user: 'home', format: 0, hasSecret: true, level: 80 }, sent);
  assert.deepEqual(form.changedNames, ['chMin', 'user']);
  assert.deepEqual(['chMin', 'kp', 'user', 'secret', 'level'].map(name => form.value(name)), ['95', '20', 'house', '', '80'], 'taken: as stored; not touched: as stored');
  form.discard();
  assert.deepEqual(['chMin', 'kp', 'user', 'format'].map(name => form.value(name)), ['0', '20', 'home', 0]);
  const other = newForm({ hasSecret: true });
  other.set({ secret: 'new' });
  other.reload({ ...VALUES, hasSecret: true }, other.changes());
  assert.deepEqual(other.changedNames, ['secret'], 'not known whether it was taken');
});

test('the mark of a wrong number goes with its next change', () => {
  const form = new FormState([{ name: 'chMin', kind: 'number', min: 0, max: 80 }], { chMin: 40 });
  form.set({ chMin: '95' });
  assert.equal(Boolean(form.problemOf('chMin')), false, 'not before saving is tried');
  form.check();
  assert.equal(Boolean(form.problemOf('chMin')), true);
  form.set({ chMin: '9' });
  assert.equal(Boolean(form.problemOf('chMin')), false);
  form.set({ chMin: '' });
  form.check();
  form.discard();
  assert.equal(Boolean(form.problemOf('chMin')), false);
});
