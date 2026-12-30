// Head, main part, tab bar and menu of every page (spec 03e, 2, 3.1 and 5.2).
import { iconBox } from './blocks.js';
import { openDialog } from './dialog.js';
import { el, icon, pressable, setText } from './dom.js';
import { FIXES } from './fixes.js';
import { FRAME, PAGE_TITLES, PRODUCT } from './texts.js';

const BACK = { home: null, water: '/', update: '/system' }; // every other page goes back to Home
const TABS = [
  { page: 'home', address: '/', iconName: 'thermometer' },
  { page: 'water', address: '/dhw', iconName: 'droplets' },
];
const MENU = [
  { page: 'schedule', address: '/schedule', iconName: 'calendar' },
  { page: 'heating', address: '/heating', iconName: 'flame' },
  { page: 'sensor', address: '/sensor', iconName: 'thermometer' },
  { page: 'connect', address: '/connect', iconName: 'wifi' },
  { page: 'system', address: '/system', iconName: 'settings' },
  { page: 'update', address: '/fwupdate', iconName: 'refresh-cw' },
];

function openMenu(present) {
  return openDialog({
    title: FRAME.menu,
    content: MENU.map(({ page, address, iconName }) =>
      el('a', { class: 'menu-line', href: address, 'aria-current': page === present && 'page' },
        iconBox(iconName), el('span', { class: 'grow', text: PAGE_TITLES[page] }), icon('chevron-right', 16))),
  });
}

function tabBar(page) {
  const marked = TABS.some(tab => tab.page === page) ? page : 'menu';
  const contents = (iconName, text) => [icon(iconName, 22), el('span', { text })];
  const bar = el('div', { class: 'tabs-row', role: 'tablist' },
    TABS.map(tab => el('a', { class: 'tab', role: 'tab', href: tab.address, 'aria-selected': String(tab.page === marked), onkeydown: openWithSpace },
      contents(tab.iconName, PAGE_TITLES[tab.page]))),
    pressable({ class: 'tab', role: 'tab', 'aria-selected': String(marked === 'menu') }, () => openMenu(page),
      contents('menu', FRAME.menu)));
  if (!FIXES.keysOpenTabs) useKeysAsOriginal(bar);
  return el('nav', { class: 'tabs' }, bar);
}

/** A link opens with Enter only, a tab with both keys. */
function openWithSpace(event) {
  if (event.key !== ' ') return;
  event.preventDefault();
  event.currentTarget.click();
}

/** Only the marked tab can be reached, Enter does nothing, and an arrow key opens the next tab at once (B138). */
function useKeysAsOriginal(bar) {
  const tabs = [...bar.children];
  for (const tab of tabs) tab.tabIndex = tab.ariaSelected === 'true' ? 0 : -1;
  bar.addEventListener('keydown', event => {
    if (event.key === 'Tab') return;
    event.preventDefault();
    event.stopPropagation();
    const direction = { ArrowRight: 1, ArrowLeft: -1 }[event.key];
    if (direction) tabs[(tabs.indexOf(event.target) + direction + tabs.length) % tabs.length].click();
  }, { capture: true });
}

export function setWindowTitle(page) {
  document.title = `${PAGE_TITLES[page]} · ${PRODUCT}`;
}

/** Builds the frame of a page. withConnection adds the pill. Returns the main part and a function for the pill's state. */
export function buildFrame(page, { withConnection = false } = {}) {
  setWindowTitle(page);
  const pill = el('span', { class: 'connection', text: FRAME.connecting });
  const back = page in BACK ? BACK[page] : '/';
  const main = el('main');
  document.body.append(
    el('div', { class: 'column' },
      el('header', { class: 'head' },
        back && el('a', { class: 'back', href: back, 'aria-label': FRAME.back }, icon('arrow-left', 20)),
        el('h1', { class: 'head-title', text: page === 'home' ? FRAME.homeHead : PAGE_TITLES[page] }), withConnection && pill),
      main),
    tabBar(page));
  return {
    main,
    setConnection(state) {
      pill.dataset.state = state;
      setText(pill, FRAME[state]);
    },
  };
}
