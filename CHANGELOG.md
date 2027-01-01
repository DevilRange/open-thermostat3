# Changelog

## 1.1.1

- The second chip, which talks to the boiler, can stop answering until its power is cut. The thermostat now restarts it by itself after 90 seconds, and again every 10 minutes until it answers. Not yet seen on a real thermostat.
- System shows when that chip does not answer, and how often it was restarted.
- After a restart by the watchdog, "Last restart" on System also names its number, which helps to find the cause.

## 1.1.0

Corrected faults of 1.0.0:
- With "Storage error" on the screen (the stored settings cannot be read), the button "Reset" on the page "Reset Settings", which should only restart, erased Wi-Fi and all settings. If the error would have gone away by itself, everything was lost for nothing. Now it only restarts. This fault was ours, the original does not have it.

Changed:
- "Use the built-in sensor if this one fails" stays as you have it, and is off if you have never touched it. The thermostat now learns the difference between the two sensors also while it is off, so that it begins with a corrected value once you switch it on. Worth switching on if the thermostat hangs in a heated room. If it hangs where the heating does not reach, leave it off: it would heat without end while the room sensor is missing.
- PID: a thermostat that has never heated, or that you reset, starts with Kp 20, Ki 0.005 and a PID floor of 25 °C. Yours keeps its values. To use the new ones: Heating, "Quick tuning", "Standard", then "Save". So far they have only heated simulated homes.
- The page now recommends PID for most homes, and explains Kp, Ki, the PID floor and Hybrid better. Before, it recommended Hybrid, which needs an outside temperature.
- A settings file without a PID floor, for example one of the original, now sets the floor to 0. Before, the floor stayed as it was.
- Heating curve with the boiler's own outside sensor: if that sensor fails, heating goes on with the last value for 4 hours, then as at 0 °C. After a power cut or a restart it is off until the sensor is back.
- "Built-in sensor temperature" is gone from Home Assistant. Use "Internal Sensor Temperature": it shows what the built-in sensor measures, now also when another room sensor is chosen. Before, it was empty then.
- "OpenTherm Connection State" now says "off" when the boiler does not answer. Until now it became "unavailable". An automation that waits for "unavailable" no longer notices a lost boiler, only a lost thermostat: use "off" for the boiler.
- The four entities "Diyless Out Sensor ..." are gone from Home Assistant. They belong to DIYLESS's weather service, which this firmware never asks. The other weather services keep theirs.
- If Home Assistant was off during the update, the entities that are gone stay there as "unavailable". Delete them by hand.
- On the screen, "WiFi and config reset", "WiFi reset" and "Config reset" ask first. Tap the same button again within 5 seconds to erase. The button that only restarts is now called "Restart".
- Values that your boiler has never sent are "unknown" in Home Assistant and "–" on the page. Before, they were 0, or 80 for "CH Boiler Temp Limit" and "CH Boiler Max Temp". If a template of yours calculates with such a value, give it a default: `| float(0)`. Without one it stops with an error, as it already did while the boiler was not connected.
- The MQTT command `hold` with `{"mode": "vacation"}` and no `temp` now holds 10 °C, like the button on the page. Before, it was the "Frost threshold" of Hybrid, 6 °C by default. A higher threshold still counts.
- Room sensor page: the offset has the name of the sensor that it belongs to, and the two "Fault" settings are there only while a wired sensor is used.
- The schedule page says when a point lies outside "Room dial min" and "max".
- The System page says when your boiler sends the exhaust temperature in another format, and where to correct it.
- Corrected help: "Optimum start" learns only when the room was warm in time. With the mode Off only Hybrid protects from frost.
- USB console: the parts of Espressif write only warnings and errors, as in the original. So the name of your Wi-Fi network and the address of the router no longer appear there.
- System shows what the second chip reports about itself: the versions of its program and its board.

## 1.0.0

The first published version.

- Replaces the original firmware 3.0.0 of the DIYLESS OpenTherm Thermostat 3 and takes over its settings.
- New functions and corrections: [what is different](docs/differences.md).
- What was tried on a real thermostat: [what was tested](docs/tested.md). The version there was 0.9.0.
