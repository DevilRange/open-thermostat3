# New settings and Home Assistant

After switching, every new setting is off or has the original's value. The "?" beside a setting on the web page explains it with its range.

| Setting | Where |
|---|---|
| PID floor | Heating, with the algorithm PID |
| Burner protection | Heating |
| Boost: warmer by, duration | Heating, "Boiler limits", Advanced |
| Use the built-in sensor if this one fails | Room sensor |
| Convert exhaust temperature | Connectivity, "Local MQTT broker", Advanced |
| Open window detection | Hybrid algorithm |

## PID floor

The lowest water temperature the PID works with. If the room needs less heat than that, the heating switches off until it needs more. A good value is the lowest temperature that your boiler can hold, for example 37 °C. If it is too low, the boiler starts often. If it is too high, PID only switches on and off. If you use "CH setpoint max", the floor has to be at least 5 °C below it.

"CH setpoint min" is something else: it only raises the water temperature while the heating is on.

## Burner protection

For gas and oil boilers. Leave it off with a heat pump. After a short burn the heating rests: up to 20 minutes with "Gentle", 25 with "Balanced", 40 with "Few starts". It heats again earlier when the room is 0.15 °C too cool, or when you raise the target. Hot water is never held back.

In simulated houses the burner started about 10 to 30 % less often. The room can get a little cooler, and you hardly save gas. The page shows when it holds the heating back and why, and the starts of the last 24 hours, so you can compare.

## Home Assistant

You set up nothing again. The device is still called "DIYLESS Thermostat 3", and your entities keep their names and IDs. New are:

- a switch "Boost"
- the presets `boost`, `away` (16 °C) and `vacation` (10 °C) of the entity "Central Heating"; away and vacation stay on until you end them
- "Built-in sensor temperature"
- "Burner protection" and "Heating pause ends at the latest", while burner protection is on
- "Room Sensor Fallback", while the built-in sensor is allowed to take over

For automations with your own values there is the MQTT topic `diyless_thermostat_ID/cmnd/things/thermostat/properties/hold`, for example with `{"mode": "boost", "temp": 23, "minutes": 45}`. `{"mode": "off"}` ends it. `ID` is the thermostat's hardware address, as in its other topics. Send commands without "retain".

If you send the room temperature by MQTT, send it at least every 15 minutes.

Some boilers send the exhaust temperature 256 times too high, for example 14080 for 55 °C. "Convert exhaust temperature" corrects that. If Home Assistant already converts it, remove that first.

## After going back

The original does not know the new entities, and they stay in Home Assistant. To remove "Boost", publish an empty message with "retain" to `homeassistant/switch/diyless_ID/boost/config`, for example with the action `mqtt.publish`.
