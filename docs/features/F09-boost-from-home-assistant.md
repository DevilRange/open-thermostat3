# F09 Boost from Home Assistant
Source: a request (2026-12-29): "We should be able to activate boost from HA".

- **Original:** Boost, Away and Vacation can only be started on the web page (`/hold`, 03c). MQTT has no command for them; only the vendor's remote connection has one, `hold`.
- **Ours, part 1, a switch "Boost"**: on starts it, off ends it, and it goes off by itself at the end. One new entity, `diyless_boost_<ID>`. The most obvious way, so it comes first.
- **Part 2, presets** of the climate entity `ch_auto`: `boost`, `away`, `vacation` (the first two are Home Assistant's own words); "none" ends whichever is running. For the thermostat card, automations (`climate.set_preset_mode`)
  and voice assistants. Name, unique ID and everything else of the entity stay as they are. Values as on the page: boost F07, away 16 °C, vacation 10 °C, the last two without an end.
- **Part 3, for automations with own values:** MQTT command `hold` with the same fields as `/hold`: `{"mode":"boost","temp":23,"minutes":45}`; missing values = F07; `{"mode":"off"}` ends it. Numbers are read as in `/hold` (decision 54, B158): what is no number changes nothing and gives one log line in place of the answer.
- **One way in:** page, switch, preset and command call the same function. No second state, no rules of its own: limits, end, restart, "again = off" on the page only (a preset sent twice does not end it, it changes nothing).
- **State:** the preset shown is what is really running, also when it was started on the page, ended by a change of the target, by its end or by a restart. It is sent right after every change, and with the regular state message. Attributes: end time and temperature of the hold.
- **Away and Vacation:** they have no end by themselves: the preset stays visible until somebody ends it.
- **Ending** always does what the page does: the target before the hold comes back, or the value of the schedule if a point has passed meanwhile (03b, 4.5). Changing the target by hand ends it too, then the new target stays.

## What must not happen
| Danger | Rule |
|---|---|
| A command kept by the broker (retained) starts a boost at every connection | a retained message on these topics is ignored, one log line. Limit: a command that is sent with the retain flag while the thermostat is connected comes without the flag, so it starts a boost once; after a new connection or a restart never |
| An automation that sends "boost" every minute makes it endless | while a boost runs, switch and preset change nothing; the command `hold` with own values starts it anew, as `/hold` does |
| Mode cool | refused as on the page (3b-6), the preset goes back to "none" at once |
| Old entity after going back to the original | the original writes its own discovery message, the preset disappears; the entity of the switch has to be removed by hand once (its discovery message is retained): say so in the way back |
| Boost and burner protection (F05), schedule point, optimum start, open window (F06) | as F07; one test each with the start by MQTT |

- **Switch:** `boost_from_mqtt`, on. Off = discovery, messages and commands exactly as the original (vectors 03-mqtt).
- **Budget:** two topics more to subscribe to, one discovery message, about 150 bytes more in the one of `ch_auto` (check it against the buffer), no work while nothing arrives.
- **Tests:** vectors unchanged when off; start, end, every way a boost ends, retained, repeated, broken text, broker lost during a boost and back, two sources at the same time; a real Home Assistant with a broker before the release (preset in the card, automation).
- **For the manual:** commands sent with "retain" are ignored when the thermostat logs in, also at the next start: the thermostat stores its settings itself (all commands since decision 72); after going back to the original, remove the switch "Boost" by an empty retained message to `homeassistant/switch/diyless_<ID>/boost/config`.
- Check the field names of the preset in Home Assistant's current MQTT climate documentation when it is built.
- Status: built and read. With a real Home Assistant and the whole firmware in the emulator: `tests/homeassistant/whole_unit.sh`. With the other functions, started by MQTT:
  `tests/device/cases/boost_together_test.cpp` (F07).
