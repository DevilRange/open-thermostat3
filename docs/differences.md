# What is different from the original 3.0.0

Open Thermostat 3 is meant to behave like the original 3.0.0. This page lists what you are likely to notice. Most of it was tested in an emulator and on a computer. What a real thermostat has shown is in [tested.md](tested.md). How to use the new functions is in [settings.md](settings.md).

## Not included

- DIYLESS's app, account and remote access. From outside, use Home Assistant or a VPN.
- "DIYLESS cloud weather". Without another source the heating curve uses the boiler's outside temperature. If there is none, it works as at 0 °C, and the page says so.
- Sending measured values to DIYLESS, and updates from their server. You install an update from a file.

## Heating

- New: [PID floor](settings.md#pid-floor) and [burner protection](settings.md#burner-protection).
- New thermostats start with a gentler PID: Kp 20, Ki 0.005, PID floor 25 °C (original: 30, 0.01, none). So does one that you reset. A thermostat that has heated before keeps its values.
- The page recommends PID for most homes. The original recommends Hybrid.
- PID switches the heating off when the room is warm. The original never did with "CH setpoint min" at 10 or more.
- Mode Off stays off, also if the room sensor fails and "Keep heating on sensor failure" is on.
- What the PID has learned (its integral) survives a restart without a network.
- "CH setpoint min" can be saved without a maximum. In the original this set the manual water temperature to 0.
- Hybrid: a hot water run or a short burn no longer blocks the heating for hours. An open window needs a fall of 0.5 °C, so a tilted one may go unnoticed. You can switch the detection off.
- Heating curve with an outside temperature from MQTT, a weather service or a wired sensor: if no new value comes, the last one counts for 4 hours, then 0 °C. The original kept it for ever.
- Heating curve with the boiler's own outside sensor: the same if the sensor fails while the thermostat runs. The original stopped heating. After a power cut or a restart the heating is off until the sensor sends a value again.
- Hot water: the temperature stays within the range that the boiler reports. The weekly anti-legionella run comes once, lasts 60 minutes, and is made up for if the boiler was off.

## Room sensors

- New: the built-in sensor can take over when the chosen one fails. Off by default: heating stops then, as in the original. The switch is on the page Room sensor.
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
- The page says when the exhaust temperature comes in another format, when a point of the schedule lies outside "Room dial min" and "max", and which sensor an offset belongs to.
- Unknown values are shown as "–", also those that your boiler never sends, for example the water pressure. The original often showed 0.
- New: System shows which versions of its program and its board the second chip reports, whether it has stopped answering, and how often it was restarted for that.
- The first touch on a dark screen only wakes it.
- On the screen, the buttons that erase Wi-Fi or settings ask first: tap a second time within 5 seconds. "Reset", which only restarts, is called "Restart".
- A temperature set elsewhere stays as it is, for example 21.3. Opening the heating page on the original's screen made it 21.5.

## Home Assistant and MQTT

- Your entities keep their names and IDs. [New ones](settings.md#home-assistant) are added.
- "Internal Sensor Temperature" has a value also while another room sensor is in use. The second entity of 0.9.0 and 1.0.0, "Built-in sensor temperature", is gone.
- "OpenTherm Connection State" turns "off" when the boiler does not answer. The original makes it "unavailable" then, so "off" was hardly ever seen.
- The four entities "Diyless Out Sensor ..." are gone, because this firmware never asks that weather service. If you go back, the original brings them back with their names and areas.
- Entities become "unavailable" when the thermostat is off.
- Commands that the broker keeps ("retain") are ignored when the thermostat connects.
- Missing values are sent as `null`, so Home Assistant shows "unknown". The original sent an empty text or 0, and 80 for "CH Boiler Temp Limit" and "CH Boiler Max Temp" if the boiler had not told them.
- A command with broken JSON changes nothing.

## Long running

- The link to the boiler no longer stops 49.7 days after a start.
- If the second chip, which talks to the boiler, stops answering, it is restarted after 90 seconds, and again every 10 minutes until it answers. The original waits until somebody cuts the power.
- A setting that can't be stored is reported as "Storage error" and tried again.
- After five crashes in a row it starts without Bluetooth, MQTT and weather. The heating goes on with the built-in sensor.
- If the stored settings can't be read, it starts with default settings and heating off, and says so.

## As in the original

- "Keep heating on sensor failure" has no time limit.
- The heating curve with the boiler's own outside sensor does not heat if no value has come since the start, for example because the boiler has no such sensor.
- The second chip, which talks to the boiler, keeps its firmware.
