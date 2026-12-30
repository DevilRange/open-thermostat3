// Everything that the page sends, from the page's own code: the fields of the settings pages (settings_fields.js) and the requests that are written
// out in the code (sent_by_hand.js). Each runs in a process of its own on a copy of the page.
import { execFileSync } from 'node:child_process';
import { cpSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

const HERE = import.meta.dirname;
/** The place in settings-page.js where all fields of a page are known and nothing is drawn yet. */
const NOTES_FIELDS = ['js/settings-page.js', '  const { main } = buildFrame(page);\n', '  noteFields(fieldsOf(sections));\n  return null;\n  const { main } = buildFrame(page);\n'];

function edit(folder, [file, before, after]) {
  const path = join(folder, file);
  const text = readFileSync(path, 'utf8');
  if (text.split(before).length !== 2) throw new Error(`${file} does not hold exactly once: ${before.trim()}`);
  writeFileSync(path, text.replace(before, () => after));
}

const ask = (options, program, folder) => JSON.parse(execFileSync(process.execPath, [...options, join(HERE, program), folder], { encoding: 'utf8', stdio: 'pipe' }));

/** [{ from, address, name, types }]. edits: [[file, before, after], ...] to put a fault in, for the tests of this check. */
export function sentBy(page, edits = []) {
  const folder = mkdtempSync(join(tmpdir(), 'ot3-sent-'));
  try {
    cpSync(page, folder, { recursive: true });
    for (const each of [...edits, NOTES_FIELDS]) edit(folder, each);
    return [...ask([], 'settings_fields.js', folder), ...ask(['--expose-internals', '--no-warnings'], 'sent_by_hand.js', folder)];
  } finally {
    rmSync(folder, { recursive: true });
  }
}
