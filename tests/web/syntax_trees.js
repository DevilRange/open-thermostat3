// node --expose-internals syntax_trees.js FILE ...: what node's own JavaScript parser (acorn) reads in each file, as JSON: the syntax tree with
// line and column of every part, and the comments. Lines count as well: the packed files must keep them.
import { readFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { createHash } from 'node:crypto';

const { parse } = createRequire(import.meta.url)('internal/deps/acorn/acorn/dist/acorn');

/** The place in the file moves when a comment goes; line and column (loc) do not. */
const withoutPlaces = (name, value) => (name === 'start' || name === 'end' ? (typeof value === 'number' ? undefined : value) : typeof value === 'bigint' ? `${value}n` : value);

process.stdout.write(JSON.stringify(process.argv.slice(2).map(file => {
  const comments = [];
  const tree = parse(readFileSync(file, 'utf8'), { ecmaVersion: 'latest', sourceType: 'module', locations: true, onComment: (isBlock, text) => comments.push(text) });
  const text = JSON.stringify(tree, withoutPlaces);
  return { tree: createHash('sha256').update(text).digest('hex'), size: text.length, comments };
})));
