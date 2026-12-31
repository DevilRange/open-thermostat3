// Texts of the update from a file (docs/features/F08-update-from-file.md). The other texts of the page are in texts.js.

export const FROM_FILE = {
  title: 'Thermostat firmware', field: 'Install from a file', fieldHint: size => `.bin, up to ${size} — the name ends in -update.bin. For the way back to the vendor’s firmware: original-app.bin`,
  size: megabytes => `${megabytes} MB`,
  version: 'Version', built: 'Built', bytes: 'Size',
  backup: 'Backup of the settings', backupHint: 'Contains your passwords — keep it private',
  compared: {
    newer: 'Newer than the installed version', same: 'Installed', otherBuild: 'Same version number, different build', older: 'Older than the installed version',
    unknown: 'Cannot be compared with the installed version', vendor: 'The vendor’s original firmware',
  },
  olderHint: 'Settings stay. Settings this version does not know are ignored.',
  triedBefore: 'This version was tried before and did not pass its self-test.',
  install: 'Install…', installTitle: version => `Install ${version}?`, installAction: 'Install',
  installText: installed => `Heating is briefly interrupted during the restart. If the new version does not work, the thermostat returns to ${installed} by itself.`,
  replacesVendors: 'This replaces the vendor’s firmware kept in the second slot. To go back later you need original-app.bin from the first installation; keep it.',
  vendorTitle: 'Install the vendor’s firmware?',
  vendorText: 'Your settings stay. To return to Open Thermostat you need a USB cable. The original sends measured values to its maker until you switch that off there.',
  mayLeave: 'You can close this page now.',
  stillWaiting: 'Still waiting. If the new version has no connection, the thermostat returns to the previous one after about 10 minutes.',
  nothingChanged: 'Nothing was changed.', connectionLost: 'Connection lost. Nothing was changed. You can upload the file again.', asking: 'Connection lost. Asking the thermostat…',
  unreadable: 'The file cannot be read any more; it was changed or is gone. Choose it again.',
  previous: 'Previous version', previousHint: 'Kept in the second memory slot', previousVendorHint: 'The vendor’s original firmware, kept in the second memory slot',
  goBack: 'Go back…', goBackTitle: version => `Go back to ${version}?`,
  goBackText: 'The thermostat restarts with the previous version. Settings stay.', goBackAction: 'Go back', goBackVendorTitle: 'Go back to the vendor’s firmware?', goBackFailed: reason => `Going back failed — ${reason}`,
  goingBack: 'This page opens again when the thermostat answers.',
  noPassword: 'No device password is set: everybody in your network can install firmware.', toSystem: 'Set one on System',
};

/** The question before the vendor's firmware (docs/features/F11-moving-in-and-back.md, B). */
export const WAY_BACK = {
  floor: floor => `PID floor ${floor} °C is not known there: PID can ask for less.`,
  setChMin: 'Set CH min there if your boiler needs a lowest temperature. From 10 °C on, PID then goes on heating in a warm room too.',
  burnerProtection: 'Burner protection ends.', sensorFallback: 'Fallback to the built-in sensor ends.', exhaustOther: 'The exhaust temperature is no longer converted.', boost: 'Boost is +2 °C for 1 hour again.',
  openWindow: 'Hybrid’s open window detection is on again.',
  remove: 'Also remove the settings that only Open Thermostat knows',
  kept: 'They do no harm there, and are there again when you return.',
  keepPowered: 'Leave the power on for a minute afterwards.', oldSettings: 'Values out of range, which Open Thermostat replaced, count there again. Check the target temperature afterwards.',
  removed: 'If Open Thermostat comes back by itself, these settings have their defaults.',
};

/** Why a file is not taken, by the code of section 3. */
export const REFUSED = {
  size: size => `File exceeds ${size}.`,
  stm32: 'This file is for the STM32 co-processor. It belongs in the section “STM32 co-processor” below.',
  packed: 'This file is compressed. Unpack it first.',
  full: 'This is the full image for the USB cable. Take the file whose name ends in -update.bin.',
  notfw: 'This is not a firmware file.',
  chip: 'This file is for a different chip.',
  project: name => (name ? `This file is for another device (${name}).` : 'This file is for another device.'),
  nosum: 'This file has no checksum and cannot be verified.',
  cut: 'The file is incomplete. Download it again.', damaged: 'The file is damaged. Download it again.',
  unit: 'This vendor file was not made for this thermostat; heating would not start with it.',
  timeout: 'The connection is too slow or was interrupted. Go closer to the Wi-Fi router, or use a computer connected by cable.',
  memory: 'Not enough memory for an update.', busy: 'Another update is running.',
  flash: 'The thermostat could not write its memory. It goes on with the current version.',
};

/** Notices above the first card. */
export const NOTICES = {
  trial: version => `Version ${version} is on trial. It is confirmed when all checks have passed, after 1 to 10 minutes. Leave the power on until then.`,
  returned: ({ to, from, reason }) => `Version ${to} did not work and was removed: ${REASONS[reason] ?? reason}. The thermostat runs Open Thermostat ${from} again.`,
  kept: ({ to, reason }) => `Version ${to} did not pass its trial: ${REASONS[reason] ?? reason}. It stays, because there is no other version that works. Install one that does.`,
  lost: names => `Since the update ${names.join(' and ')} ${names.length > 1 ? 'do' : 'does'} not answer.`,
  wayBack: 'You can use “Go back…” to return to the version before.',
  noReturn: 'This thermostat cannot return to the previous version by itself. Update only with a USB cable at hand.',
};
/** Names in /ota-state, last.lost. */
export const LOST = { boiler: 'the boiler', room: 'the room sensor' };
const REASONS = {
  crash: 'it crashed or lost power during the trial', stm32: 'no contact with the STM32', wifi: 'no Wi-Fi', web: 'its web page did not answer',
  settings: 'its settings could not be read', restarts: 'it restarted again and again',
};

export const CHIP = {
  note: 'Hardly ever needed. This small chip talks to the boiler; a thermostat update does not change it.', open: 'Update the co-processor',
  esp32: 'This file is for the thermostat itself. It belongs in “Install from a file” above.', other: 'This is not a file for the STM32 co-processor.',
};
