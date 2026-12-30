// The words of burner protection: the page knows every word that core/ can send, and no other one.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';

import { BURNER } from '../../firmware/web/js/texts-burner.js';

const read = path => readFileSync(new URL(`../../${path}`, import.meta.url), 'utf8');
const hasProtection = read('core/include/ot3/settings_table.h').includes('"burnerProt"');

/** The list `name` of core/src/burner_report.cpp, without "" for nothing. */
function wordsOf(name) {
  const [, list] = new RegExp(`\\b${name} = [^{]*\\{([^}]*)\\}`).exec(read('core/src/burner_report.cpp'));
  return [...list.matchAll(/"([^"]*)"/g)].map(([, word]) => word).filter(Boolean).sort();
}

// Names that core/ still has but never sends in this version (F05, "hint").
const UNUSED = ['water limit too low', 'water not warm enough'];

test('the words of the thermostat', { skip: !hasProtection && 'core/ does not have burner protection yet' }, () => {
  const known = { kPhases: BURNER.phases, kBurnEnds: BURNER.stoppedIt, kPauseEnds: BURNER.ends, kAsideCases: BURNER.asideReasons, kHints: BURNER.hints };
  for (const [name, texts] of Object.entries(known)) assert.deepEqual(Object.keys(texts).sort(), wordsOf(name).filter(word => !UNUSED.includes(word)), name);
  // These two are compared in burner-view.js itself.
  const code = read('firmware/web/js/burner-view.js');
  assert.deepEqual([...wordsOf('kReasons'), ...wordsOf('kUntils')], ['last burn', 'low demand', 'end of rest', 'time limit']);
  for (const word of ['last burn', 'time limit']) assert.ok(code.includes(`'${word}'`), word);
});
