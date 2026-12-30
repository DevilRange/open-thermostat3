// Hot water (spec 03e, 6.2): dial and state. Reads nothing but the WebSocket.
import { foot, sectionTitle, statusCard, statusRow } from '../blocks.js';
import { Dial } from '../dial.js';
import { waterLimits } from '../dial-targets.js';
import { FIXES } from '../fixes.js';
import { NO_NUMBER, n1 } from '../formats.js';
import { buildFrame } from '../frame.js';
import { openSocket } from '../net.js';
import { FRAME, WATER } from '../texts.js';

const FIRST = { room: { limits: waterLimits({}), target: 55 } };

const known = {};
const { main, setConnection } = buildFrame('water', { withConnection: true });
const send = openSocket({
  onMessage: useMessage,
  onState(state) {
    setConnection(state);
    if (FIXES.lockDialWhileOffline) dial.update({ locked: state !== 'online' });
  },
});
const dial = new Dial({ first: FIRST, onTarget: value => send(`w_target=${value}`), onMode: mode => send(`w_mode=${mode}`) });
dial.update({ modes: ['water', 'off'] });
const temperature = statusRow(WATER.temperature, NO_NUMBER);
const state = statusRow(WATER.state, NO_NUMBER);
main.append(dial.element, sectionTitle(WATER.status), statusCard(temperature.element, state.element), foot(FRAME.foot));

function stateOf(mode, action) {
  if (mode === 'off') return [WATER.off, 'off'];
  return action === 'heating' ? [WATER.heating, 'water'] : [WATER.idle, 'idle'];
}

function useMessage(news) {
  Object.assign(known, news); // what a message leaves out stays as it was
  const { w_mode: mode, w_action: action, w_target: target, w_current: current } = known;
  dial.update({ limits: waterLimits(known), mode, action, target, current }); // a boiler fault is shown on Home only
  temperature.set(`${n1(current)}°`);
  state.set(...stateOf(mode, action));
}
