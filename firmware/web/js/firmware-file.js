// What stands in a firmware file, read before it is sent (docs/features/F08-update-from-file.md, 2.3 and 3).
// The thermostat checks the whole file again; here only what its first 33 KB show. No access to the page: tested in tests/web.

export const HEAD_BYTES = 33 * 1024;
export const SLOT_BYTES = 3997696;
const IMAGE_MARK = 0xE9;
const CHIP_AT = 12;
const HAS_SUM_AT = 23;
const ESP32_S3 = 9;
const DESCRIPTION = { at: 32, bytes: 256, mark: 0xABCD5432, version: 16, project: 48, time: 80, date: 96, build: 144 };
const TEXT_BYTES = { version: 32, project: 32, time: 16, date: 16 };
const BUILD_BYTES = 32;
const TABLE_AT = 0x8000; // the list of partitions, only in a full image for the USB cable
const OURS = 'open_thermostat3';
const VENDORS = 'ot-thermostat-ard-idf';
const MONTHS = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'];

const viewOf = head => new DataView(head.buffer, head.byteOffset, head.byteLength);
const startsWith = (head, at, ...bytes) => bytes.every((byte, index) => head[at + index] === byte);

/** The STM32 starts with the end of its memory and an odd address in its flash; without them it could not start. */
function isForChip(head) {
  if (head.length < 8) return false;
  const [stack, start] = [viewOf(head).getUint32(0, true), viewOf(head).getUint32(4, true)];
  return stack >= 0x20000000 && stack <= 0x2003FFFF && start >= 0x08000000 && start <= 0x0801FFFF && start % 2 === 1;
}

const isDescribed = head => head.length >= DESCRIPTION.at + DESCRIPTION.bytes && viewOf(head).getUint32(DESCRIPTION.at, true) === DESCRIPTION.mark;

function textOf(head, name) {
  const from = DESCRIPTION.at + DESCRIPTION[name];
  const bytes = head.subarray(from, from + TEXT_BYTES[name]);
  const end = bytes.indexOf(0);
  return new TextDecoder().decode(end < 0 ? bytes : bytes.subarray(0, end));
}

/** "Dec  9 2026" and "18:20:05", as compilers write them, become "2026-12-09 18:20". */
function builtOf(date, time) {
  const [, month, day, year] = /^(\w{3}) +(\d{1,2}) (\d{4})$/.exec(date) ?? [];
  if (!MONTHS.includes(month)) return `${date} ${time}`.trim();
  return `${year}-${String(MONTHS.indexOf(month) + 1).padStart(2, '0')}-${day.padStart(2, '0')} ${time.slice(0, 5)}`;
}

/** The first check of section 3 that fails, or null. */
function faultOf(head, size, slot) {
  if (size > slot) return 'size';
  if (isForChip(head)) return 'stm32';
  if (startsWith(head, 0, 0x1F, 0x8B) || startsWith(head, 0, 0x50, 0x4B)) return 'packed';
  const isImage = head[0] === IMAGE_MARK;
  if (isImage && !isDescribed(head) && startsWith(head, TABLE_AT, 0xAA, 0x50)) return 'full';
  if (!isImage || !isDescribed(head)) return 'notfw';
  if (viewOf(head).getUint16(CHIP_AT, true) !== ESP32_S3) return 'chip';
  if (![OURS, VENDORS].includes(textOf(head, 'project'))) return 'project';
  return head[HAS_SUM_AT] === 1 ? null : 'nosum';
}

/**
 * A file for the thermostat itself. head: its first bytes, up to HEAD_BYTES; size: of the whole file.
 * Returns { code, project } if it is refused, else { version, built, build, isVendors }.
 */
export function readThermostatFile(head, size, slot = SLOT_BYTES) {
  const code = faultOf(head, size, slot);
  if (code) return { code, project: code === 'project' ? textOf(head, 'project') : undefined };
  const buildAt = DESCRIPTION.at + DESCRIPTION.build;
  return {
    version: textOf(head, 'version'), built: builtOf(textOf(head, 'date'), textOf(head, 'time')),
    build: Array.from(head.subarray(buildAt, buildAt + BUILD_BYTES), byte => byte.toString(16).padStart(2, '0')).join(''),
    isVendors: textOf(head, 'project') === VENDORS,
  };
}

/** A file for the STM32: null if it is one, else 'esp32' or 'other'. */
export function chipFileFault(head) {
  if (head[0] === IMAGE_MARK) return 'esp32';
  return isForChip(head) ? null : 'other';
}

/** undefined for a build without a version number: its name is the start of a commit, which can also be digits only. */
function partsOf(version) {
  const [, numbers, beta] = /^v?(\d+(?:\.\d+)+)(-beta.*)?$/.exec(version ?? '') ?? [];
  return numbers && { numbers: numbers.split('.').map(Number), beta };
}

/** What a file is against the installed version: 'vendor', 'same', 'otherBuild', 'newer', 'older' or 'unknown'. installed may be missing. */
export function compareWith(installed, { version, build, isVendors }) {
  if (isVendors) return 'vendor';
  if (!installed) return 'unknown';
  if (version === installed.version) return build === installed.build ? 'same' : 'otherBuild';
  const [theirs, ours] = [partsOf(version), partsOf(installed.version)];
  if (!theirs || !ours) return 'unknown';
  for (let index = 0; index < Math.max(theirs.numbers.length, ours.numbers.length); index += 1) {
    const step = (theirs.numbers[index] ?? 0) - (ours.numbers[index] ?? 0);
    if (step) return step > 0 ? 'newer' : 'older';
  }
  if (Boolean(theirs.beta) === Boolean(ours.beta)) return 'unknown'; // two betas: their order is not known
  return theirs.beta ? 'older' : 'newer';
}
