# What is different from the original 3.0.0

Open Thermostat 3 is meant to behave like the original 3.0.0. This page lists what you are likely to notice. Most of it was tested in an emulator and on a computer. What a real thermostat has shown is in [tested.md](tested.md). How to use the new functions is in [settings.md](settings.md).

## Not included

- DIYLESS's app, account and remote access. From outside, use Home Assistant or a VPN.
- "DIYLESS cloud weather". Without another source the heating curve uses the boiler's outside temperature. If there is none, it works as at 0 °C, and the page says so.
- Sending measured values to DIYLESS, and updates from their server. You install an update from a file.

## Heating

- New: [PID floor](settings.md#pid-floor) and [burner protection](settings.md#burner-protection).
- PID switches the heating off when the room is warm. The original never did with "CH setpoint min" at 10 or more.
- Mode Off stays off, also if the room sensor fails and "Keep heating on sensor failure" is on.
- What the PID has learned (its integral) survives a restart without a network.
- "CH setpoint min" can be saved without a maximum. In the original this set the manual water temperature to 0.
- Hybrid: a hot water run or a short burn no longer blocks the heating for hours. An open window needs a fall of 0.5 °C, so a tilted one may go unnoticed. You can switch the detection off.
- Heating curve with an outside temperature from MQTT, a weather service or a wired sensor: if no new value comes, the last one counts for 4 hours, then 0 °C. The original kept it for ever.
- Hot water: the temperature stays within the range that the boiler reports. The weekly anti-legionella run comes once, lasts 60 minutes, and is made up for if the boiler was off.

## Room sensors

- New: the built-in sensor can take over when the chosen one fails.
- A built-in or wired sensor counts as failed after 2 minutes without a good value. The original often went on heating with the last one.
- Temperatures from MQTT or a script count for 16 minutes. In the original it was 2, although the page said 15.
- Bluetooth thermometers with BTHome v2 (unencrypted) are found. One that only repeats itself for 30 minutes counts as failed.
- The built-in sensor is always shown on the System page. Users report that it reads 0.8 to 2 °C too high.
- A restart while the burner is on costs one burner start, because the heating waits for the first room temperature.

## Schedule and Boost

- After a restart, a power cut or a new time zone, the temperature that the schedule gives for this time applies at once.
- A temperature that you set by hand stays until the next point of the schedule. The original could apply a point twice.
- "Optimum start" no longer raises a temperature that you have just lowered.
- Boost ends on time also without a clock. If the power goes during Boost or Away, the earlier temperature still comes back at the end.
- A schedule that is too long to be stored is refused, and the old one stays.

## Web page and screen

- The Home page shows the measured flow temperature, the setpoint that is sent now, and the outside temperature from the source you chose.
- If a value is not accepted, the page says which one and saves the rest.
- Without a connection the page says "Offline" after 12 seconds, and the dial is locked.
- Unknown values are shown as "–". The original often showed 0.
- The first touch on a dark screen only wakes it.
- A temperature set elsewhere stays as it is, for example 21.3. Opening the heating page on the original's screen made it 21.5.

## Home Assistant and MQTT

- Your entities keep their names and IDs. [New ones](settings.md#home-assistant) are added.
- Entities become "unavailable" when the thermostat is off.
- Commands that the broker keeps ("retain") are ignored when the thermostat connects.
- Missing values are sent as `null`. The original sent an empty text or 0.
- A command with broken JSON changes nothing.

## Long running

- The link to the boiler no longer stops 49.7 days after a start.
- A setting that can't be stored is reported as "Storage error" and tried again.
- After five crashes in a row it starts without Bluetooth, MQTT and weather. The heating goes on with the built-in sensor.
- If the stored settings can't be read, it starts with default settings and heating off, and says so.

## As in the original

- "Keep heating on sensor failure" has no time limit.
- The heating curve with the boiler's own outside sensor does not heat without a value.
- The second chip, which talks to the boiler, keeps its firmware.
