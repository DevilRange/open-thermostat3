# F08 Firmware update from a file
Source: a request (2026-12-29): the original is updated only from the vendor's server, ours never will be; so it must be possible to give the thermostat a file on its own page.
Answers 03e, section 12, question 1. Marks: [E] run in the emulator, [C] read in machine code, [W] read in public source, [?] assumption, listed in section 13.

## 1. In short
- The page takes a file, shows what is in it, and installs it into the **second** firmware slot. The running version stays as it is. Heating goes on; only the restart at the end interrupts it.
- The new version is **on trial**: it must prove that storage, the STM32 link, Wi-Fi and the web page work. Otherwise the old version comes back by itself, also after a crash or a power cut.
- **Basis:** the update functions of ESP-IDF 5.5 (two slots, trial start, return by the bootloader; Apache-2.0). The original uses the same ones. Section 12 says what else comes from where.
- **One own idea, for a named gap:** every project we read writes straight into the second slot while the file is still arriving, so a wrong or cut file already costs the previous version. Ours first takes the whole
  file into the large outer memory (PSRAM), as the original does with the STM32's file, checks it completely, and only then touches the slot.

## 2. The page
Order: notices, installed version, "Installing" (only while it runs, as the original), "Thermostat firmware", "STM32 co-processor". Look and building blocks: 03e, 3.2.

