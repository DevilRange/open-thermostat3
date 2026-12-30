// The field for a file, used by both parts of the page "Firmware update" (docs/features/F08-update-from-file.md, 2.1).
// It stays the browser's own field and only looks different, so keys, the phone's file picker, screen readers and dropping a file work.
import { rowLabel } from './blocks.js';
import { el, setText } from './dom.js';
import { FROM_FILE } from './texts-update.js';

const isFileField = target => target instanceof HTMLInputElement && target.type === 'file';

/** A file dropped beside a field does nothing; otherwise the browser would leave the page and open it. */
function ignoreDropsBeside() {
  document.addEventListener('dragover', event => {
    if (isFileField(event.target)) return;
    event.preventDefault();
    event.dataTransfer.dropEffect = 'none';
  });
  document.addEventListener('drop', event => { if (!isFileField(event.target)) event.preventDefault(); });
}
ignoreDropsBeside();

/**
 * onChoose(file) is called for a new choice, without a file if there is none any more. refuse(text) shows what is wrong, '' takes it away.
 * forget(): the file cannot be read any more. The field is emptied, or choosing the same file again would be no change for the browser.
 */
export function fileField({ id, label, hint, onChoose }) {
  const drag = isOver => () => input.classList.toggle('dragged', isOver);
  const input = el('input', {
    class: 'field text file-box', type: 'file', accept: '.bin', id,
    onchange: () => onChoose(input.files[0]), ondragenter: drag(true), ondragleave: drag(false), ondrop: drag(false),
  });
  const problem = el('div', { class: 'row-problem', role: 'alert', hidden: true });
  function refuse(text) {
    problem.hidden = !text;
    setText(problem, text);
  }
  return {
    element: el('div', { class: 'row stacked' }, rowLabel(label, hint, id), input, problem),
    input,
    refuse,
    forget() {
      input.value = '';
      refuse(FROM_FILE.unreadable);
    },
  };
}
