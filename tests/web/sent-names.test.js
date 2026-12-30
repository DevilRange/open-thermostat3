// "Saved" must be true: the thermostat ignores a field that it does not know and answers OK, as the original does. So every field that the page can
// send has to be one that the function behind exactly this address reads, with the type that the page sends.
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';
import { test } from 'node:test';

import { Thermostat } from './sent/known_fields.js';
import { sentBy } from './sent/sent_names.js';

const ROOT = join(import.meta.dirname, '../..');
const PAGE = join(ROOT, 'firmware/web');

/** Fields that the thermostat does not read, on purpose: 'address name': reason. None today. A field whose switch in fixes.js is off is not sent. */
const NOT_READ = {};
/** Where the text of the page does not tell the type. tests/web/browser_test*.py compare these requests as a whole. */
const TYPES = {
  '/save-schedule skd_en': 'boolean', '/save-schedule skd': 'string', '/save-schedule tz_id': 'number', '/save-schedule tz': 'string',
  '/login password': 'string', '/api/configure ssid': 'string', '/api/configure password': 'string',
};

const typesOf = ({ address, name, types }) => types.map(type => (type === '?' ? TYPES[`${address} ${name}`] ?? '?' : type));

function faultOf(sent, thermostat) {
  const { address, name } = sent;
  const known = thermostat.fieldsOf(address);
  if (!known) return 'nothing receives this address';
  if (name === null || `${address} ${name}` in NOT_READ) return null;
  if (!known.has(name)) return 'the thermostat does not know it and would still say OK';
  const wrong = typesOf(sent).filter(type => !known.get(name).has(type) && !known.get(name).has('any'));
  return wrong.length || !sent.types.length ? `sent as ${wrong.join(', ') || 'nothing'}, read as ${[...known.get(name)].join(', ')}` : null;
}

const faults = (sent, thermostat) => sent.map(each => [each, faultOf(each, thermostat)]).filter(([, fault]) => fault)
  .map(([{ from, address, name }, fault]) => `${from}: ${name ?? 'order'} to ${address}: ${fault}`);

const present = new Thermostat(ROOT);

test('the thermostat reads every field that the page can send', () => {
  const sent = sentBy(PAGE);
  assert.deepEqual(faults(sent, present), []);
  // An empty list would pass as well.
  const pages = readdirSync(join(PAGE, 'js/pages')).filter(file => readFileSync(join(PAGE, 'js/pages', file), 'utf8').includes('buildSettingsPage('));
  for (const file of pages) assert.ok(sent.some(({ from }) => from === `pages/${file}`), `no field of ${file}`);
  for (const name of ['pidKp', 'sensorFallback', 'mode', 'skd', 'c_target', 'reset', 'ssid']) assert.ok(sent.some(each => each.name === name), `${name} was not found`);
  const types = Object.keys(TYPES).filter(each => !sent.some(({ address, name, types: found }) => `${address} ${name}` === each && found.includes('?')));
  assert.deepEqual(types, [], 'TYPES has an entry that is not needed');
});

const only = (edits, thermostat = present) => faults(sentBy(PAGE, edits), thermostat);
const without = (file, line) => new Thermostat(ROOT, (text, name) => {
  if (name !== file) return text;
  assert.ok(text.includes(line), `${file} does not hold ${line}`);
  return text.replace(line, '');
});

test('it finds a wrong name, a wrong type and a wrong address', () => {
  assert.match(only([['js/pages/system.js', "{ name: 'dispDimTimeout'", "{ name: 'dispDimTimout'"]]).join(), /^pages\/system\.js: dispDimTimout to \/save-config: the thermostat does not know it[^:]*$/);
  assert.match(only([['js/pages/schedule.js', 'tz_id: zone.id', 'tzId: zone.id']]).join(), /tzId to \/save-schedule: the thermostat does not know it/);
  // The name of a backup is not the one of /save-config.
  assert.match(only([['js/pages/connect.js', "{ name: 'mqttHaStatePeriod'", "{ name: 'HaStatePeriod'"]]).join(), /HaStatePeriod to \/save-config: the thermostat does not know it/);
  assert.match(only([['js/pages/connect.js', "{ name: 'mqttUseTls', kind: 'switch' }", "{ name: 'mqttUseTls', kind: 'text' }"]]).join(), /mqttUseTls to \/save-config: sent as string, read as boolean/);
  assert.match(only([['js/pages/system.js', "address: '/save-member-id'", "address: '/save-member'"]]).join(), /memberId to \/save-member: nothing receives this address/);
  assert.match(only([['js/extras.js', '{ reset: true }', '{ reset: 1 }']]).join(), /reset to \/extras-seen: sent as number, read as boolean/);
});

test('it finds a new switch without its setting, and only while the page shows it', () => {
  const older = without('core/src/settings_config.cpp', 'Field{"sensorFallback", Id::SensorFallback},');
  assert.match(only([], older).join(), /^pages\/sensor\.js: sensorFallback to \/save-config: the thermostat does not know it[^:]*$/);
  assert.deepEqual(only([['js/fixes.js', '  sensorFallback: true,', '  sensorFallback: false,']], older), []);
});

test('a request that cannot be followed is refused, not left out', () => {
  const order = "sendJson('/algo-action', { action })";
  const refusal = edits => { try { sentBy(PAGE, edits); } catch (error) { return error.stderr; } return ''; };
  assert.match(refusal([['js/pages/algo.js', order, "sendJson('/algo-action', bodyOf(action))"]]), /algo\.js:\d+: cannot read which fields are sent here/);
  for (const change of ['order.wrong = 1', 'Object.assign(order, { wrong: 1 })']) {
    assert.match(refusal([['js/pages/algo.js', `await ${order}`, `const order = { action }; ${change}; await sendJson('/algo-action', order)`]]), /algo\.js:\d+: cannot read what this makes of order/);
  }
  assert.match(refusal([['js/pages/system.js', "sendJson('/logout', {})", "fetch('/logout', { method: 'POST', body: '{\"wrong\":1}' })"]]), /system\.js:\d+: cannot read what is sent here/);
  assert.match(refusal([['js/pages/algo.js', `await ${order}`, "const order = sendJson; await order('/algo-action', { action })"]]), /cannot read who calls sendJson here/);
  assert.match(refusal([['js/pages/schedule.js', '{ text: SCHEDULE.save, send }', '{ text: SCHEDULE.save }']]), /schedule\.js:\d+: cannot read how this form is sent/);
  assert.match(refusal([['js/pages/system.js', "await sendJson('/logout', {})", "await fetch('/logout', { method: 'PUT' })"]]), /cannot read this request/);
});
