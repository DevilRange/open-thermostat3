// What the thermostat reads from a request: read from the C++ code of the function that gets the request (firmware/components/network/requests/
// routes.cpp) and of all functions that it calls. A place that this cannot follow is an error, so that a new way of reading a field is noticed.
import { readdirSync, readFileSync } from 'node:fs';
import { join, relative } from 'node:path';

const FOLDERS = ['core/src', 'core/include/ot3', 'firmware/components/network', 'firmware/components/update', 'firmware/components/app/src'];
/** Requests that do not stand in a table with their function. */
const FIRST_FUNCTION = { '/login': 'log_in', '/api/configure': 'read_credentials', '/ws': 'take_live_message' };
/** What the functions that read a value take as JSON. */
const READERS = {
  flag_of: 'boolean', whole_of: 'number', number_of: 'number', any_number_of: 'number', number_in_text: 'string', decode_text: 'string', text_equals: 'string', write_compact: 'any',
};
const KEYWORDS = ['if', 'for', 'while', 'switch', 'return', 'sizeof', 'catch'];
const NO_FUNCTION_BEFORE = /(?:\.|->|\breturn|=)\s*$/;

/** Without comments. Texts stay, but those that would mislead the search for brackets and quotes are emptied. */
const withoutComments = text => text.replace(/R"\([\s\S]*?\)"|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])+'|\/\/[^\n]*|\/\*[\s\S]*?\*\//g, part => {
  if (part.startsWith('/')) return ' ';
  return /^"[^\\()[\]{}]*"$/.test(part) ? part : '""';
});

/** The place after the bracket that closes the one at `start`. */
function endOf(text, start) {
  let depth = 0;
  for (let place = start; place < text.length; place += 1) {
    if (text[place] === '"') place = text.indexOf('"', place + 1);
    else if ('([{'.includes(text[place])) depth += 1;
    else if (')]}'.includes(text[place])) depth -= 1;
    if (depth === 0) return place + 1;
  }
  throw new Error('a bracket that is not closed');
}

/** The parts between the commas of a list, without those in brackets. */
function partsOf(list) {
  const parts = [''];
  for (let place = 0; place < list.length; place += 1) {
    const end = '"([{'.includes(list[place]) ? (list[place] === '"' ? list.indexOf('"', place + 1) + 1 : endOf(list, place)) : place + 1;
    if (list[place] === ',') parts.push('');
    else parts[parts.length - 1] += list.slice(place, end);
    place = end - 1;
  }
  return parts.map(part => part.trim()).filter(Boolean);
}

