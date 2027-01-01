# New settings and Home Assistant

After switching, your settings stay as they are, and the new ones are off or have the original's value. A thermostat that has never heated, or that you reset, starts with Kp 20, Ki 0.005 and a PID floor of 25 °C. The "?" beside a setting on the web page explains it with its range.

| Setting | Where |
|---|---|
| PID floor | Heating, with the algorithm PID |
| Burner protection | Heating |
| Boost: warmer by, duration | Heating, "Boiler limits", Advanced |
| Use the built-in sensor if this one fails | Room sensor |
| Convert exhaust temperature | Connectivity, "Local MQTT broker", Advanced |
| Open window detection | Hybrid algorithm |

## PID floor

The lowest water temperature the PID works with. If the room needs less, the heating switches off until it needs heat again.

Radiators: 25 to 35 °C. Underfloor heating: 25 to 30 °C. With a higher floor the room warms up a little faster. Above about 40 °C the water is often warmer than needed, but in some homes the burner starts less often. If you use "CH setpoint max", the floor has to be at least 5 °C below it.

A thermostat that has heated before keeps its value. To use the new ones, choose "Standard" under "Quick tuning" and save. If the burner starts too often, try burner protection first.

"CH setpoint min" is something else: it only raises the water temperature while the heating is on.

## Burner protection

For gas and oil boilers. Leave it off with a heat pump. After a short burn the heating rests: up to 20 minutes with "Gentle", 25 with "Balanced", 40 with "Few starts". It heats again earlier when the room is 0.15 °C too cool, or when you raise the target. Hot water is never held back.

In simulated houses the burner started about 10 to 30 % less often. The room can get a little cooler, and you hardly save gas. The page shows when it holds the heating back and why, and the starts of the last 24 hours, so you can compare.

## Use the built-in sensor if this one fails

If the chosen room sensor fails, the thermostat's own sensor takes over until the chosen one has worked again for 5 minutes. Off unless you switch it on. Worth switching on if the thermostat hangs in a heated room. If it hangs where the heating does not reach, leave it off: it would heat without end while the room sensor is missing.

The two sensors differ. The thermostat learns by how much, also while this is off, and corrects for it by up to 3 °C once both have worked together for 6 hours. If it hangs in a cooler place than the chosen sensor, the room may get too warm before that, or if the difference is larger.

## Room dial min and max

They limit every room temperature, not only the dial: Boost, Away, Vacation, Home Assistant and the schedule too. The schedule page shows it beside a point that lies outside.

## Away in winter

With the mode Off nothing protects the house from frost if you use PID, the heating curve or a constant temperature. Only Hybrid has a frost protection of its own, which works in the mode Off too. So leave the mode on Heat and choose Vacation, on the Home page or in Home Assistant: it holds 10 °C until you end it.

## Optimum start

It learns how long your house needs only on days when the room was warm in time. If the room is late again and again, set the time in the schedule earlier.

## Home Assistant

You set up nothing again. The device is still called "DIYLESS Thermostat 3", and your entities keep their names and IDs. Only the four "Diyless Out Sensor ..." go, because DIYLESS's weather service is not included. If Home Assistant was off when you switched, they stay as "unavailable" and you can delete them. New are:

- a switch "Boost"
- the presets `boost`, `away` (16 °C) and `vacation` (10 °C) of the entity "Central Heating"; away and vacation stay on until you end them
- "Burner protection" and "Heating pause ends at the latest", while burner protection is on
- "Room Sensor Fallback": "on" while the built-in sensor stands in for the chosen one. It is there while the fallback is switched on
- "Outside Temperature Fallback", with the heating curve: "on" while it heats as at 0 °C because the outside temperature is missing. With the boiler's own outside sensor it is "off" also when no value has come since the start and the heating is off

"Internal Sensor Temperature" shows what the built-in sensor measures, whichever room sensor you have chosen. In the original it is empty unless the built-in sensor is the room sensor.

"OpenTherm Connection State" turns "off" when the boiler does not answer, and is "unavailable" only without the thermostat. In the original it is "unavailable" in both cases.

For automations with your own values there is the MQTT topic `diyless_thermostat_ID/cmnd/things/thermostat/properties/hold`, for example with `{"mode": "boost", "temp": 23, "minutes": 45}`. `{"mode": "off"}` ends it. A vacation without `temp` holds 10 °C, or the "Frost threshold" of Hybrid if that is higher. `ID` is the thermostat's hardware address, as in its other topics. Send commands without "retain".

If you send the room temperature by MQTT, send it at least every 15 minutes.

Some boilers send the exhaust temperature 256 times too high, for example 14080 for 55 °C. "Convert exhaust temperature" corrects that. If Home Assistant already converts it, remove that first. If your boiler does that and the setting is off, the System page says so.

## The second chip

System shows what the chip that talks to the boiler reports about itself: the versions of its program and its board. It is asked when the thermostat starts and after an update of that chip.

That chip can stop answering. Then the thermostat restarts it after 90 seconds, and again every 10 minutes until it answers. Meanwhile System says "It does not answer", and it shows how often the chip was restarted since the thermostat's own start. There is nothing to set.

## After going back

The original does not know the new entities, and they stay in Home Assistant. To remove "Boost", publish an empty message with "retain" to `homeassistant/switch/diyless_ID/boost/config`, for example with the action `mqtt.publish`.
