// The icons of the page are the unaltered ones of third_party/.
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import { test } from 'node:test';
import { ICONS } from '../../firmware/web/js/icons.js';

const ROOT = new URL('../../third_party/', import.meta.url);
const VERSION_IN_NAME = /-\d+\.\d+\.\d+$/;
// The same strokes as in the source, joined into one path: only so they are drawn as in the original page.
const JOINED = { x: 'path d="M18 6 6 18M6 6l12 12"', info: 'circle cx="12" cy="12" r="10"\npath d="M12 16v-4M12 8h.01"' };

/** The shapes of an SVG text, one per line, without differences in notation. */
function shapes(text) {
  const found = text.matchAll(/<(path|line|circle|rect|polyline|polygon|ellipse)\s([^>]*?)\s*\/?>/g);
  return [...found].map(([, tag, attributes]) => `${tag} ${attributes.replace(/\s+/g, ' ')}`).join('\n');
}

test('every icon equals its source, and every source is used', () => {
  const sources = new Map();
  for (const set of ['feather', 'lucide']) {
    for (const file of readdirSync(new URL(`${set}/icons/`, ROOT))) {
      sources.set(file.replace('.svg', '').replace(VERSION_IN_NAME, ''), readFileSync(new URL(`${set}/icons/${file}`, ROOT), 'utf8'));
    }
  }
  assert.deepEqual(Object.keys(ICONS).sort(), [...sources.keys()].sort());
  for (const [name, drawing] of Object.entries(ICONS)) {
    assert.ok(shapes(drawing), name);
    assert.equal(shapes(drawing), JOINED[name] ?? shapes(sources.get(name)), name);
  }
});

test('the tab picture is the one of Basil in another colour', () => {
  const ours = readFileSync(new URL('../firmware/web/img/icon.svg', ROOT), 'utf8');
  const source = readFileSync(new URL('basil/processor-solid.svg', ROOT), 'utf8').replaceAll('currentColor', '#219BD9');
  assert.equal(shapes(ours), shapes(source));
});
