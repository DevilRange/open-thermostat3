// Repeated reads and the WebSocket, each with the fixes on and off (off = as the original).
import assert from 'node:assert/strict';
import { afterEach, beforeEach, mock, test } from 'node:test';
import { FIXES } from '../../firmware/web/js/fixes.js';
import { openSocket, readRepeatedly } from '../../firmware/web/js/net.js';

const PERIOD_MS = 5000;
const asDelivered = { ...FIXES };
let page;
let requests; // the answers still to come: functions

class FakeSocket extends EventTarget {
  static OPEN = 1;
  static CLOSED = 3;
  static last;
  readyState = 0;
  sent = [];

  constructor() {
    super();
    FakeSocket.last = this;
  }

  become(state, event) {
    this.readyState = state;
    this.dispatchEvent(new Event(event));
  }

  send(text) {
    this.sent.push(text);
  }

  close() {
    this.closed = true;
  }
}

/** Lets everything run that waits for an answer. */
const settle = async () => { for (let i = 0; i < 20; i += 1) await Promise.resolve(); };

function showTab(visible) {
  page.hidden = !visible;
  page.dispatchEvent(new Event('visibilitychange'));
}

async function answerAll() {
  for (const answer of requests.splice(0)) answer({ ok: true, status: 200, json: async () => ({ value: 1 }) });
  await settle();
}

beforeEach(() => {
  page = Object.assign(new EventTarget(), { hidden: false });
  requests = [];
  globalThis.document = page;
  globalThis.location = { protocol: 'http:', host: 'thermostat.test', pathname: '/' };
  globalThis.WebSocket = FakeSocket;
  globalThis.fetch = () => new Promise(resolve => { requests.push(resolve); });
  mock.timers.enable({ apis: ['setTimeout', 'Date'] });
});

afterEach(() => {
  mock.timers.reset();
  Object.assign(FIXES, asDelivered);
});

async function requestsPerPeriodAfterTabChanges() {
  const end = readRepeatedly('/system-status', PERIOD_MS, () => {});
  for (let change = 0; change < 4; change += 1) {
    showTab(false);
    showTab(true);
  }
  await answerAll();
  mock.timers.tick(PERIOD_MS);
  const count = requests.length;
  end();
  return count;
}

test('repeated reads: one loop, also after quick tab changes (B100)', async () => {
  assert.equal(await requestsPerPeriodAfterTabChanges(), 1);
});

test('repeated reads as the original: tab changes during a request add loops', async () => {
  FIXES.onePollLoop = false;
  assert.ok(await requestsPerPeriodAfterTabChanges() > 1);
});

test('repeated reads as the original: a hidden tab reads once more, and the end stops every loop', async () => {
  FIXES.onePollLoop = false;
  const end = readRepeatedly('/system-status', PERIOD_MS, () => {});
  await answerAll();
  showTab(false);
  mock.timers.tick(PERIOD_MS);
  assert.equal(requests.length, 1);
  await answerAll();
  mock.timers.tick(PERIOD_MS * 3);
  assert.equal(requests.length, 0);
  showTab(true);
  await answerAll();
  showTab(false);
  showTab(true);
  await answerAll();
  end();
  mock.timers.tick(PERIOD_MS * 3);
  assert.equal(requests.length, 0);
});

test('repeated reads: the period begins when an async use is done, and its error is caught', async () => {
  let fail;
  const end = readRepeatedly('/burner-protection', PERIOD_MS, () => new Promise((resolve, reject) => { fail = reject; }));
  await answerAll();
  mock.timers.tick(PERIOD_MS * 2);
  assert.equal(requests.length, 0);
  fail(new Error('no words'));
  await settle();
  mock.timers.tick(PERIOD_MS);
  assert.equal(requests.length, 1);
  end();
});

