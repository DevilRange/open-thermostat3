// Requests, repeated reads and the WebSocket (spec 03e, 5.1).
import { FIXES } from './fixes.js';

const RECONNECT_MS = 5000;
const SILENT_MS = 12000; // messages come every 5 s
const LOGIN_PAGE = '/login';
const UNAUTHORIZED = 401;

/** An answer outside 200 to 299. The message is what the pages show. */
export class HttpError extends Error {
  constructor(response) {
    super(`HTTP ${response.status}`);
    this.response = response;
  }
}

/** Asks and returns the answer. Without a login the browser goes to the login page and the caller never continues. */
export async function request(address, options = {}) {
  const response = await fetch(address, options);
  if (response.status === UNAUTHORIZED && location.pathname !== LOGIN_PAGE) {
    location.assign(LOGIN_PAGE);
    return new Promise(() => {});
  }
  if (!response.ok) throw new HttpError(response);
  return response;
}

/** Reads JSON. limitMs: give up after this time. */
export async function readJson(address, limitMs) {
  const signal = limitMs ? AbortSignal.timeout(limitMs) : undefined;
  const response = await request(address, { headers: { Accept: 'application/json' }, signal });
  return response.json();
}

export function sendJson(address, data) {
  return request(address, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(data) });
}

/** Whether the thermostat answers again, whatever it says. */
export async function isAnswering(address, limitMs) {
  try {
    await request(address, { signal: AbortSignal.timeout(limitMs) });
    return true;
  } catch (error) {
    return error instanceof HttpError;
  }
}

/** A refusal as ours gives it: { error: code, text }. Empty for the original's answers and without one. */
export async function refusalOf(error) {
  try {
    return await error.response.clone().json();
  } catch {
    return {};
  }
}

/** What the thermostat says about a refusal in its answer, else the message of the error. */
export async function reasonOf(error) {
  const ours = (await refusalOf(error)).text;
  if (ours) return ours;
  const text = error instanceof HttpError && await error.response.text().catch(() => '');
  return text || error.message;
}

/**
 * Reads an address again and again, periodMs after the last answer or error. Errors are silent: the old values stay. use(answer) may be async; the next period begins when it is done.
 * Stops while the tab is hidden and starts at once when it comes back. Returns a function that ends it.
 */
export function readRepeatedly(address, periodMs, use) {
  let timer;
  let round = 0;
  let ended = false;
  // An older round, overtaken by the return to the tab, must not go on beside the new one: the loops would add up (B100). In the original they do, and a hidden tab does not stop the timer.
  const goesOn = mine => !ended && (mine === round || !FIXES.onePollLoop);

  async function read() {
    if (ended) return;
    if (FIXES.onePollLoop) clearTimeout(timer);
    round += 1;
    const mine = round;
    try {
      const answer = await readJson(address);
      if (goesOn(mine)) await use(answer);
    } catch {
      // The next round tries again.
    }
    if (goesOn(mine) && !document.hidden) timer = setTimeout(read, periodMs);
  }

  function follow() {
    if (!document.hidden) read();
    else if (FIXES.onePollLoop) {
      clearTimeout(timer);
      round += 1;
    }
  }

  document.addEventListener('visibilitychange', follow);
  read();
  return () => {
    document.removeEventListener('visibilitychange', follow);
    clearTimeout(timer);
    ended = true;
  };
}

/**
 * Keeps a WebSocket open. onMessage gets each JSON object, onState 'online' or 'offline'.
 * Returns a function that sends a text. Without a connection it does nothing; the original keeps the text and sends it later (B91).
 */
export function openSocket({ onMessage, onState }) {
  const waiting = [];
  let socket;
  let timer;
  let silence;
  let heardAt; // by the clock, which goes on while the phone sleeps

  function hear() {
    clearTimeout(silence);
    heardAt = Date.now();
    if (FIXES.noticeSilence) silence = setTimeout(lose, SILENT_MS);
  }

  /** Nobody closes the connection of a thermostat without power: 12 s without a message are a loss (B129). */
  function lose() {
    onState('offline');
    connect();
  }

  function receive(event) {
    hear();
    let message;
    try {
      message = JSON.parse(event.data);
    } catch {
      return; // the thermostat also sends back what it was sent, and that is not JSON
    }
    if (message && typeof message === 'object') onMessage(message);
  }

  function connect() {
    clearTimeout(timer);
    clearTimeout(silence);
    const before = socket;
    const mine = new WebSocket(`${location.protocol === 'https:' ? 'wss' : 'ws'}://${location.host}/ws`);
    socket = mine;
    before?.close(); // from now on nobody listens to it
    if (FIXES.noticeSilence) timer = setTimeout(connect, RECONNECT_MS); // without an answer the browser would try for minutes
    const whileMine = use => event => { if (mine === socket) use(event); };
    mine.addEventListener('open', whileMine(() => {
      clearTimeout(timer);
      hear();
      onState('online');
      for (const text of waiting.splice(0)) mine.send(text);
    }));
    mine.addEventListener('message', whileMine(receive));
    mine.addEventListener('close', whileMine(() => {
      clearTimeout(timer);
      clearTimeout(silence);
      onState('offline');
      timer = setTimeout(connect, RECONNECT_MS);
    }));
  }

  document.addEventListener('visibilitychange', () => {
    if (document.hidden) return;
    if (socket.readyState === WebSocket.CLOSED) connect();
    else if (FIXES.noticeSilence && socket.readyState === WebSocket.OPEN && Date.now() - heardAt > SILENT_MS) lose();
  });
  connect();
  return text => {
    if (socket.readyState === WebSocket.OPEN) socket.send(text);
    else if (!FIXES.lockDialWhileOffline) waiting.push(text);
  };
}
