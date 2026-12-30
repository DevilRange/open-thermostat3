// Texts of the burner protection (docs/features/F05-burner-protection.md). The keys in quotes are the words of the thermostat; a word that is missing here is left out.
import { FIELDS } from './texts-fields.js';

Object.assign(FIELDS, {
  burnerProt: { label: 'Burner protection' }, // its help stands below the choice, always to be seen: BURNER.help
  bpRest: {
    label: 'Rest after a burn', hint: '0 = as the level',
    help: 'The longest rest, after a short burn. After a longer burn heating rests for less time or not at all.\nRange: 10–45 min, 0 = as the level: 20, 25 or 40 min. Default: 0.',
  },
  bpLimit: {
    label: 'Heat again when the room is too cool by', hint: '0 = 0.15 °C',
    help: 'Ends a rest at once when the room is this much below its target. Above 0.15 °C: fewer starts, but the room may get more than 0.3 °C colder than without burner protection.\nRange: 0.1–0.5 °C, 0 = 0.15 °C. Default: 0.',
  },
});

export const BURNER = {
  title: 'Burner protection', now: 'Now', pauses: 'Last pauses', noPauses: 'No pauses since the last start.', noOtherPauses: 'No other pauses since the last start.',
  levels: [
    [0, 'Off', 'As the original.'],
    [1, 'Gentle', 'Short rests.'],
    [2, 'Balanced', 'Longer rests.'],
    [3, 'Few starts', 'Longest rests.'],
  ],
  allLevels: 'In simulated homes the burner started about 10 to 30 % less often. In almost all of them the coldest hours were at most 0.3 °C cooler.',
  help: 'For gas and oil boilers; leave it off with a heat pump. After a short burn heating rests for a while, so the burner starts less often. A few homes can get up to about 0.6 °C cooler for a while, or one or two starts a day more. Compare the starts of the last 24 hours.',
  hybrid: 'Hybrid protects the burner by itself.',
  restRange: 'Enter 0, or a whole number from 10 to 45', limitRange: 'Enter 0, or a number from 0.1 to 0.5',
  phases: { resting: 'Resting', waiting: 'Waiting', ready: 'Ready', 'stepped aside': 'Not acting' },

  minutes: minutes => (minutes < 1 ? 'under 1 min' : `${minutes} min`),
  // Home
  rests: time => `Heating rests till ${time}`, waits: time => `Heating waits till ${time}`, atTheLatest: text => `${text} at the latest`,
  restHint: (reason, limit) => `Burner protection · ${reason}${limit ? `. Heats earlier below ${limit}°` : ''}`,
  lastBurn: minutes => `last burn ${minutes}`, lowDemand: 'low demand',
  waitHint: 'Burner protection · low demand, starts when more heat is needed',

  // Heating, "Now"
  since: (start, end) => `Since ${start}, until ${end}`, until: end => `Until ${end}`,
  burnReason: (minutes, by) => `Reason: the last burn lasted ${minutes}${by ? `, ${by}` : ''}.`,
  stoppedIt: { boiler: 'the boiler stopped it', thermostat: 'the thermostat stopped it' },
  demandReason: (asks, starts) => `Reason: the PID asks for ${asks} °C, heating starts at ${starts} °C.`,
  afterTheRest: (time, asks, starts) => `The rest ends at ${time}, then heating starts as soon as the PID asks for ${starts} °C (now ${asks}).`,
  earlier: limit => `Earlier${limit ? ` below ${limit} °C or` : ''} when you raise the temperature. An open tap can delay the flame.`,
  off: 'Off', afterCrashes: time => `The thermostat has crashed several times and goes without burner protection for up to ${time}; then it tries again.`,
  ready: 'Nothing is held back now.', // a rest may be running unseen in a warm room
  asideSince: time => `Since ${time} heating works as without it.`, asideUntil: (start, end) => `Since ${start}, until ${end}, heating works as without it.`, aside: 'Heating works as without it.', reason: text => `Reason: ${text}.`,
  asideReasons: {
    'heating off': 'heating is off or not controlled by the room temperature', Hybrid: 'Hybrid protects the burner by itself', calibration: 'the boiler’s lowest power is being measured', 'manual mode': 'the water temperature is set by hand',
    'no answer from the boiler': 'the boiler does not answer', 'boiler fault': 'the boiler reports a fault', 'heat pump': 'the boiler can cool, so it is a heat pump, which protects itself',
    'room temperature unknown': 'the room temperature is not known', 'built-in sensor stands in': 'the built-in sensor stands in for the chosen one', 'cold room': 'the room is below 10 °C',
    'early start': 'the schedule is warming up early', 'limits unknown': 'the water limits are not known yet', 'time jump': 'the thermostat was busy',
    'after the time limit': 'heating was held back long enough, so it is left alone for 10 minutes',
    'after the safety limit': 'heating was held back although the room was too cool. It is left alone for an hour. Please report this',
    'room cools too fast': 'this room cools too fast for pauses',
  },

  // Heating, the last 24 hours and the list
  lastHours: hours => (hours === 1 ? 'Last hour' : `Last ${hours || 24} hours`), firstHour: 'The first numbers come one hour after the start.',
  day: (pauses, minutes) => `${pauses} ${pauses === 1 ? 'pause' : 'pauses'} · ${minutes} min`, tomorrow: time => `tomorrow ${time}`,
  starts(starts, average) {
    const length = average === undefined ? '' : `, ${BURNER.minutes(average)}${starts === 1 ? '' : ' each on average'}`;
    return `${starts ? `${starts} heating ${starts === 1 ? 'start' : 'starts'}${length}` : 'No heating starts'}. Starts for hot water are not counted here and cannot be reduced.`;
  },
  pause: (start, minutes) => [start, minutes].filter(Boolean).join(' · '),
  burnOf: (minutes, by) => `Burn of ${minutes}${by ? `, stopped by the ${by}` : ''}`,
  demandOf: (asks, starts) => `The PID asked for ${asks} °C, heating starts at ${starts} °C`,
  ends: {
    'rest over': 'rest over', 'enough demand': 'enough heat needed', 'room too cool': 'room too cool', 'target raised': 'temperature raised', 'no demand': 'no more heat needed',
    'time limit': 'time limit reached', 'safety limit': 'safety limit, please report this', 'stepped aside': 'stepped aside', 'switched off': 'switched off',
  },
  endedBecause: (end, word) => `${end}: ${word}`,

  hints: {
    'target raised often': 'The temperature is raised very often, perhaps by an automation. Heating then starts at once.',
    'no flame reported': 'Your boiler does not report its flame, so the burner protection cannot work.',
  },
};
