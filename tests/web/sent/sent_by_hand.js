// node --expose-internals sent_by_hand.js FOLDER: the requests that the page's code writes out itself, as JSON:
// [{ from, address, name, types }], name null for a request without fields, types with '?' where the text does not tell it.
// Read from the syntax tree of node's own parser. A request that it cannot follow is an error, not left out.
import { readdirSync, readFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { basename, dirname, join } from 'node:path';

const load = createRequire(import.meta.url);
const { parse } = load('internal/deps/acorn/acorn/dist/acorn');
const { fullAncestor } = load('internal/deps/acorn/acorn-walk/dist/walk');

const folder = process.argv[2];
const SCRIPT = /<script(?![^>]*\ssrc=)[^>]*>([\s\S]*?)<\/script>/g;
const NUMBERS = ['toNumber', 'Number', 'parseFloat'];
const files = new Map();

/** { file, tree, nodes: [[node, ancestors]] } of a file; of an HTML page its scripts, with the lines of the page. */
function read(file) {
  if (!files.has(file)) {
    const text = readFileSync(file, 'utf8');
    const code = file.endsWith('.html')
      ? [...text.matchAll(SCRIPT)].map(found => '\n'.repeat(text.slice(0, found.index).split('\n').length - 1) + found[1]).join('') : text;
    const tree = parse(code, { ecmaVersion: 'latest', sourceType: 'module', locations: true });
    const nodes = [];
    fullAncestor(tree, (node, _, ancestors) => nodes.push([node, [...ancestors]]));
    files.set(file, { file, tree, nodes, ancestors: new Map(nodes) });
  }
  return files.get(file);
}

const placeOf = ({ file }, node) => `${basename(file)}:${node.loc.start.line}`;
const cannot = (source, node, what) => { throw new Error(`${placeOf(source, node)}: cannot read ${what}. Write it so that sent_by_hand.js can follow, or teach it.`); };
const isFunction = node => /Function/.test(node.type);
const named = (node, name) => node?.type === 'Identifier' && node.name === name;

/** What the callers in the same file give for one parameter. */
function argumentsFor(source, owner, position) {
  const holder = source.ancestors.get(owner).at(-2);
  const name = owner.id?.name ?? (holder?.type === 'VariableDeclarator' ? holder.id.name : undefined);
  return source.nodes.filter(([node]) => node.type === 'CallExpression' && name && named(node.callee, name)).map(([node]) => node.arguments[position]);
}

function imported(source, name) {
  for (const { type, source: from, specifiers } of source.tree.body) {
    const found = type === 'ImportDeclaration' && specifiers.find(each => each.local.name === name);
    if (found) return { source: read(join(dirname(source.file), from.value)), name: found.imported.name };
  }
  return null;
}

const underWay = new Set();

/** Everything that an expression can stand for: [source, node], with names, choices and members followed as far as possible. */
function meanings(source, node) {
  if (underWay.has(node)) return []; // functions that call each other: the others say what is given
  underWay.add(node);
  const found = followed(source, node);
  underWay.delete(node);
  if (node.type === 'Identifier' && found.some(([, each]) => each.type === 'ObjectExpression')) refuseChanges(source, node.name);
  return found;
}

const rootOf = node => (node.type === 'MemberExpression' ? rootOf(node.object) : node);

/** A field that is added to an object after it was made would not be seen. */
function refuseChanges(source, name) {
  for (const [node] of source.nodes) {
    const changed = node.type === 'AssignmentExpression' && node.left.type === 'MemberExpression' ? node.left
      : node.type === 'CallExpression' && named(node.callee.object, 'Object') && /^(?:assign|define)/.test(node.callee.property.name) ? node.arguments[0] : null;
    if (changed && named(rootOf(changed), name)) cannot(source, node, `what this makes of ${name}, which is sent`);
  }
}

function followed(source, node) {
  const all = nodes => nodes.flatMap(each => meanings(source, each));
  if (node.type === 'ConditionalExpression') return all([node.consequent, node.alternate]);
  if (node.type === 'LogicalExpression') return all(node.operator === '&&' ? [node.right] : [node.left, node.right]);
  if (node.type === 'MemberExpression') {
    const objects = meanings(source, node.object).filter(([, each]) => each.type === 'ObjectExpression');
    const wanted = objects.flatMap(([from, { properties }]) => properties.filter(({ key }) => node.computed || key.name === node.property.name).map(({ value }) => [from, value]));
    return wanted.length ? wanted.flatMap(([from, value]) => meanings(from, value)) : [[source, node]];
  }
  if (node.type !== 'Identifier') return [[source, node]];
  for (const owner of source.ancestors.get(node).filter(isFunction).reverse()) {
    const position = owner.params.findIndex(each => named(each, node.name));
    if (position < 0) continue;
    const given = argumentsFor(source, owner, position);
    return given.length && given.every(Boolean) ? all(given) : [[source, node]];
  }
  const declared = source.nodes.filter(([each]) => each.type === 'VariableDeclarator' && named(each.id, node.name) && each.init).map(([each]) => each.init);
  if (declared.length) return all(declared);
  const other = imported(source, node.name);
  const exported = other?.source.nodes.find(([each]) => each.type === 'VariableDeclarator' && named(each.id, other.name));
  return exported ? meanings(other.source, exported[0].init) : [[source, node]];
}

function typeOf(node) {
  if (node.type === 'Literal') return node.value === null ? 'null' : typeof node.value;
  if (node.type === 'TemplateLiteral') return 'string';
  if (['ObjectExpression', 'ArrayExpression'].includes(node.type)) return 'object';
  if (node.type === 'UnaryExpression') return { '!': 'boolean', '-': 'number', '+': 'number' }[node.operator] ?? '?';
  return node.type === 'CallExpression' && NUMBERS.includes(node.callee.name ?? node.callee.property?.name) ? 'number' : '?';
}

/** The names that a sent object can have, with the types of their values: Map of name and Set. */
function collect(source, node, names = new Map()) {
  for (const [from, object] of meanings(source, node)) {
    if (object.type !== 'ObjectExpression') cannot(from, object, 'which fields are sent here');
    for (const property of object.properties) {
      if (property.type === 'SpreadElement') {
        collect(from, property.argument, names);
        continue;
      }
      if (property.computed) cannot(from, property, 'the name of this field');
      const name = property.key.name ?? property.key.value;
      names.set(name, (names.get(name) ?? new Set()).union(new Set(meanings(from, property.value).map(([, value]) => typeOf(value)))));
    }
  }
  return names;
}

const addressesOf = (source, node) => meanings(source, node)
  .map(([from, each]) => (each.type === 'Literal' ? each.value : cannot(from, each, 'the address of this request')));

const member = (object, name) => (object?.type === 'ObjectExpression' ? object.properties.find(({ key }) => key?.name === name)?.value : undefined);

/** The loop over form.requests() in settings-page.js: settings_fields.js asks the forms themselves. */
const isFromForm = (source, node) => named(node, 'body')
  && source.ancestors.get(node).some(each => each.type === 'ForOfStatement' && each.right.callee?.property?.name === 'requests');
const isInside = (source, node, name) => source.ancestors.get(node).some(each => each.type === 'FunctionDeclaration' && each.id.name === name);

/** [address, what is sent; null for a file and for nothing] of a call that sends, else null. */
function sending(source, call) {
  const [address, second] = call.arguments;
  if (named(call.callee, 'sendJson')) return isFromForm(source, second) ? null : [address, second];
  if (!named(call.callee, 'request') && !named(call.callee, 'fetch')) return null;
  if (member(second, 'method')?.value !== 'POST' || isInside(source, call, 'sendJson')) return null;
  const body = member(second, 'body');
  if (body?.callee?.property?.name === 'stringify') return [address, body.arguments[0]];
  const isWritten = ([, each]) => ['Literal', 'TemplateLiteral', 'BinaryExpression'].includes(each.type);
  if (body && meanings(source, body).some(isWritten)) cannot(source, call, 'what is sent here');
  return [address, null];
}

/** Everything that would send without being seen here. */
function refuseUnseen(source) {
  for (const [node, ancestors] of source.nodes) {
    const parent = ancestors.at(-2);
    if (named(node, 'sendJson') && !['ImportSpecifier', 'FunctionDeclaration'].includes(parent.type) && parent.callee !== node) cannot(source, node, 'who calls sendJson here');
    const isKnown = () => node.value.value === 'POST' && ['request', 'fetch'].includes(ancestors.at(-3)?.callee?.name);
    if (node.type === 'Property' && node.key.name === 'method' && !isKnown()) cannot(source, node, 'this request');
    // Without a function of its own it would send the form's fields as they are, and only those of buildSettingsPage() are asked for.
    if (node.type === 'CallExpression' && named(node.callee, 'saveBar') && !member(node.arguments[1], 'send')) cannot(source, node, 'how this form is sent');
    if (named(node, 'XMLHttpRequest') || named(node, 'sendBeacon')) cannot(source, node, 'this request');
  }
}

const entries = (from, addresses, names) => addresses.flatMap(address => (names.size
  ? [...names].map(([name, types]) => ({ from, address, name, types: [...types] })) : [{ from, address, name: null, types: [] }]));

/** Texts for the WebSocket, `name=value`, through the function that openSocket() gives. */
function socketTexts(source) {
  const senders = source.nodes.filter(([node]) => node.type === 'VariableDeclarator' && named(node.init?.callee, 'openSocket')).map(([node]) => node.id.name);
  return source.nodes.filter(([node]) => node.type === 'CallExpression' && senders.includes(node.callee.name)).map(([node]) => {
    const name = /^(\w+)=$/.exec(node.arguments[0].quasis?.[0].value.cooked)?.[1] ?? cannot(source, node, 'what is sent to the WebSocket');
    return { from: placeOf(source, node), address: '/ws', name, types: ['string'] };
  });
}

/** Names behind the address of a file: '/fw-upload?removeExtras=1'. */
const inAddresses = source => source.nodes.map(([node]) => [node, node.type === 'Literal' && /^(\/[\w-]+)\?(\w+)=/.exec(node.value)]).filter(([, found]) => found)
  .map(([node, [, address, name]]) => ({ from: placeOf(source, node), address, name, types: ['string'] }));

function sentBy(file) {
  const source = read(file);
  refuseUnseen(source);
  const calls = source.nodes.filter(([node]) => node.type === 'CallExpression').flatMap(([call]) => {
    const found = sending(source, call);
    if (!found?.[1]) return [];
    return entries(placeOf(source, call), addressesOf(source, found[0]), collect(source, found[1]));
  });
  return [...calls, ...socketTexts(source), ...inAddresses(source)];
}

const names = readdirSync(folder, { recursive: true }).filter(name => /\.(js|html)$/.test(name));
process.stdout.write(JSON.stringify(names.flatMap(name => sentBy(join(folder, name)))));
