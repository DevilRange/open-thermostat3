// Sign in (spec 03e, 6.9): stands alone, without head and tab bar.
import { banner, button, foot } from '../blocks.js';
import { passwordField } from '../controls.js';
import { el } from '../dom.js';
import { FIXES } from '../fixes.js';
import { setWindowTitle } from '../frame.js';
import { HttpError, sendJson } from '../net.js';
import { LOGIN } from '../texts.js';

const WRONG = 401;
const LOCKED = 429;
const LOCKED_DEFAULT_S = 60;

setWindowTitle('login');
const field = passwordField({ id: 'password', renameButton: true, autocomplete: 'current-password', onInput() {} });
field.input.required = true;
const enter = button(LOGIN.signIn, { kind: 'main' });
enter.type = 'submit';
const errorPlace = el('div', { hidden: true });
document.body.append(el('main', { class: 'login' }, el('div', { class: 'login-column' },
  el('div', { class: 'word-mark' }, LOGIN.wordMark[0], el('span', { text: LOGIN.wordMark[1] })),
  el('div', { class: 'login-intro' }, LOGIN.intro.map(text => el('div', { text }))),
  errorPlace,
  el('form', { onsubmit: signIn }, el('label', { class: 'login-label', for: 'password', text: LOGIN.password }), field.element, enter),
  foot(LOGIN.foot))));
field.input.focus();

/** In the original every refusal but 429 counts as a wrong password, also a fault of the thermostat such as 500 (B130). */
function reasonOf(error) {
  if (!(error instanceof HttpError)) return LOGIN.unreachable;
  if (error.response.status === LOCKED) return LOGIN.locked(error.response.headers.get('Retry-After') || LOCKED_DEFAULT_S);
  return error.response.status === WRONG || !FIXES.tellLoginFaults ? LOGIN.wrong : LOGIN.failed(error.message);
}

async function signIn(event) {
  event.preventDefault();
  enter.disabled = true; // after a success until the next page is there
  errorPlace.hidden = true;
  try {
    await sendJson('/login', { password: field.input.value }); // a password manager may fill the field without an event
    location.assign('/');
  } catch (error) {
    errorPlace.hidden = false;
    errorPlace.replaceChildren(banner('danger', reasonOf(error)));
    field.input.select();
    enter.disabled = false;
  }
}
