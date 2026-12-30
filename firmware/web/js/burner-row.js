// Home: the row that is only there while the burner protection holds heating back (docs/features/F05-burner-protection.md). Loaded with its first report.
import { linkRow } from './blocks.js';
import { nearTime, pauseLine, steadyTimes } from './burner-view.js';
import { el, setText } from './dom.js';

/** show(report): `burnerProtectionNow` of /system-status; missing while the protection is off. */
export function burnerRow(clock) {
  const link = linkRow({ label: '', hint: ' ', href: '/heating', iconName: 'clock', tone: 'heat' });
  const element = el('div', { class: 'card link-card', hidden: true }, link);
  let timeAt;
  let timer;
  function show(report) {
    clearTimeout(timer);
    if (element.hidden) timeAt = steadyTimes(clock, nearTime); // another pause, other times
    const line = pauseLine(report, timeAt);
    element.hidden = !line;
    if (!line) return;
    setText(link.querySelector('.row-label > span'), line.label);
    setText(link.querySelector('.row-hint'), line.hint);
    timer = setTimeout(() => { element.hidden = true; }, report.until_left_s * 1000); // over, also without a new answer
  }
  return { element, show };
}
