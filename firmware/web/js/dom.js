// Builds page elements. Text from outside can only become text here, never HTML (spec 03e, 9).
import { ICONS } from './icons.js';

const SVG = 'http://www.w3.org/2000/svg';
const iconTemplates = new Map();

function setProperty(element, name, value) {
  if (value === undefined || value === null || value === false) return;
  if (name === 'text') element.textContent = value;
  else if (name.startsWith('on')) element.addEventListener(name.slice(2), value);
  else element.setAttribute(name, value === true ? '' : value);
}

function fill(element, properties, children) {
  for (const [name, value] of Object.entries(properties)) setProperty(element, name, value);
  element.append(...children.flat(Infinity).filter(child => child !== undefined && child !== null && child !== false));
  return element;
}

/** An HTML element. Properties are attributes, `text`, or `on...` for events; children are elements or plain text. */
export function el(tag, properties = {}, ...children) {
  return fill(document.createElement(tag), properties, children);
}

export function svg(tag, properties = {}, ...children) {
  return fill(document.createElementNS(SVG, tag), properties, children);
}

/** An icon from icons.js in the colour of the text around it: drawn with lines, or filled without lines. */
export function icon(name, sizePx, { filled = false } = {}) {
  if (!iconTemplates.has(name)) {
    const source = `<svg xmlns="${SVG}" viewBox="0 0 24 24" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">${ICONS[name]}</svg>`;
    iconTemplates.set(name, new DOMParser().parseFromString(source, 'image/svg+xml').documentElement);
  }
  const copy = document.importNode(iconTemplates.get(name), true);
  return fill(copy, { width: sizePx, height: sizePx, fill: filled ? 'currentColor' : 'none', stroke: filled ? 'none' : 'currentColor', 'aria-hidden': 'true' }, []);
}

/** Text with marked parts, as in texts.js: ['Join ', { strong: name }, '.'] or { code: ... }. */
export function marked(parts) {
  return parts.map(part => (typeof part === 'string' ? part : Object.entries(part).map(([tag, text]) => el(tag, { text }))));
}

/** Something to press that is no button for screen readers, for example a tab. Reacts to click, Enter and Space. */
export function pressable(properties, onPress, ...children) {
  const onKey = event => {
    if (event.key !== 'Enter' && event.key !== ' ') return;
    event.preventDefault();
    onPress();
  };
  return el('div', { tabindex: '0', onclick: onPress, onkeydown: onKey, ...properties }, ...children);
}

/** Changes a text only if it is different, so that screen readers are not disturbed and a selection survives. */
export function setText(element, text) {
  if (element.textContent !== text) element.textContent = text;
}
