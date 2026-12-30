// Short messages at the bottom of the window (spec 03e, 3.2 "Message").
import { el } from './dom.js';
import { FIXES } from './fixes.js';

const SHOWN_MS = 3000;
const ERROR_SHOWN_MS = 5000;
const MOST = 3;

let place;

function show(text, tone, shownMs) {
  if (!place) document.body.append(place = el('div', { class: `messages ${FIXES.clicksPassMessages ? '' : 'solid'}`.trim(), 'aria-live': 'polite' }));
  const message = el('div', { class: 'message', 'data-tone': tone, role: tone === 'error' ? 'alert' : 'status', text });
  place.append(message);
  while (place.children.length > MOST) place.firstElementChild.remove();
  setTimeout(() => message.remove(), shownMs);
}

export const clearMessages = () => place?.replaceChildren();
export const showInfo = text => show(text, 'info', SHOWN_MS);
export const showSuccess = text => show(text, 'success', SHOWN_MS);
export const showError = (text, shownMs = ERROR_SHOWN_MS) => show(text, 'error', shownMs);
