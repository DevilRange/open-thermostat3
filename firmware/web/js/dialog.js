// Dialogs (spec 03e, 3.2 "Dialog", 5.3 help and questions).
import { button } from './blocks.js';
import { el, icon } from './dom.js';
import { FRAME } from './texts.js';

let count = 0;

/**
 * Opens a dialog. content: elements; buttons: function that gets `close` and returns the buttons.
 * close(answer) ends it. Returns a promise of that answer; undefined if it was closed with x, Esc or a click outside.
 */
export function openDialog({ title, content, buttons }) {
  return new Promise(resolve => {
    count += 1;
    const titleId = `dialog-title-${count}`;
    let answer;
    const close = value => {
      answer = value;
      dialog.close();
    };
    const row = buttons?.(close);
    const dialog = el('dialog', { class: 'dialog', 'aria-labelledby': titleId },
      el('div', { class: 'dialog-head' },
        el('h2', { class: 'dialog-title', id: titleId, text: title }),
        el('button', { class: 'dialog-close', type: 'button', 'aria-label': FRAME.close, onclick: () => close() }, icon('x', 20))),
      el('div', { class: row ? 'dialog-body with-buttons' : 'dialog-body' }, content),
      row && el('div', { class: 'dialog-buttons' }, row));
    dialog.addEventListener('click', event => {
      if (event.target === dialog) close(); // its contents cover it completely, so this is a click beside it
    });
    dialog.addEventListener('close', () => {
      dialog.remove();
      resolve(answer);
    });
    document.body.append(dialog);
    dialog.showModal();
  });
}

export function showHelp(title, text) {
  return openDialog({ title, content: el('p', { class: 'dialog-text', text }) });
}

/** For a button whose question needs an answer of the thermostat first: a second press meanwhile does nothing. */
export function oneAtATime(run) {
  let isRunning = false;
  return async () => {
    if (isRunning) return;
    isRunning = true;
    try {
      await run();
    } finally {
      isRunning = false;
    }
  };
}

/** Question before an action. more: elements below the text. Resolves to true only if the action's button was pressed. */
export async function ask({ title, text, action, more = [] }) {
  const answer = await openDialog({
    title,
    content: [el('p', { class: 'dialog-text', text }), ...more.filter(Boolean)],
    buttons: close => [
      button(FRAME.cancel, { kind: 'second', onclick: () => close(false) }),
      button(action, { kind: 'danger', onclick: () => close(true) }),
    ],
  });
  return answer === true;
}
