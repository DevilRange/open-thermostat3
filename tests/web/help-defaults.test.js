// The defaults and topics in the help texts are those of the core (B98). The help of the original names wrong ones.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
import { FIELDS } from '../../firmware/web/js/texts-fields.js';
import '../../firmware/web/js/texts-hybrid.js'; // adds its fields to FIELDS

const KEYS = { // where the name of the field is not the name under which the value is stored
  dispActBrightness: 'DispActBright', dispDimBrightness: 'DispDimBright', dispDimTimeout: 'DispDimTout', dispOffTimeout: 'DispOffTout',
  intSensorOffset: 'IntSensOffs', wiredSensorOffset: 'IntSensOffs', extSensorOffset: 'ExtSensOffs', heatOnSensorFailure: 'heatSensFail', sensorFailureSp: 'sensorFailSp',
  sensorFaultChangeThreshold: 'OwFaultThrsh', sensorFaultCountIgnore: 'OwFaultCntIgn', heatingAlgorithm: 'HeatingAlgo', constFlow: 'CurveOffset', chMax: 'chLimit',
  maxRelModLevel: 'modLevel', loopMaxRelModLevel: 'loopMaxModLvl', outsideSource: 'OutTempSrc', useFeelsLikeTemp: 'usePerceivTemp', mqttConnectionTimeout: 'mqttTimeout',
  mqttHaStatePeriod: 'HaStatePeriod', mqttUseUniqueTopics: 'mqttIdTopics', otMqttPub: 'OtMqttOut', otSerialOut: 'otPrint',
};
const WORDS = { off: false, on: true, PID: 0, Disabled: 0, Sunday: 0, Auto: 6 };

const table = readFileSync(new URL('../../core/include/ot3/settings_table.h', import.meta.url), 'utf8');
const stored = new Map([...table.matchAll(/\{Id::\w+, "(\w+)", (?:std::uint8_t\{)?([\w.-]+)/g)]
  .map(([, key, value]) => [key.toLowerCase(), value === 'true' || (value === 'false' ? false : parseFloat(value))]));

/** Kp, Ki and the PID floor have a start value beside their default, and the help names both (decision 89). */
const header = readFileSync(new URL('../../core/include/ot3/settings.h', import.meta.url), 'utf8');
const START = new Map([['pidKp', 'Kp'], ['pidKi', 'Ki'], ['pidFloor', 'FloorC']].map(([name, inCore]) => [name, Number(new RegExp(`float kStart${inCore} = ([\\d.]+)F;`).exec(header)[1])]));

test('the help names the start values of the PID and the defaults that others keep', () => {
  for (const [name, start] of START) {
    const [, first, other] = /Default: ([\d.]+) \(([\d.]+) (?:in the original and )?before 1\.1\.0\)/.exec(FIELDS[name].help);
    assert.deepEqual([Number(first), Number(other)], [start, stored.get(name.toLowerCase())], name);
  }
});

test('the help names the defaults of the core', () => {
  const named = Object.entries(FIELDS).map(([name, { help }]) => [name, /Default: ([^\s;.]+(?:\.\d+)?)/.exec(help ?? '')?.[1]]).filter(([, text]) => text);
  assert.ok(named.length > 60 && stored.size > 80, `${named.length} help texts, ${stored.size} settings`);
  for (const [name, text] of named.filter(([field]) => !START.has(field))) {
    const key = (KEYS[name] ?? name).toLowerCase();
    assert.ok(stored.has(key), `${name} is not in the core's table`);
    assert.equal(WORDS[text] ?? Number(text.replace('−', '-')), stored.get(key), name);
  }
});

test('the help names only topics that the core has', () => {
  const topics = readFileSync(new URL('../../core/src/mqtt_topics.cpp', import.meta.url), 'utf8');
  const named = Object.entries(FIELDS).flatMap(([name, { help }]) => [...(help ?? '').matchAll(/~(\/[\w/]+)/g)].map(([, topic]) => [name, topic]));
  assert.ok(named.some(([name]) => name === 'otMqttPub'));
  for (const [name, topic] of named) assert.ok(topics.includes(`"${topic}"`), `${name}: ~${topic}`);
});
