// Heating: the section "Burner protection" (docs/features/F05-burner-protection.md, "Web page").
import { banner, openedSection, row } from './blocks.js';
import { dayTexts, eventTexts, hintText, isPaused, limitFault, nearTime, nowTexts, restFault, steadyStarts, steadyTimes } from './burner-view.js';
import { el, setText } from './dom.js';
import { endTime, toNumber } from './formats.js';
import { HouseClock } from './house-clock.js';
import { readJson, readRepeatedly } from './net.js';
import { reducedTime } from './sensor-fallback.js';
import { BURNER } from './texts-burner.js';

const PERIOD_MS = 8000;
const ANSWER_LIMIT_MS = 5000;

const now = reportRow('row report', BURNER.now);
const day = reportRow('row report', BURNER.lastHours(24));
const list = el('div', {});
const pauses = openedSection(BURNER.pauses, list);
const warning = banner('warning', '');
warning.hidden = true;
let hint = '';
let hasDay = false; // whether the thermostat tells its counts: also while the protection is off, never in a reduced start
let offTime = ''; // for how long at most a reduced start still goes without the protection (decision 68)

/** A name and a word beside each other, a sentence below over the whole width. */
function reportRow(look, name, sentence = '', word = '') {
  return el('div', { class: look }, el('span', { class: 'report-name', text: name }), el('span', { class: 'row-value', text: word }), el('span', { class: 'row-hint', text: sentence }));
}

/** Small text over the whole width of the card. */
const noteRow = text => el('div', { class: 'row' }, el('span', { class: 'row-hint', text }));

function fill(element, texts) {
  [...element.children].forEach((part, index) => setText(part, texts[index]));
}

/** There is no report while the protection is off, in a reduced start and right after switching on: then nothing is said about pauses. */
function drawReport({ now: report, day: hours, events }, timeAt, startsOf) {
  fill(now, [BURNER.now, ...(offTime ? [BURNER.off, BURNER.afterCrashes(offTime)] : nowTexts(report, timeAt))]);
  if (hours) fill(day, dayTexts(hours));
  const starts = startsOf((events ?? []).map(event => event.ago_s));
  const texts = events?.map((event, index) => eventTexts(event, starts[index]));
  const lines = texts?.length === 0 ? [[isPaused(report) ? BURNER.noOtherPauses : BURNER.noPauses]] : texts ?? []; // a pause comes into the list when it is over
  const signature = JSON.stringify(lines);
  if (list.dataset.shows !== signature) {
    list.dataset.shows = signature;
    list.replaceChildren(...lines.map(line => reportRow('pause report', ...line)));
  }
  hint = hintText(report);
  setText(warning.querySelector('.banner-text'), hint);
}

/** isHybrid: form => whether Hybrid is chosen on the page. Two sections, of which one is shown. */
export function burnerSections(isHybrid) {
  const isOn = form => form.loadedValue('burnerProt') > 0;
  const hasReport = form => isOn(form) && !offTime;
  const notes = [BURNER.allLevels, BURNER.help].map(text => () => noteRow(text));
  const extra = { isExtra: true, kind: 'number', unset: 0, min: 0 };
  return [
    {
      title: BURNER.title, when: form => !isHybrid(form),
      rows: [
        { name: 'burnerProt', isExtra: true, kind: 'choice', radio: true, options: BURNER.levels, unset: 0 },
        ...notes,
        { build: () => now, when: isOn }, { build: () => day, when: () => hasDay }, { build: () => pauses, when: hasReport },
      ],
      more: [
        { name: 'bpRest', ...extra, max: 45, whole: true, unit: 'min', rangeText: BURNER.restRange, check: value => restFault(toNumber(value)) },
        { name: 'bpLimit', ...extra, max: 0.5, step: 0.1, unit: '°C', rangeText: BURNER.limitRange, check: value => limitFault(toNumber(value)) },
      ],
    },
    { title: BURNER.title, when: isHybrid, rows: [() => row({ label: BURNER.hybrid })] },
  ];
}

/** Reads the report, and with the protection off the starts of the last 24 hours, to compare. On or off is what the thermostat has stored, not what is chosen on the page.
    The warning is there only with the section, so not with Hybrid. */
export function followBurner({ form, values, main }, isHybrid) {
  const clock = new HouseClock();
  clock.read(values.time);
  main.prepend(warning);
  let end;
  let wasOn;
  const isOn = () => form.loadedValue('burnerProt') > 0;
  const showWarning = () => { warning.hidden = !hint || isHybrid(form); };
  function start() {
    const times = [steadyTimes(clock, nearTime), steadyStarts(clock, endTime)];
    return readRepeatedly('/burner-protection', PERIOD_MS, async report => {
      const status = report.now || !isOn() ? {} : await readJson('/system-status', ANSWER_LIMIT_MS).catch(() => null);
      if (!status) return;
      const before = [hasDay, Boolean(offTime)];
      offTime = reducedTime(status);
      hasDay = Boolean(report.day);
      drawReport(report, ...times);
      if (before[0] !== hasDay || before[1] !== Boolean(offTime)) form.set({}); // other rows
      showWarning();
    });
  }
  function update() {
    if (isOn() !== wasOn) {
      wasOn = isOn();
      end?.();
      hint = '';
      end = start();
    }
    showWarning();
  }
  update();
  form.onChange(update);
}
