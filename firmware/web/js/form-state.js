// What a settings page has loaded, what the person has changed, and what has to be sent (spec 03e, 5.3).
// No access to the page: tested in tests/web.
//
// A field: { name, kind, address, together, readAs, min, max }
//   name      name in the request
//   kind      number (kept as the text typed), text, password, switch (true or false), choice (value of the option)
//   address   where it is saved
//   together  names of fields that always go along with it
//   readAs    name in the loaded values if it differs; for a password the name of "one is stored"
//   unset     for a switch or number: what counts while the thermostat sends nothing or null
//   min, max  limits of a number, for check(); whole: true for a number without a fraction; rangeText: words for a wrong one, if not all between counts
//   check     (value, form) => what is wrong with it, or null; also asked if this field has not changed
import { FIXES } from './fixes.js';
import { toNumber } from './formats.js';
import { SETTINGS } from './texts.js';

export const SAVE_ADDRESS = '/save-config';

function firstValue(field, values) {
  if (field.kind === 'password') return '';
  const value = values[field.readAs ?? field.name] ?? field.unset;
  if (field.kind === 'switch') return Boolean(value);
  if (field.kind === 'choice') return value;
  return value === undefined || value === null ? '' : String(value);
}

/** An empty or unreadable number becomes null in the JSON text, which the thermostat ignores (as the original, W04). */
function sentValue(field, value) {
  return field.kind === 'number' ? Number.parseFloat(value) : value;
}

/** An empty number, or one that its field cannot take. */
function isImpossible({ min = -Infinity, max = Infinity, whole = false }, text) {
  const number = toNumber(text);
  return !(number >= min && number <= max) || (whole && !Number.isInteger(number));
}

/** "30.0" is the same number as 30. */
const isSame = (field, one, other) => String(one) === String(other) || (field.kind === 'number' && toNumber(one) === toNumber(other));

export class FormState {
  #fields = new Map();
  #loaded = new Map();
  #present = new Map();
  #storedPasswords = new Set();
  #problems = new Map();
  #listeners = [];

  constructor(fields, values) {
    for (const field of fields) {
      this.#fields.set(field.name, field);
      this.#loaded.set(field.name, firstValue(field, values));
      if (field.kind === 'password' && values[field.readAs]) this.#storedPasswords.add(field.name);
    }
    this.#present = new Map(this.#loaded);
  }

  value(name) {
    return this.#present.get(name);
  }

  /** The value as it was loaded or last saved. */
  loadedValue(name) {
    return this.#loaded.get(name);
  }

  /** The number in a field; the loaded one while the field is empty. */
  number(name) {
    const typed = toNumber(this.#present.get(name));
    return Number.isNaN(typed) ? toNumber(this.#loaded.get(name)) : typed;
  }

  hasStoredPassword(name) {
    return this.#storedPasswords.has(name);
  }

  isChanged(name) {
    return !isSame(this.#fields.get(name), this.#present.get(name), this.#loaded.get(name));
  }

  get changedNames() {
    return [...this.#fields.keys()].filter(name => this.isChanged(name));
  }

  /**
   * Whether everything may be sent (B92). A number outside the limits that is already stored must not stop the saving of
   * another field, so only changed ones count.
   */
  check() {
    this.#problems.clear();
    for (const [name, field] of this.#fields) {
      const value = this.#present.get(name);
      const wrongNumber = FIXES.checkNumbersBeforeSending && field.kind === 'number' && this.isChanged(name) && isImpossible(field, value);
      const problem = wrongNumber ? field.rangeText ?? SETTINGS.range(field) : field.check?.(value, this);
      if (problem) this.#problems.set(name, problem);
    }
    this.#tell();
    return this.#problems.size === 0;
  }

  /** What check() has found wrong with this field, until it is changed. */
  problemOf(name) {
    return this.#problems.get(name);
  }

  get problemNames() {
    return [...this.#problems.keys()];
  }

  /** Changes several fields at once: { name: value }. */
  set(changes) {
    for (const [name, value] of Object.entries(changes)) {
      this.#present.set(name, this.#fields.get(name).kind === 'number' ? String(value) : value);
      this.#problems.delete(name);
    }
    this.#tell();
  }

  discard() {
    this.#problems.clear();
    this.#present = new Map(this.#loaded);
    this.#tell();
  }

  /** One request per address, with the changed fields and those that go along. The general address comes first: a refusal of another one must not hold it up. */
  requests() {
    const wanted = new Map([[SAVE_ADDRESS, new Set()]]);
    for (const name of this.changedNames) {
      const { address = SAVE_ADDRESS, together = [] } = this.#fields.get(name);
      if (!wanted.has(address)) wanted.set(address, new Set());
      for (const sent of [name, ...together]) wanted.get(address).add(sent);
    }
    return [...wanted].filter(([, names]) => names.size).map(([address, names]) => ({ address, body: this.#body(names) }));
  }

  /** The changed values: Map of name and value. */
  changes() {
    return new Map(this.changedNames.map(name => [name, this.#present.get(name)]));
  }

  /**
   * After saving: these values are the loaded ones from now on, and a typed password is a stored one. sent: what changes()
   * gave before the saving. A field that was changed meanwhile stays a change; the original forgets it (B136).
   */
  accept(sent = this.changes()) {
    for (const [name, value] of FIXES.keepChangesWhileSaving ? sent : this.changes()) {
      if (this.#fields.get(name).kind !== 'password') {
        this.#loaded.set(name, value);
        continue;
      }
      this.#storedPasswords.add(name);
      if (this.#present.get(name) === value) this.#present.set(name, '');
    }
    this.#tell();
  }

  /**
   * After a save that was refused in part (decision 53). values: read again; sent: what changes() gave before the saving.
   * A sent field whose stored value has changed was taken and shows what is stored; the refused ones stay changes.
   * The thermostat does not tell whether a new password has replaced a stored one, so that one stays typed.
   */
  reload(values, sent) {
    for (const [name, field] of this.#fields) {
      const isAsSent = this.#present.get(name) === sent.get(name);
      if (field.kind === 'password') {
        const isFirst = Boolean(values[field.readAs]) && !this.#storedPasswords.has(name);
        if (isFirst) this.#storedPasswords.add(name);
        if (isFirst && isAsSent) this.#present.set(name, '');
        continue;
      }
      const stored = firstValue(field, values);
      const wasTaken = isAsSent && !isSame(field, stored, this.#loaded.get(name));
      if (wasTaken || !this.isChanged(name)) this.#present.set(name, stored);
      this.#loaded.set(name, stored);
    }
    this.#tell();
  }

  onChange(listener) {
    this.#listeners.push(listener);
  }

  #body(names) {
    const fields = [...this.#fields.values()].filter(field => names.has(field.name));
    return Object.fromEntries(fields.map(field => [field.name, sentValue(field, this.#present.get(field.name))]));
  }

  #tell() {
    for (const listener of this.#listeners) listener();
  }
}
