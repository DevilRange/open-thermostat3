// node settings_fields.js FOLDER: what the settings pages in FOLDER/js/pages send, as JSON: [{ from, address, name, types }].
// FOLDER is a copy from sent_names.js: its settings-page.js hands the fields over here instead of drawing them. The rest is the page's own code:
// which fields there are, and what form-state.js makes of a changed value.
import { readdirSync, readFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';

const folder = resolve(process.argv[2]);

/** Stands for the browser: takes every use and gives itself back. Nothing here looks at the page. */
const SPECIAL = new Map([['then', undefined], [Symbol.toPrimitive, () => ''], [Symbol.iterator, () => [][Symbol.iterator]()]]);
const browser = new Proxy(function anything() {}, {
  get: (_, name) => (SPECIAL.has(name) ? SPECIAL.get(name) : browser), apply: () => browser, construct: () => browser, set: () => true,
});
for (const name of ['document', 'DOMParser', 'location', 'matchMedia', 'ot3Theme', 'window', 'localStorage', 'sessionStorage', 'WebSocket']) {
  Object.defineProperty(globalThis, name, { value: browser, configurable: true });
}
globalThis.fetch = () => new Promise(() => {}); // no answer ever: only the fields count here

const typeOf = value => (value === null ? 'null' : typeof value);

/** Every value of a list; of the others one that differs from what is loaded. */
function triedValues({ kind, options = [], retired = [], min = 0 }, form, name) {
  if (kind === 'choice') return [...options, ...retired].map(([value]) => value);
  if (kind === 'switch') return [!form.value(name)];
  return [kind === 'number' ? String(min + 1) : 'text'];
}

async function requestsOf(from, fields) {
  const { FormState } = await import(pathToFileURL(join(folder, 'js/form-state.js')));
  return fields.map(field => {
    const found = { from, address: undefined, name: field.name, types: new Set() };
    const form = new FormState(fields, {});
    for (const value of triedValues(field, form, field.name)) {
      form.discard();
      form.set({ [field.name]: value });
      for (const { address, body } of form.requests()) {
        found.address = address;
        found.types.add(typeOf(JSON.parse(JSON.stringify(body))[field.name]));
      }
    }
    if (!found.address) throw new Error(`${from}: a changed ${field.name} is not sent`);
    return { ...found, types: [...found.types] };
  });
}

const sent = [];
for (const file of readdirSync(join(folder, 'js/pages'))) {
  const path = join(folder, 'js/pages', file);
  if (!readFileSync(path, 'utf8').includes('buildSettingsPage(')) continue;
  const pages = [];
  globalThis.noteFields = fields => pages.push(fields);
  await import(pathToFileURL(path));
  if (pages.length !== 1) throw new Error(`${file}: ${pages.length} settings pages instead of 1`);
  sent.push(...await requestsOf(`pages/${file}`, pages[0]));
}
process.stdout.write(JSON.stringify(sent), () => process.exit());