test('repeated reads: values arrive, hidden tab and end stop them, an error does not', async () => {
  const values = [];
  const end = readRepeatedly('/system-status', PERIOD_MS, answer => values.push(answer.value));
  await answerAll();
  assert.deepEqual(values, [1]);
  mock.timers.tick(PERIOD_MS - 1);
  assert.equal(requests.length, 0);
  mock.timers.tick(1);
  assert.equal(requests.length, 1);
  requests.splice(0)[0]({ ok: false, status: 503 });
  await settle();
  mock.timers.tick(PERIOD_MS);
  assert.equal(requests.length, 1);
  showTab(false);
  await answerAll();
  mock.timers.tick(PERIOD_MS * 3);
  assert.equal(requests.length, 0);
  showTab(true);
  assert.equal(requests.length, 1);
  end();
  await answerAll();
  mock.timers.tick(PERIOD_MS * 3);
  assert.equal(requests.length, 0);
});

function sentAfterReconnect() {
  const states = [];
  const send = openSocket({ onMessage: () => {}, onState: state => states.push(state) });
  FakeSocket.last.become(FakeSocket.OPEN, 'open');
  send('c_target=20');
  assert.deepEqual(FakeSocket.last.sent, ['c_target=20']);
  FakeSocket.last.become(FakeSocket.CLOSED, 'close');
  send('c_mode=manual');
  mock.timers.tick(PERIOD_MS);
  FakeSocket.last.become(FakeSocket.OPEN, 'open');
  assert.deepEqual(states, ['online', 'offline', 'online']);
  return FakeSocket.last.sent;
}

function openedSocket() {
  const heard = { states: [], messages: [] };
  openSocket({ onMessage: message => heard.messages.push(message), onState: state => heard.states.push(state) });
  const socket = FakeSocket.last;
  socket.become(FakeSocket.OPEN, 'open');
  const say = (from, data) => from.dispatchEvent(Object.assign(new Event('message'), { data }));
  return { heard, socket, say };
}

test('12 s without a message are a loss; the old connection counts no more (B129)', () => {
  const { heard, socket, say } = openedSocket();
  mock.timers.tick(11000);
  say(socket, '{"c_mode":"heat"}');
  mock.timers.tick(11999);
  assert.deepEqual([heard.states, FakeSocket.last === socket], [['online'], true]);
  mock.timers.tick(1);
  const second = FakeSocket.last;
  assert.deepEqual([heard.states, second === socket, socket.closed], [['online', 'offline'], false, true]);
  say(socket, '{"c_mode":"off"}');
  socket.become(FakeSocket.CLOSED, 'close');
  assert.deepEqual([heard.states.length, heard.messages.length], [2, 1]);
  mock.timers.tick(PERIOD_MS);
  const third = FakeSocket.last;
  assert.notEqual(third, second, 'a new try after 5 s, although the browser has not given up the second');
  third.become(FakeSocket.OPEN, 'open');
  mock.timers.tick(PERIOD_MS * 2);
  assert.deepEqual([heard.states.at(-1), FakeSocket.last === third], ['online', true]);
});

test('back in the tab after a long time: lost at once (B129)', () => {
  const { heard, socket } = openedSocket();
  mock.timers.setTime(11000);
  showTab(true);
  assert.equal(FakeSocket.last, socket);
  Date.now = () => 12001; // the timers of a sleeping phone have not run
  showTab(true);
  assert.deepEqual([heard.states, FakeSocket.last === socket], [['online', 'offline'], false]);
});

test('as the original: a silent connection stays online', () => {
  FIXES.noticeSilence = false;
  const { heard, socket } = openedSocket();
  mock.timers.tick(60000);
  showTab(true);
  assert.deepEqual([heard.states, FakeSocket.last === socket], [['online'], true]);
});

test('nothing is kept while the connection is lost (B91)', () => {
  assert.deepEqual(sentAfterReconnect(), []);
});

test('as the original: changes without a connection are sent at the next one', () => {
  FIXES.lockDialWhileOffline = false;
  assert.deepEqual(sentAfterReconnect(), ['c_mode=manual']);
});