1. **First card.** "Installed version" as in the original. New row below, only if the other slot holds a valid version: "Previous version", hint "Kept in the second memory slot" (for the vendor's firmware "The vendor's original firmware, kept in the second memory slot"), value, small second button "Go back…".
2. **Section "Thermostat firmware"**, always open. File field: label "Install from a file", hint ".bin, up to 3.8 MB — the name ends in -update.bin". It takes the place of the original's "Check for updates"; the original's version list is replaced by the rows of point 3.
3. **After choosing**, the page reads the first 33 KB of the file itself and shows, before anything is sent: rows "Version", "Built", "Size", the row "Backup of the settings" (hint "Contains your passwords — keep it private", link "Download" to `/download-config`), and a last row with the result of the comparison and the small second button "Install…" (as in the original's version list):

| Case | Text |
|---|---|
| newer | "Newer than the installed version" |
| same number, same build | "Installed", the original's word (button stays) |
| same number, other build | "Same version number, different build" |
| older | "Older than the installed version" + hint "Settings stay. Settings this version does not know are ignored." |
| no comparison possible | "Cannot be compared with the installed version" |
| vendor's firmware | "The vendor's original firmware", see section 7 |
| failed here before | warning banner "This version was tried before and did not pass its self-test." |

   Numbers are compared as numbers (1.10.0 is newer than 1.9.0); "-beta" counts as older than the same number without it. "Same build" = same program checksum in the file's description.
4. **Question** (03e, 5.3: title, text, "Cancel", action): "Install 1.3.0?", "Heating is briefly interrupted during the restart. If the new version does not work, the thermostat returns to 1.2.0 by itself.", "Install".
   If the other slot holds the vendor's firmware, one more sentence: "This replaces the vendor's firmware kept in the second slot. Keep your full backup from the first installation."
5. **During it:** the original's "Installing" card and texts. "Install…", "Go back…" and the STM32 button are blocked. From 50 % on the line under the bar adds "You can close this page now."
   A refused file: message "Upload failed — TEXT" with the text of section 3. After "done" the original loads the page again after 8 s in any case; ours asks every 3 s from then on and loads it when the thermostat answers. After 2 min the line says:
   "Still waiting. If the new version has no connection, the thermostat returns to the previous one after about 10 minutes."
6. **Notices** (banner, above the first card as on the other pages):

| When | Tone | Text |
|---|---|---|
| on trial | info | "Version 1.3.0 is on trial. It is confirmed when all checks have passed, after 1 to 10 minutes. Leave the power on until then." |
| returned | warning, can be closed | "Version 1.3.0 did not work and was removed: REASON. The thermostat runs Open Thermostat 1.2.0 again." |
| kept (section 5, "Nothing to return to") | warning, can be closed | "Version 1.3.0 did not pass its trial: REASON. It stays, because there is no other version that works. Install one that does." |
| confirmed, but the boiler or the chosen room sensor answered before the update and does not since (`last.lost`) | warning, can be closed | "Since the update the boiler does not answer. You can use “Go back…” to return to the version before." Also "the room sensor does not answer", "the boiler and the room sensor do not answer". Second sentence only if there is a previous version. Nothing happens by itself |
| no automatic return (section 5, 8) | warning | "This thermostat cannot return to the previous version by itself. Update only with a USB cable at hand." |

   REASON: "it crashed or lost power during the trial", "no contact with the STM32", "no Wi-Fi", "its web page did not answer", "its settings could not be read", "it restarted again and again".
7. **"Go back…":** "Go back to 1.1.0?", "The thermostat restarts with the previous version. Settings stay.", button "Go back". The previous version is on trial too, and 1.2.0 stays in the other slot.
   If the previous version is the vendor's firmware: title "Go back to the vendor's firmware?" and the text of section 7, 4.

### 2.1 One file field, used twice
The original's field is an oversight (button at the top edge, label in two lines, hint beside it; decision 0010). Ours, for both places:
1. A stacked row: label on one line; hint **below** it, 12 px quiet; then the box in full width.
2. The box is the text field of 03e: 44 px high, surface 2, border, radius 8. Inside, centred from top to bottom: the button, 32 px high, pill, 13 px semibold, surface colour with 1 px border, 12 px gap, then the file's name, 14 px, cut with "…" if too long.
3. It stays the browser's own file field; only its look changes (`::file-selector-button`). So keyboard, phone file picker, screen reader and dropping a file on it work without own code. Button and "No file chosen" are in the browser's language, as in the original. A sketch in Chrome (light, dark, phone, computer) was centred in all four.
4. While a file is dragged over the box its border is blue. A file dropped beside it does nothing (the browser would otherwise leave the page and open it).
5. Name for screen readers: label and hint, as 03e, 3.3; so the hint stays inside the label element. The STM32's field keeps the original's name word for word.

### 2.2 STM32 part
The heading "STM32 co-processor" stays above its card as in the original. The card has a line of text, "Hardly ever needed. This small chip talks to the boiler; a thermostat update does not change it.", and below it an opened section ("Advanced" look, `details`), **closed at first**, title "Update the co-processor". Inside: field and button of the original, unchanged in words and function.
The comparison with the original needs a step "open" before its STM32 steps, and its pictures of this page differ on purpose (decision 0010).

### 2.3 Each field refuses the other one's file
Both checks are made on the page and again in the firmware, by content, never by name.

| File | In the field | Text |
|---|---|---|
| STM32 (first word 0x20000000 to 0x2003FFFF, second 0x0800xxxx or 0x0801xxxx and odd) | thermostat | "This file is for the STM32 co-processor. It belongs in the section “STM32 co-processor” below." |
| ESP32 (first byte 0xE9) | STM32 | "This file is for the thermostat itself. It belongs in “Install from a file” above." |
| neither | STM32 | "This is not a file for the STM32 co-processor." |

The STM32 check is safe because the file is written unchanged to the start of that chip's memory (02, 4.12): without these two words the chip could not start.

## 3. Checks
All before the slot is touched. Order as listed; the first failure ends it. "Nothing was changed." is added to each text by the thermostat; a refusal by the page itself, before anything is sent, leaves it out. "Tried before" (section 2) compares `build`, not only the number.

| Code | Test | HTTP | Text |
|---|---|---|---|
| `size` | larger than the slot (3,997,696 bytes) | 413 | "File exceeds 3.8 MB." (pattern of the original) |
| `stm32` | section 2.3 | 400 | section 2.3 |
| `packed` | starts with 1F 8B or 50 4B | 400 | "This file is compressed. Unpack it first." |
| `full` | starts with 0xE9, no description at byte 32, bytes AA 50 at 0x8000 | 400 | "This is the full image for the USB cable. Take the file whose name ends in -update.bin." |
| `notfw` | first byte not 0xE9, or no description (0xABCD5432 at byte 32) | 400 | "This is not a firmware file." |
| `chip` | chip number at byte 12 is not 9 (ESP32-S3), or the file wants another revision of the chip or of its eFuse block | 400 | "This file is for a different chip." |
| `project` | project name is neither `open_thermostat3` nor `ot-thermostat-ard-idf` | 400 | "This file is for another device (NAME)." |
| `nosum` | byte 23 is not 1: the file has no checksum, and ESP-IDF would then accept it without one | 400 | "This file has no checksum and cannot be verified." |
| `cut` | shorter than its own header says | 400 | "The file is incomplete. Download it again." |
| `damaged` | SHA-256 or ESP-IDF's simple checksum at the end does not match, or the header is impossible: number of segments, their length or their alignment | 400 | "The file is damaged. Download it again." |
| `unit` | vendor's file not made for this unit (section 7) | 400 | "This vendor file was not made for this thermostat; heating would not start with it." |

- A file longer than its own header says is accepted (a slot read out by USB is filled up); only the firmware itself is written.
- The parser is a pure function in `core/` (`check(bytes, length) -> code, version, built, size`), with a fuzz target. It checks everything that ESP-IDF checks after writing (`esp_image_verify`), so that a file is refused before the slot is touched. `tests/update/` compares the two on ESP-IDF's own code over 26,000 good and damaged files; ours refuses more only for `notfw`, `project`, `nosum` and `unit`.
- After writing, ESP-IDF reads the slot back and checks it again (`esp_ota_end`, `esp_ota_set_boot_partition`): code `flash`, "The thermostat could not write its memory. It goes on with the current version." So that this is true, the running version is made the next one to start again if choosing the new one fails.

**Signature: none, recommended.** Somebody would have to keep the key for good; own builds and the vendor's file would be refused, which closes the way back; ESP-IDF's option for it cannot be switched off by the user. The checksum finds damage, not forgery. Against forgery: sign-in and section 8, and the SHA-256 published next to each release.

## 4. What the firmware does
**Receiving.** The web server hands the request to the task `OTA` (priority 5, as the original) with ESP-IDF's asynchronous handler, so the page and `/ota-progress` go on working.
**The task lives only while it has something to do:** during a trial, and for an order (upload, going back, a look into the other slot for the page, a notice that is closed or changes). Its stack comes from the heap and goes back to it: 12,288 bytes for a file (original 8,192; the 4,096 more hold the sector that is being written, which must lie in internal memory), 6,144 for everything else. If there is no memory for it, `/fw-upload` and `/ota-back` answer 503 `memory`, "The thermostat has no memory for that at the moment. Nothing was changed.", before the first byte of the file is received; a closed notice is kept until there is memory; a wanted restart needs no task. Only a version on trial cannot do without it: it crashes, so the previous one returns.
**After a normal start nothing runs.** What is in the other slot is looked up when the page asks for the first time (`/ota-state`), and kept until the next update, way back or restart. This is only for the page: the automatic return (section 5) checks the other version itself, at that moment.
1. Refuse at once if section 8 says so, or if something else holds the **update lock**. One lock for: this update, the STM32 update, going back, restoring a backup, resets. `/restart` and a Bluetooth restart wait for its end (decision 23).
   Every request refused by the lock (reset, restore, Wi-Fi reset, going back) answers 409 with JSON `{"error":"busy","text":"Another update is running."}`; only `/fw-upload-stm` stays plain text (section 8).
2. Take the file into the PSRAM buffer. The buffer has the size of the slot and is fixed at build time, so memory cannot run out later and the internal memory (152 KB free in the original, largest block 64 KB) is not used. There is no answer "not enough memory": a build whose program and buffers do not fit into 7 of 8 MB is refused by `firmware/size_report.py`.
3. Check the first 33 KB as soon as they are there, so a wrong file is refused early.
4. An upload may be slow, but not longer than 5 min: the task reports to its watchdog at least once a second, however few bytes come. No byte for 15 s (5 until 2026-12-30: too short for a gap in the Wi-Fi of little more than 3 s, because the computer sends again only after waiting about as long once more): 408 `timeout`, "The connection is too slow or was interrupted. Go closer to the Wi-Fi router, or use a computer connected by cable. Nothing was changed." More than 5 min in total: the same. Connection gone: `lost`. In each case the lock is released and nothing was changed. While nothing comes only what needs the update lock waits (point 1); page, MQTT, screen and control go on. **After a refusal the lock is free as soon as the answer is on its way.** Browsers go on sending all the same and show the answer only when they have handed the whole file to the network (Chrome, Firefox and WebKit, tried on the PC); the task reads that rest away, for 10 s at most, then it cuts the connection. A file that is sent meanwhile, or "Go back", waits until then ("Go back" 10.4 s, measured in the emulator).
5. Check everything (section 3), then whether the storage works (section 5, 7), answer 200. **From here on the browser is not needed.**

**Writing.**
6. Hold back other writes to flash (settings are kept in memory and written in step 10). Bluetooth scan window 50 ms instead of 75, as the original. No light sleep. Wi-Fi settings are not touched.
7. `esp_ota_begin` with sequential writes, then 4 KB at a time from an internal buffer: write, feed the task's watchdog (30 s), give way for one tick. Code runs from PSRAM (option of the original), so screen, control and OpenTherm go on during flash writes.
8. Write error: stop, code `flash`, lock released, no restart. The previous version is lost, the running one untouched; the row "Previous version" disappears.
9. `esp_ota_end`, note the trial (section 9), `esp_ota_set_boot_partition`.
10. Write held-back settings, end MQTT as before every restart, wait 2.5 s (the page sees "done"), restart.

Differences from the original's download: no restart after a failure, no second try by itself, and the key `OtaMark` is never written.
**ESP-IDF:** release builds use the newest 5.5.x: 5.5.5 can return wrong data when mapped flash is read during a write, if the program runs from PSRAM (corrected in 5.5.6, `3d76ced5bb`) [W]. A good version could then look damaged, and a bad one stay because there seems to be nothing to return to. Two measures, needed with 5.5.6 no more, but they stay:
- **Nobody of ours writes meanwhile.** While the task `OTA` writes or checks a program in the flash (update, going back, return after a trial, look into the other slot), the main loop saves nothing and schedule and hold wait; what is due stays due. While the file comes, everything goes on as always. A save under way is waited for, at most 5 s. The check of the file itself (section 3) reads only from PSRAM.
- **A check that fails is made again,** up to three times with a pause that is longer than erasing a sector, because the driver of the Wi-Fi writes to the flash as well and asks nobody. The bootloader's list of starts is read in the same way: after every change it is asked whether the right version is in it, otherwise the wrong one could be marked as removed. **Limit:** these looks reach over about 1.2 s; one erase takes at most 0.4 s. If every read is wrong for longer (tried on the PC from 1.4 s on), the page says that the update failed, but the new version, which was checked before, starts on trial at the next restart all the same. A version always starts, and the trial ends as usual.

## 5. Trial and return
1. The bootloader starts the new version once, marked "to be verified". **Any** restart before it is confirmed brings the old version back: crash, watchdog, power cut.
2. **After 60 s** (as the original's confirmation; the time starts with the first pass of the control, which must come within 60 s) these must be true, else return at once: the settings are open; the control has run for 60 s without a pause of 10 s; the STM32 has answered, if it did before the update or if that is not known (installed by USB). A silent control ends the trial also before and after that. A task that is stuck is found by the task watchdog, whose restart ends the trial like any other; there is no check of its own for it.
3. **Up to 10 min**, else return: if a network is stored, Wi-Fi is connected with an address; the web server answers one request that the firmware sends to its own address.
   Settings that cannot be opened (B144) end the trial even if the fault lies in the storage and not in the version: nothing is lost but the update, because the version before then runs with its defaults in the same way. The area `nvs1` does not count here (section 9).
   **Nothing to return to:** if the other slot is empty or damaged, or holds a version that was left itself, the version on trial stays and is confirmed, whatever its faults: better than none, and than two that take turns. The page says so with the reason, until the notice is closed (`last.result` = `kept`). If the power goes just while the bootloader writes the start of a trial, and nothing else starts, the version runs without being watched; then it makes up for its trial once.
4. When 2 and 3 are true: confirm, so after 1 to 10 minutes. A boiler that does not answer is **not** a reason to return, nor is MQTT, the internet or the clock, nor a room sensor without a value: the owner may just have switched it off.
   But the page tells it (`last.lost`): when the change of version begins, the record notes whether the boiler answers (as `otStatus`) and whether the chosen room sensor has a good value (not the built-in one that stands in for it). Who did then and does not at the confirmation is lost; `seen` is then false. The page is told only who is really missing at the moment it asks: a sensor whose first value has not come yet is not, as long as its time limit has not run out. As soon as that part answers, it goes out of the record for good, also after a restart. Not known, so never told: the first installation by USB, and a record of a version before this rule.
5. Without a stored network, the setup hotspot must be up instead. A version that starts but has no Wi-Fi therefore cannot lock the owner out: after 10 min the old one is back.
6. Every wanted action during the trial that restarts the thermostat, on page, screen and console: if all checks are true now, confirm first; else its question says "The version on trial will be removed." These are: Restart, forgetting the Wi-Fi, and a reset while the settings storage cannot be opened (B144; it erases and restarts). Other resets and restoring a backup do not restart (03a, 4.9), so they neither end the trial nor say so.
   "Go back…" (`/ota-back`) is allowed during the trial and ends it at once: the version on trial is marked as not working, reason `user`, no notice, and the previous one starts, already confirmed. Choosing the same file again shows no "tried before" banner, because the version did not fail.
   A restart that ends a trial is made by the main loop. If it does not come within 15 s, because just the main loop hangs, the task `OTA` restarts the thermostat itself, but never during an update of the STM32. That restart is the last resort: it neither empties `OtaMark` nor removes the settings of `removeExtras`.
7. No new upload if the record of section 9 cannot be written: 500 `storage`, "The thermostat cannot store that an update is running, so it could not watch over the new version. Nothing was changed." This is asked only when the whole file is there and good, before the first byte of the slot is erased, because asking writes: **a refused file writes nothing into the flash.** Going back still works then, because that version has run here before; only its notice is missing.
   No new upload during the trial: 409 `trial`, "The installed version is still on trial. Try again in N minutes."
8. **Old bootloader without this function** (possible on older units [?]): the state is then "new" instead of "to be verified". The firmware counts its own starts, returns after the third start without confirmation, and shows the notice of section 2. The counter is the first thing after the settings storage is started: before interrupts, console, display, settings, network and STM32; in front of it objects are only created in fixed memory. A version that crashes before that cannot be caught on such a unit, and on no unit once it is confirmed (point 9 counts in the same place).
   If the power goes just between the note "returned" and the choice of the previous version, the version on trial starts once more and finishes the return; the question of F11, B2 (settings of ours that were away) can then come without need.
   The same file installed twice, and it works no more: back once, then the other copy stays, so the two do not take turns.
9. **After the confirmation:** five crashes or watchdog restarts, each within 10 min of the start, return once to the previous version if it is valid. Never back and forth: a version that was left this way is not started again by itself. If the program in the other slot was written but never chosen (the power went in between), it starts on trial like any new one, and the running version stays the one to return to. That needs a bootloader that has already started a version on trial on this unit. As long as this is not known, or with an old one (point 8), it is not started by itself at all: if it crashed at once, nothing would bring the running version back. The page tells it and offers it as "Previous version". Counter in RTC memory; power cuts and wanted restarts do not count, and what another version has left there neither.
   If the running version stays, because there is none to go to, it starts **reduced**: without Bluetooth, MQTT and weather, until a restart after 1 h tries everything again, after a failed try every 6 h (design decision 68, which has the whole table). This question is not asked again at a failed try, else the record would be written each time. A version on trial never starts reduced. The restart for the try waits like every wanted one for an update that is running. An update out of a reduced start is possible, and the new version starts with everything.
10. **Conditions for the program around it** (review of the logic, 2026-12-30): everything that asks the logic of trial and slots runs in one task, `OTA`, after the first check in the main task; it has no lock of its own. The order to restart comes only once, so it is kept until the restart is made. The main task registers with the task watchdog right after the first check and before the first call that can wait, because the watchdog does not watch the idle tasks: otherwise a new version that hangs while starting would hang for ever.
11. **Rules for every later version:** a setting never changes its meaning (a new meaning gets a new key); nothing old is deleted or converted before the confirmation; data in RTC memory has a mark, layout number and checksum, else it counts as empty.
11. The build stops if one of the two rollback options is missing. EMS-ESP lost its confirmation that way and fell back at every restart [W].

## 6. Heating meanwhile
| Phase | Control, screen, hot water | Boiler |
|---|---|---|
| transfer, check, writing (about 1 to 2 min [?]) | normal | normal messages every second |
| restart | none; the integral of the PID is kept | nothing special is sent before it, as the original; the STM32 stays powered and the outputs keep their level |
| after the start | normal | first message after about 5 s [C], as after every restart |

- **Longest pause:** good update: one restart. Version that crashes at once: two. Version that hangs: up to 30 s until the watchdog, plus two restarts. Version without STM32 link: 60 s plus two restarts. No Wi-Fi: heating runs all the time, plus one restart.
- **Hot water and frost protection:** paused like the heating for these seconds; the boiler's own frost protection does not depend on us.
- **Unknown:** what the STM32 sends while the ESP32 is silent, and how a boiler takes it. Some take a silent line as a call for heat after about 5 s. Same situation as with every restart of the original; to be measured (02, 11.2).
- **Touch:** stays usable. Only restart and resets on the screen are blocked. The touch block of B112 belongs to the STM32 update.

## 7. The vendor's firmware
1. **We never store, offer or link a vendor file.**
2. Files as published are empty at the place for the unit's serial number. In the emulator such a file goes to sleep for ten minutes right after each start, before the first message to the boiler: **no heating** [E]. The vendor's web flasher (V18) asks its server for a file made for the unit [W].
3. So a vendor file is accepted only if the number in it is this unit's: a copy read out of this unit, or its other slot. The marker must occur exactly once. We only compare; we never fill the number in.
   - **Place:** 12 bytes in the image's second segment: `23 40 29`, then the number, then `67 3f 24`. Exactly once in each of the 15 published versions from 1.10.1 to 3.0.1.alpha and in this unit's own image, at a different, not always aligned offset per version: search for the whole pattern, do not use an offset.
   - **Number:** 6 bytes, binary, first byte of the MAC address first. **Empty** = six times `00`, as in every published file.
   - **This unit's number:** the chip's default address from the eFuse (`esp_efuse_mac_get_default`). Not a changed or derived address, not the one of Bluetooth.
   - **Rule of the original [E]:** all 6 bytes equal: it starts. Empty, reversed, one bit different or all `ff`: it sleeps for ten minutes. So "not empty" is not enough.
   - Pattern missing, found more than once, or without its end `67 3f 24`: `unit`.
4. Text of the question: "Install the vendor's firmware?", "Your settings stay. To return to Open Thermostat you need a USB cable. The original sends measured values to its maker until you switch that off there." Then F11, B: "Values out of range, which Open Thermostat replaced, count there again. Check the target temperature afterwards."
5. **Settings:** same place and names, so the vendor's version goes on with them; ours that it does not know are ignored. `OtaMark` must be empty before the switch, otherwise it would start a download; ours empties it before every restart, because no version of ours needs it.
6. The vendor's version confirms itself after 60 s. A power cut in the first minute brings ours back.
7. **Any other way back:** the vendor's web flasher over USB, or the full backup from the first installation.

## 8. Security
In this order, before the first byte is taken:
1. Password set: valid session, else 401 `unauthorized`, page goes to Login (as everywhere).
2. The sender's address is private or link-local, else 403 `foreign`. Holds with and without password.
3. `Origin`, if sent, names the same host as `Host`; and `Host` is an IP address, a name without a dot, or ends in `.local`, `.lan`, `.home`, `.internal` or `.home.arpa`; else 403 `foreign`, "Open this page by the thermostat's address in your own network." This stops other web pages, also with a name pointed at the thermostat.
4. `Content-Type: application/octet-stream`, else 415. A form on another page cannot send it without asking first, and we never allow it.
5. Not in setup mode (open hotspot): the web server knows none of these addresses there, so a POST gives 404 and a GET leads to the set-up page. The rules themselves answer 403 `setup`.

**Without a password** an update is allowed from the home network, like everything else in the original, with the hint below the card: "No device password is set: everybody in your network can install firmware." (link to System).
Points 2 to 4 also apply to `/fw-upload-stm` and `/ota-back`, except that `/fw-upload-stm` accepts a missing content type, because the original's page sends none.

## 9. Requests and stored data
| Request | Meaning |
|---|---|
| `POST /fw-upload` | the file as raw body, `Content-Length` needed (else 411). 200 `{"ok":true,"id":"1.3.0"}` = checked, is being written. Else `{"error":CODE,"text":TEXT}`. 409 `busy`: "Another update is running." |
| `GET /ota-progress` | text as in the original: `idle:`, `run:P:ID`, `done:100:ID`, `fail:0:ID`. Ours adds a fourth part to a failure, `fail:0:ID:CODE`; the original's page reads only three. P: 0 to 50 transfer, 50 check, 50 to 99 writing. ":" in ID becomes "-" |
| `GET /ota-state` | JSON: `installed` {version, built, build}, `previous` (the same and `vendor` (bool): it is the vendor's firmware; null if the other slot holds none that could start, or one that did not pass), `slot` (bytes), `trial` (seconds left, or 0), `passed` (bool: all checks of the trial are true now, section 5, 6), `last` {from, to, build, result, reason, seen} (`seen` = the notice was closed; the entry stays for "tried before"), `rollback` (bool), `password` (bool). `build` = the program checksum as 64 small hex digits, `built` = "2026-12-29 18:20", `result` = `confirmed`, `returned` or `kept`, `reason` = `crash`, `stm32`, `wifi`, `web`, `settings`, `restarts` or `user` (gone back by hand during the trial; no notice), `lost` = list of `boiler` (`otStatus` was OK) and `room` (the chosen sensor was valid), whatever was so before the update and not at the confirmation; `room` only while the sensor has failed or the built-in one stands in for it, not while the time limit for its first value still runs; only with `confirmed`, missing if there is none or if it is not known how it was before; a name goes when that part answers again, and stays away until the next update. `seen` is false after a confirmation only if something is in `lost`. `last` is null before the first update and during a trial; the page holds the texts |
| `POST /ota-seen` | `{}`; 200. Closes the notice about the last update (returned, kept, or something in `lost`) |
| `POST /ota-back` | `Content-Type: application/json`; 200, 404 `none`, 409. `{"removeExtras": true}`: see below; no body counts as `{}`, a body that is not JSON is refused before anything is done |
| `POST /fw-upload?removeExtras=1` | the same for a file; in the address, because the body is the file |

**`removeExtras`** (F11, B2): also remove the settings that only ours knows. Missing or any other value: nothing is removed.
1. It counts only if the vendor's firmware is started next (`previous.vendor`, or a file with the vendor's project name). With one of our versions it is ignored, not refused. The same during a trial.
2. Removed is only at the very end: file written and checked, set as the next one to start, answer `done`, 2.5 s pause, open settings saved, extras removed, restart. If the update is refused or fails before that, all settings are still there.
3. The restart is not the end: if the vendor's firmware does not start or confirm itself, ours comes back and these settings have their defaults. The question says so when the box is ticked.
4. If the removing fails, the restart goes on (the original ignores keys it does not know); one log line.
5. Removed are exactly our own keys as listed in F11, A2; no key of the original. `ot3-update` stays: it is not a setting, and ours needs it after such a return.

Texts not named elsewhere: 415 `type` "Send this with Content-Type: application/octet-stream." (`/ota-back`, `/ota-seen`: application/json), 411 `length` "The length of the file is missing.", 403 `setup` "No update while the thermostat is set up.",
404 `none` "There is no previous version.", 400 `json` "This request cannot be read. Nothing was changed.", 503 `memory` "The thermostat has no memory for that at the moment. Nothing was changed.", 500 `storage` (the record of the update cannot be stored, so nobody would watch over the new version); on the page "Going back failed — TEXT", and while going back "This page opens again when the thermostat answers."

A browser often sees only a cut connection when an upload is refused early. The page then asks `/ota-progress` and shows the text for its fourth part; without an answer nobody knows whether the update goes on: it says "Connection lost. Asking the thermostat…", keeps asking every 3 s, and says "Nothing was changed." only after an answer that shows it. The same if it has missed "done": an answer with another installed version ends the waiting and loads the page again. A failure stays readable until the next upload or restart, at most 10 min.

If the browser cannot read the chosen file any more, the page says "The file cannot be read any more; it was changed or is gone. Choose it again."
After "Install..." it reads the beginning and the last byte again and says the same if they are different or missing: Firefox goes on reading in a file that was written anew.

**From the command line** (also for Home Assistant's `shell_command`); without a password leave out the first line and `-b jar`:
```
curl -c jar -H 'Content-Type: application/json' -d '{"password":"..."}' http://HOST/login
curl -b jar -H 'Content-Type: application/octet-stream' --data-binary @open-thermostat3-1.3.0-update.bin http://HOST/fw-upload
curl -b jar http://HOST/ota-progress
```
**Not known yet:** the first `/ota-state` after a start waits up to 1.5 s for the look into the other slot. If that takes longer, the answer has `"previous":null,"looking":true`; `looking` is missing in every other answer.

**Stored:** in the area `nvs1`, which the original does not use (F11, B2), namespace `ot3-update`. It is opened right after `nvs`, before the counter of section 5, 8. If it cannot be opened, updates from a file are refused and all else goes on. Entry `last`: version from and to, build, STM32 link before, result, reason, notice closed, number of starts on trial, and one byte with who answered before and who is lost (boiler, room sensor; section 5, 4). Written four times per update (before the restart, at the first start, at the confirmation or return, when the notice is closed), and once more for each lost part that answers again; always **before** the step it tells of, so that the next start can find out what a power cut has interrupted. Two versions read it, therefore later ones may only add to its end. Entry `test`: the self-test of the storage, a counter; written once per update, never for a refused file. Entry `old-loader`: the bootloader knows no trial starts (section 5, 8); it shows at the first start of a new version, so also at the first installation. Entry `visit`: 1 = the vendor's version was chosen, 2 = ours came back from outside. It becomes 2 if a trial starts without a record of an update of ours, or if 1 is found and this version is not marked "confirmed" any more; 1 is emptied if it still is, because then the vendor's version did not start or did not stay. Home shows its line (F11, B2) until the user has answered; if none of our settings acts at that start, it is emptied at once, so that one switched on later is not asked about. A power cut just before the first restart can at most show the line once without need. `otadata` as ESP-IDF does. Not part of the backup.

## 10. If something goes wrong
| Moment | Result |
|---|---|
| connection cut or browser closed during the transfer; silent or endless upload | nothing changed, previous version still there |
| browser closed after the check | update goes on |
| second upload, or STM32 update at the same time | 409, the first goes on |
| power cut during transfer or check | nothing changed |
| power cut during writing | current version starts; previous version lost; upload again |
| power cut while the start slot is switched | current or new version starts, both complete |
| power cut during the trial | old version comes back, notice |
| power cut during the confirmation | new version confirmed, or old one comes back |
| flash defect | current version goes on, notice |
| new version crashes, hangs, has no STM32 link, no Wi-Fi or no web page | old version comes back (section 5) |
| new version works but has another fault | "Go back…" |
| both slots unusable, or bootloader damaged (an update never writes there) | USB cable |

## 11. Extras and first installation
| Extra | When | Why |
|---|---|---|
| backup link in the question; curl call | now | both exist already |
| "Check for a new release", off by default | later, when public releases exist | done by the **browser**, as WLED does; the thermostat itself never contacts anyone |
| Home Assistant `update` entity | later, with the release check | without a source it could never show anything |
| updates without asking | no | it heats a home |
| compressed files, update in setup mode | no | little gain, more ways to fail |

**First installation: USB only.** The vendor's version loads updates only over a secured connection from its own server and has no upload; we do not try to get around that. The guide and tool (own task):
1. Read the whole flash and keep the file (`esptool read-flash 0 0x800000`); check its size and that it can be read. Stop if flash encryption or secure boot is on.
2. Write ours into the slot that is **not** in use, and mark it "new". Nothing else is written or erased, also not `nvs1`: our settings of an earlier time are in it. So the first start is already a trial, and the vendor's version stays as "Previous version" until the first update from a file.
3. **The bootloader stays the one that is there.** Older bootloaders start newer programs, but ESP-IDF does not promise the opposite (bootloader.rst, "Bootloader Compatibility"): a new one could end the way back to a vendor's version built with an older ESP-IDF. If the old one cannot do the trial start, our version counts its own starts (section 5, 8). Replacing it is a separate choice in the tool, offered only when the vendor's version was built with ESP-IDF 5.5 too. Settings are not touched.
4. Before anything is written, the emulator starts exactly the flash content that is to be written (`tests/update/emulator/run.py backup FILE`): ours, a version that fails its trial, and back (F11, B).

**Files of a release:** `open-thermostat3-VERSION-update.bin` (this page), `-usb-full.bin` (USB, empty device), `SHA256SUMS`.

## 12. Sources
Read 2026-12-29. **Code only from ESP-IDF**; from all others only ideas, their licences do not fit ours or nothing was needed.

| Project, commit, licence | File read | Protects against | Taken | Known trouble |
|---|---|---|---|---|
| ESP-IDF 5.5.5 (P18), Apache-2.0; examples public domain | `app_update/esp_ota_ops.c`, `native_ota_example`, `async_handlers` | wrong chip, damage, crash, power cut | the basis; reading the description from the first block; request in another task | #13998: body empty in the other task (5.2.1), corrected |
| EMS-ESP32 44a4273, GPL-3.0 (heating gateway, closest relative) | `UploadFileService.cpp`, `system.cpp` | wrong chip, second upload, crash; confirms after 120 s | wanted restart confirms first; page shows the other slot | #3412, #3419: rollback option missing in the build |
| WLED 7488add, EUPL-1.2 | `ota_update.cpp`, `wled_server.cpp`, `util.cpp`, `update.htm` | other product, other web pages, restart loop | rules of section 8; loop counter; "Go back"; release check in the browser | - |
| ESPHome df433b6, GPL-3.0/MIT | `ota_web_server.cpp`, `safe_mode.cpp` | crash loop (minimal mode) | detecting an old bootloader | failure without a reason on the page; #23790: success reported, old version starts |
| Tasmota 9a35890, GPL-3.0 | `xdrv_01_9_webserver.ino`, `support_esp32.ino` | small rescue firmware for devices with one slot | not needed with two slots | - |
| ElegantOTA 736b1ff, AGPL-3.0 | library sources | MD5, size known beforehand | - | #59, #80, #230: upload stops, no reason shown |
| OpenMQTTGateway 91aed79, GPL-3.0 | `main/` | download from an address only | - | no return found |
| OTGW-firmware 4dd81ca, GPL-3.0 | `OTGW-ModUpdateServer-esp32.h` | refuses full images; saves settings first | name of the right file in the refusal | #738 (open): one S3 board never came back from a software restart until the power was cut |
| ESP-Miner 3a43695, GPL-3.0 | `http_server.c` | private network only | section 8, point 2 | - |
| Mongoose OS ota-common 74d0cca, Apache-2.0 (Shelly's origin) | README, `mos.yml` | update must be confirmed in time or is undone | idea of the time limit | - |
| ESP RainMaker a156c42, Apache-2.0 | `Kconfig.projbuild` | no server contact within 90 s: return | network is part of the self-test | - |
| Shelly, public documentation (shelly-api-docs.shelly.cloud, Gen2, component Shelly) | `/ota?url=` | download from an address | - | closed source |

**Own:** whole file in PSRAM before the slot is touched; the checks `stm32`, `full`, `unit` and their texts; the 10-minute limit; the 5-crash window of 10 min.

## 13. Open
1. [?] Size and free part of the PSRAM. Octal parts have 8 MB or more in practice; of 8 MB, today's program copy (2.4 MB), picture and buffer (3.8 MB) leave about 1.3 MB. If the program grows so far that `size_report.py` refuses it (more than about 3.3 MB), or less is free, the buffer
   becomes smaller; larger files are then refused as `size`, and the page's hint names the real limit (`slot` in `/ota-state`).
2. [?] Whether the bootloader on an older unit can do the trial start.
3. [?] Time to write 2.4 MB (12 to 32 s from data sheet values) and length of the restart.
4. [?] Behaviour of STM32 and boiler during the restart. 5. [?] Wi-Fi and Bluetooth sensor during writing.

## 14. Side effects and budget
**Decision 0006:** *condition:* only while the lock is held, during a trial, or after five crashes. *Values changed:* start slot; settings written up to 1 min later; Bluetooth window. *Who reads them:* bootloader, settings, sensor average. *With the fixes switched off* the control gives the same output as without F08. The page differs from the original in the parts named in section 2.

| Feature | Processor | Memory | Bus, radio, storage | Verdict |
|---|---|---|---|---|
| F08 update from a file | none at rest; one check per second during a trial | internal, for ever: under 1 KB; internal, only while the task lives: 12,288 for a file (original 8,192), else 6,144; PSRAM: 3.8 MB buffer (more than the original's, in memory otherwise unused) and about 2 KB of plain data (below); program about 15 KB [?] | one slot erased per update, 3 small writes; Wi-Fi for seconds | small; open: PSRAM size |

**What lies in the PSRAM** (guard with record, facts of the two versions, progress, copies for the pages, the one request): touched while the flash is written or erased with the cache off? No: only by code of tasks, which lies in the flash or in the PSRAM itself and stands still then, on both cores, also during an update of the STM32. By an interrupt? No. By DMA? No. In internal memory on purpose: everything another task may change without a lock (atomics, update lock), the locks themselves, the stack of `OTA`, and on it the sector for `esp_ota_write`.

## 15. Tests
**On the PC**
| Test | Passes when |
|---|---|
| parser: good file, and one file per code of section 3; every length from 0 to 400 bytes; each header byte changed; our file with 1,000 random changed bits | right code each time; no changed file accepted |
| fuzz target, 30 min with address checks | no finding |
| update logic on a simulated flash (`tests/update/`: ESP-IDF's own `esp_ota_ops.c` and the bootloader's own choice of the slot, compiled for the PC): cut at **every** write and erase | a complete version is chosen every time |
| trial rules with simulated time: each check failing alone, at 59, 60, 599 and 600 s | table of section 5 |
| page in the browser against the stand-in: every text, state and error; light, dark, phone, computer; keyboard; dropping a file; both fields with the wrong file | as section 2; button centred to 1 px |
| page and `/ota-progress` compared with the original | only the listed differences |

**In Espressif's emulator** (network by Ethernet; no Wi-Fi, no Bluetooth). The emulator crashes when the bootloader writes `otadata` with octal PSRAM, so these runs use a build variant without it.
With ESP-IDF 5.5.7 the test program, and only it, replaces two functions of ESP-IDF (`tests/update/emulator/main/`): 5.5.7 waits at the start for the end of a calibration of the PLL, which the emulator never reports. Nothing of that is in `firmware/`.
| Test | Passes when |
|---|---|
| update with the curl call, then a restart | new version runs, is confirmed, **stays after a second restart** |
| emulator killed at 200 random moments of an update and trial (`last_checks.sh cuts`: a fifth each during transfer, writing, restart, trial and around the end of the trial). 30 of them now; all 200 once, on the commit of the final image | starts every time; version as section 10 |
| one bit changed in slot or `otadata` before the start | a complete version starts. If the changed bit is in the entry of a good version in slot 1 and slot 0 holds one that did not pass, the bootloader takes slot 0: without a usable entry it always begins there |
| test builds: crash at start, crash after 30 s, hang, no network, no web server, no STM32 answer | old version back within the time of section 5, right reason shown |
| a version that crashes 3 s after every start with everything, and no other one (waits of 40 and 80 s) | reduced from the sixth start on; one try after 40 s, reduced again for 80 s; an update from there starts with everything |
| upload cut, silent, one byte per 4 s, two at once, during an STM32 update, with a foreign `Origin` | answer of sections 4, 8, 9; page answers within 1 s meanwhile |
| 28 failed updates in a row (26 uploads and 2 "go back"), every kind twice, without a restart in between, then a good upload (`web_check.py`, whole firmware) | free memory and largest block as before; then the new version starts on trial. **Passed in the emulator on 2026-12-30** |
| 5 good updates of the whole firmware in a row, one of them while setpoints, Bluetooth packets and page visits come in (`whole_updates.sh 5`) | each: sent file in the other slot byte for byte, one restart, trial, confirmed, all settings kept. **Passed in the emulator on 2026-12-30, one thread for both cores** |
| a refused file: no program, all of it or only the beginning; broken off; too large; one byte changed (`update_test.cpp`, whole application on the PC) | no write into the settings storage |
| 100 updates in a row, both slots in turn (`last_checks.sh updates`, small update program: the whole firmware cannot restart in the emulator without the debugger), once, on the commit of the final image. Every update ends in a restart, so the memory begins anew each time; what can add up is the storage area of the record. Memory without a restart is what the 28 failures show | free memory and largest block at most 1 KB below those after the first; used pages of the storage area are counted |
| OpenTherm messages recorded during transfer and writing | no gap over 1.5 s (emulator time) |

**The emulator itself dies when it runs with two threads** and one core changes the flash mapping or writes the flash while the other one works. It also does so when
ESP-IDF alone writes (`build/flash-writer-test` 6488aa6e: `esp_ota_begin/write/end` in a task, nothing of `components/update` taking part), so it is not our upload.
Runs of 2026-12-30, whole firmware, one upload or up to five passes per start:

| What writes | Meanwhile | Starts in which the emulator died |
|---|---|---|
| ours, 81c96430 | a question every 0.5 s, after 28 refusals | 2 of 2 |
| ours, 81c96430 | a question every 0.5 s, straight after the start | 1 of 5 |
| ESP-IDF alone | a question every 0.5 s | 0 of 5 (25 passes) |
| ESP-IDF alone | three browsers without a pause | 1 of 1, in the second pass |

| Process, signal | Core 1 | Core 0 |
|---|---|---|
| 603147, 11 | `esp_ota_write`, `esp_flash_write` | web server task |
| 657452, 6 | `esp_ota_get_boot_partition`, `read_otadata`, `spi_flash_mmap`, `mmu_ll_write_entry` | web server task |
| 1007675, 11 | `esp_ota_begin`, `read_otadata`, `spi_flash_mmap`, `mmu_ll_write_entry` | web server task, in the tick interrupt |
| 1029652 (ESP-IDF alone), 11 | `esp_ota_end`, `esp_image_verify`, `spi_flash_mmap`, `mmu_ll_write_entry` | network task of lwIP |

That is read from the dumps. Concluded only: an entry of the emulator's address table is cleared by one thread while the other uses it. Runs that write the flash therefore
use one thread for both cores (`-accel tcg,thread=single`), which also hides races of our own between the cores.

**On hardware, last, USB cable at hand; first on the bench without a boiler**
1. PSRAM free; 20 software restarts without a hang (OTGW #738); restart time; what the STM32 sends meanwhile.
2. Update forth and back 10 times; power pulled during transfer, writing, switch and trial, 5 times each.
3. Builds without Wi-Fi and with a crash: return as in the emulator. Router off during the trial: return after 10 min.
4. OpenTherm gap during writing at most 1.5 s; sensor packets lost during writing; room temperature stays valid.
5. Only then with the boiler: one update while heating, one during hot water. No fault code, heating goes on after the restart.
6. Upload from an iPhone, an Android phone and a computer.

Status: built and reviewed (2026-12-30).
Passed on the PC. Passed in the emulator, with the unit's boot loader, by the small update program (the real parts of the update and nothing
else, `tests/update/emulator`): all 12 cases (11 on 68a76c55, the reduced start on 4a52f9b6) and 30 of 30 power cuts while the file comes,
while it is written and in the first seconds of the new version (4a52f9b6 = the joined tenth plus the repaired clock of the test program).
**A good upload on the whole firmware has passed in the emulator** (2026-12-30, firmware code of 82e44f3f, one thread for both cores): 5 of 5 in a
row with the switch, the trial, the confirmation and unchanged settings, one of them beside a busy MQTT, Bluetooth and screen
(`whole_updates.sh`); and 29 of 29 requests in a row, 28 refused and then a good one, with all memory back (`web_check.py`). The 144 bytes that
were missing before after 28 refused files were a test entry that every upload wrote into the storage; a refused file writes nothing now.
Not shown by it: two real cores at work while the flash is written, a real radio and Wi-Fi, anything on hardware.
**Open:** 30 power cuts have passed, 200 and 100 updates are planned; the rest needs a
real unit (`../bench-tests.md`, B50). Decided: no signature; without a password
only from the home network, with a hint; the vendor's file only if made for this unit.