/** Every `name(...)`: { name, args, start, end }. */
function callsIn(text) {
  return [...text.matchAll(/\b(\w+)\s*\(/g)].filter(([, name]) => !KEYWORDS.includes(name)).map(found => {
    const open = found.index + found[0].length - 1;
    const end = endOf(text, open);
    return { name: found[1], args: partsOf(text.slice(open + 1, end - 1)), start: found.index, end };
  });
}

function functionsIn(file, text) {
  return callsIn(text).flatMap(({ name, args, start, end }) => {
    const body = /^\s*(?:const\s*)?(?:noexcept\s*)?\{/.exec(text.slice(end, end + 40));
    if (!body || NO_FUNCTION_BEFORE.test(text.slice(Math.max(0, start - 20), start))) return [];
    const open = end + body[0].length - 1;
    return [{ file, name, parameters: args.map(each => /(\w+)\s*(?:=.*)?$/.exec(each)?.[1]), body: text.slice(open + 1, endOf(text, open) - 1) }];
  });
}

const typeOfStandard = text => (/^(?:true|false)$/.test(text) ? 'boolean' : text.startsWith('"') ? 'string' : 'number');

export class Thermostat {
  #texts = new Map();
  #functions = [];
  #settings = new Map(); // type of each setting
  #first = new Map(Object.entries(FIRST_FUNCTION));
  #fields = new Map(); // of each address that was asked for

  /** change(text, file): for the tests of this check, another text for a file. */
  constructor(root, change = text => text) {
    for (const folder of FOLDERS) {
      for (const name of readdirSync(join(root, folder), { recursive: true }).filter(each => /\.(?:cpp|h)$/.test(each))) {
        const file = relative(root, join(root, folder, name));
        this.#texts.set(file, withoutComments(change(readFileSync(join(root, file), 'utf8'), file)));
      }
    }
    for (const [file, text] of this.#texts) {
      if (file.endsWith('.cpp')) this.#functions.push(...functionsIn(file, text));
      for (const [, address, handler] of text.matchAll(/\{Method::Post, "([^"]+)", (\w+)/g)) {
        if (!(address in FIRST_FUNCTION)) this.#first.set(address, handler);
      }
      for (const [, address, handler] of text.matchAll(/\.is_post = true, \.path = "([^"]+)", \.handler = answer<&\w+::(\w+)>/g)) this.#first.set(address, handler);
    }
    for (const { id, standard } of this.#entries('kTable')) this.#settings.set(id, typeOfStandard(standard));
  }

  /** Map of name and Set of types that are read from a request to this address; undefined if nothing receives it. */
  fieldsOf(address) {
    if (this.#first.has(address) && !this.#fields.has(address)) this.#fields.set(address, this.#read(address, this.#first.get(address)));
    return this.#fields.get(address);
  }

  #read(address, name) {
    if (name === 'nullptr') return new Map(); // answered without a look into the body
    const starts = this.#functions.filter(each => each.name === name);
    if (!starts.length) throw new Error(`${address}: no function ${name}`);
    const found = new Map();
    const seen = new Set();
    for (const each of starts) this.#visit(each, new Map(), found, seen);
    return found;
  }

  /** The rows of a table: { name, id, standard }. */
  #entries(table, file) {
    const files = [file, ...this.#texts.keys()].filter(Boolean);
    for (const each of files) {
      const start = new RegExp(`\\b${table} = (?:std::to_array<\\w+>\\()?\\{`).exec(this.#texts.get(each));
      if (!start) continue;
      const open = start.index + start[0].length - 1;
      const rows = this.#texts.get(each).slice(open, endOf(this.#texts.get(each), open));
      return [...rows.matchAll(/\{(?:"(\w+)", )?Id::(\w+)(?:, "(\w+)", ((?:"[^"]*"|[^}])+))?|\{"(\w+)", Id::(\w+)/g)]
        .map(([, before, id, after, standard]) => ({ name: before ?? after, id, standard }));
    }
    throw new Error(`no table ${table}`);
  }

  #definitions(name, file) {
    const all = this.#functions.filter(each => each.name === name);
    const here = all.filter(each => each.file === file);
    return here.length ? here : all;
  }

  /** given: the texts that the caller gives for parameters. */
  #visit(present, given, found, seen) {
    const mark = [present.file, present.name, present.parameters, ...given.values()].join('|');
    if (seen.has(mark)) return;
    seen.add(mark);
    const textOf = part => /^"(\w+)"$/.exec(part)?.[1] ?? given.get(part);
    const note = (name, types) => found.set(name, (found.get(name) ?? new Set()).union(types));
    for (const [, name] of present.body.matchAll(/\bname == "(\w+)"/g)) if (present.name === FIRST_FUNCTION['/ws']) note(name, new Set(['string']));
    for (const call of callsIn(present.body)) {
      if (call.name === 'httpd_query_key_value') note(textOf(call.args[1]), new Set(['string'])); // behind the address, after "?"
      if (call.name === 'find_member') {
        if (/\bkStored\b/.test(call.args[0])) continue; // reads what is stored, not the request
        const wanted = call.args[1];
        if (textOf(wanted)) note(textOf(wanted), this.#typesAt(present, call));
        else for (const { name, id } of this.#loopedRows(present, wanted)) note(name, new Set([this.#typeOfSetting(id)]));
        continue;
      }
      if (/(?:\.|->)\s*$/.test(present.body.slice(0, call.start))) continue;
      for (const next of this.#definitions(call.name, present.file)) {
        const texts = next.parameters.map((parameter, index) => [parameter, textOf(call.args[index])]).filter(([, text]) => text);
        this.#visit(next, new Map(texts), found, seen);
      }
    }
  }

  /** `field.name` in a loop over a table. */
  #loopedRows({ body, file, name }, wanted) {
    const [, row] = /^(\w+)\.(?:name|key)$/.exec(wanted) ?? [];
    const table = row && new RegExp(`for \\(const [\\w:]+& ${row} : (\\w+)\\)`).exec(body)?.[1];
    if (!table) throw new Error(`${file}, ${name}(): cannot read which field "${wanted}" is. Teach known_fields.js.`);
    return this.#entries(table, file);
  }

  #typeOfSetting(id) {
    if (!this.#settings.has(id)) throw new Error(`no setting ${id} in the table`);
    return this.#settings.get(id);
  }

  /** What is done with the value that stands at this place: given to a function, or kept in a variable. */
  #typesAt(present, { start }) {
    const before = present.body.slice(0, start);
    const variable = /\bJsonValue (\w+) = $/.exec(before)?.[1];
    if (variable) return this.#typesOfVariable(present, variable, new Set());
    const around = callsIn(present.body).filter(each => each.start < start && each.end > start && each.name !== 'find_member').at(-1);
    return around ? this.#typesFor(present, around, around.args.findIndex(each => each.includes('find_member(')), new Set()) : new Set();
  }

  #typesOfVariable(present, variable, seen) {
    const mark = [present.file, present.name, variable].join('|');
    if (seen.has(mark)) return new Set();
    seen.add(mark);
    let types = new Set();
    if (new RegExp(`\\b${variable}\\.type [!=]= JsonValue::Type::Text`).test(present.body)) types.add('string');
    for (const call of callsIn(present.body)) {
      const position = call.args.findIndex(each => each === variable || each === `${variable}.raw`);
      if (position >= 0) types = types.union(this.#typesFor(present, call, position, seen));
    }
    return types;
  }

  #typesFor(present, { name, args }, position, seen) {
    if (READERS[name]) return new Set([READERS[name]]);
    const id = args.map(each => /^Id::(\w+)$/.exec(each)?.[1]).find(Boolean);
    if (id && ['take_value', 'read_value'].includes(name)) return new Set([this.#typeOfSetting(id)]);
    let types = new Set();
    for (const next of this.#definitions(name, present.file)) {
      if (next.parameters[position]) types = types.union(this.#typesOfVariable(next, next.parameters[position], seen));
    }
    return types;
  }
}
