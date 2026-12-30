// The packed page is the page: only comments are missing (firmware/components/network/pack_pages.py).
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { after, test } from 'node:test';

const PAGE = 'firmware/web';
const LICENCE = /licen[cs]e|copyright|\(c\)/i;
const folder = mkdtempSync(join(tmpdir(), 'ot3-packed-'));
after(() => rmSync(folder, { recursive: true }));

/** Packs a folder and unpacks it again; returns the packer's message, '' if it took everything. */
const pack = (from, to) => spawnSync('python3', ['tests/web/packed_page.py', from, to], { encoding: 'utf8' }).stderr.trim();

/** What becomes of one file with this text, or the message why it is refused. */
function packed(text, name = 'a.js') {
  const [from, to] = ['from', 'to'].map(part => mkdtempSync(join(folder, part)));
  writeFileSync(join(from, name), text);
  return pack(from, to).replace(join(from, ''), '').replace(/^.*(?=a\.\w+, line)/, '') || readFileSync(join(to, name), 'utf8');
}

function readTrees(files) {
  const { stdout, stderr } = spawnSync(process.execPath, ['--expose-internals', 'tests/web/syntax_trees.js', ...files], { encoding: 'utf8', maxBuffer: 1 << 28 });
  assert.ok(stdout, stderr);
  return JSON.parse(stdout);
}

test('every script of the page is the same program after packing, line by line, and keeps its licences', () => {
  const sent = join(folder, 'page');
  mkdirSync(sent);
  assert.equal(pack(PAGE, sent), '');
  const names = readdirSync(PAGE, { recursive: true }).filter(name => name.endsWith('.js'));
  const [before, now] = [PAGE, sent].map(place => readTrees(names.map(name => join(place, name))));
  assert.ok(names.length > 40);
  let gone = 0;
  names.forEach((name, index) => {
    assert.ok(before[index].size > 200, name);
    assert.equal(now[index].tree, before[index].tree, name);
    const left = now[index].comments;
    assert.deepEqual(left, before[index].comments.filter(text => left.includes(text)), `${name}: no comment is new or changed`);
    for (const text of before[index].comments.filter(comment => LICENCE.test(comment))) assert.ok(left.includes(text), `${name}: ${text}`);
    gone += before[index].comments.length - left.length;
  });
  assert.ok(gone > 200, `${gone} comments are left out`);
});

test('every line about a licence is in the packed files, also in style sheets and pictures', () => {
  const sent = join(folder, 'licences');
  mkdirSync(sent);
  pack(PAGE, sent);
  const found = readdirSync(PAGE, { recursive: true, withFileTypes: true }).filter(entry => entry.isFile() && /\.(js|css|svg|html)$/.test(entry.name))
    .map(entry => join(entry.parentPath, entry.name).slice(PAGE.length + 1))
    .flatMap(name => readFileSync(join(PAGE, name), 'utf8').split('\n').filter(line => LICENCE.test(line)).map(line => [name, line]));
  assert.ok(['js/icons.js', 'js/time-zones.js', 'img/icon.svg'].every(name => found.some(([file]) => file === name)));
  for (const [name, line] of found) assert.ok(readFileSync(join(sent, name), 'utf8').split('\n').includes(line), `${name}: ${line}`);
});

test('only whole lines go, and they stay as empty lines', () => {
  assert.equal(packed('// one\nf(); // two\n  /** three\n   * four */\ng();\n'), '\nf(); // two\n\n\ng();\n');
  assert.equal(packed('a(); /* one\n// two */ b();\n'), 'a(); /* one\n// two */ b();\n', 'begins behind code, ends in the middle of a line');
  assert.equal(packed('/* one\n two */ b();\n/* c */ d();\n'), '/* one\n two */ b();\n/* c */ d();\n', 'code behind the comment');
  assert.equal(packed('// 1\r\nf();\r\n'), '\nf();\r\n');
  assert.equal(packed('/* a */\n.b { color: red; } /* c */\n  /* d\n e */\n', 'a.css'), '\n.b { color: red; } /* c */\n\n\n');
});

test('a comment about a licence stays, with the lines next to it', () => {
  const text = '// Icons by somebody,\n// MIT licence\nf();\n';
  assert.equal(packed(`// other\n\n${text}// more\n`), `\n\n${text}\n`);
  for (const line of ['/* Copyright 2020 */', '/*\n * (c) somebody\n */', '/* LICENSE: ISC */']) assert.equal(packed(`${line}\n`, 'a.css'), `${line}\n`);
});

test('what looks like a comment in a text, an address or a pattern is none', () => {
  for (const text of ["f('/* a */', \"// b\", 'https://example.org');\n", 'f(`/* a */ // b ${c} // d`);\n', "x = /[/*]\\/\\/'/.test(y);\n", 'x = a / b; y = c / d;\n',
    "if (x) /'/.test(y);\n", "x = (a + b) / 2 + 'it' / 3;\n", 'f(`${a ? `${b}` : { c: `}` }.c} //`);\n', "x++ / 2; y = '/';\n", "return_ / 2; s = '/*';\n"]) {
    assert.equal(packed(`${text}// gone\nend();\n`), `${text}\nend();\n`, text);
  }
  const styles = '.a { background: url(//example.org/*.png); content: "/*"; }\n';
  assert.equal(packed(`${styles}/* gone */\n`, 'a.css'), `${styles}\n`);
});

test('what cannot be read for certain is refused, with file and line', () => {
  for (const [text, message, name] of [
    ['f();\ng(`one\n  // two\n`);\n', 'a.js, line 3: looks like a comment, but belongs to a text'],
    ['g(`one\n/* two */`);\n', 'a.js, line 2: looks like a comment, but belongs to a text'],
    ['g(`${a\n// b\n}`);\n', 'a.js, line 2: a comment inside a text in backticks'],
    ['f();\n} /a/.test(b);\n', 'a.js, line 2: a pattern or a division? Write it in another way'],
    ['f(`a);\n', 'a.js, line 1: a text in backticks without an end'],
    ["f('a);\n// b\n';\n", 'a.js, line 1: has no end'],
    ["f('a\\\n// b');\n", 'a.js, line 1: has no end'],
    ['f();\n/* a\n', 'a.js, line 2: has no end'],
    ['x = /a\n', 'a.js, line 1: a pattern without an end'],
    ['.a {}\n/* b\n', 'a.css, line 2: has no end', 'a.css'],
    ['.a { content: "b }\n', 'a.css, line 1: has no end', 'a.css'],
  ]) assert.equal(packed(text, name), message, text);
});
