# F02 Exhaust temperature of boilers that send the other number format
Source: a request (2026-12-29): the boiler's exhaust temperature "is not transformed properly", a Home Assistant helper converts it. Also K84 (three reports to the vendor).

- **Cause:** the standard defines message 33 as a whole number (-40 to 500 °C). Some boilers send it with 8 bits behind the point, like the other temperatures. The original
  follows the standard and shows 256 times too much (55 °C becomes 14080). The vendor answered that it will not change.
- **Idea:** a value above 500 is impossible by the standard, so it can only be the other format: divide by 256. Both formats can be told apart without a setting:
  every temperature from 2 °C up in the other format is a number above 500.
- **To check:** does this boiler family really send this format; values below 2 °C and negative ones in the other format; one odd value must not
  switch the display back and forth (remember the format once recognised, until restart).
- **Side effect:** someone with a converting helper gets a value that is divided twice. Therefore a switch, off by default like all improvements, described in plain words.
- Only a displayed value (web page, MQTT). Nothing in the heating control reads it.
- **Corrections after a review:** every value outside -40 to 500 is the other format, not only those above 500; switch
  after two such values in a row. Shown for three other Immergas boilers (raw 0x2699 = 38.6 °C) and a Remeha, not yet for the test unit's model.
- Status: built and read. With a real Home Assistant and the whole firmware in the emulator: `tests/homeassistant/whole_unit.sh exhaust`.

## As agreed (lead, 2026-12-30)
- **Setting** `exhaustOther`, bool, own storage, default false, missing key = false; in `/config-state`, `/save-config`, MQTT `config` and the backup, like `sensorFallback`. Off = as the original, to the last character; since 2026-12-31 (`design-decisions.md` no. 83) no value before the first answer and after DATA-INVALID, where the original tells 0 or the last number.
- **Text beside the switch:** "This boiler reports the exhaust temperature in another format. If you convert it in Home Assistant, remove that first."
- **On:** core finds the format out, with these proofs (2026-12-30; calculated, not tried on hardware):
  - *Other format:* two values in a row with a raw number of -10240 to -41 or 501 to 32000 (-40 to -0.16 °C, 1.96 to 125 °C), with or without flame. 0x8000 and 0x7FFF, marks for "no sensor", prove nothing
    and are shown as "no value".
  - *Standard format:* two values in a row of 20 to 500, each after at least 2 minutes of flame without a break, heating or hot water. In the other format that would be 0.08 to 1.95 °C, and the exhaust
    is not colder than the return water: 1 minute after ignition it has made 85 to 92 % of its rise (NBSIR 80-2094, table 5); the second minute is a margin for slower sensors and minimum output, not measured.
  - *Two values* are two different answers of the boiler, not one answer read twice. *In a row* means: no value that proves the opposite in between. Values that prove nothing are skipped, so the two may come
    from two burns (message 33 comes only every 65 to 85 s).
  - *A decision holds until the opposite proof*, a restart, or until the switch is moved. A real boiler gives only one of the two proofs, so the display does not jump, and a wrong decision corrects itself.
- **Shown:** other format: divided by 256 and rounded to whole degrees, so that the form of the number stays the original's. Not decided yet, or impossible in the decided format: "no value", not a guess. A standard
  boiler that never burns for 2 minutes stays without a value; it does not need the switch.
- **DATA-INVALID or a lost link:** no value; the decision stays. UNKNOWN-DATAID leaves the last value, as for the other temperatures.
- **125 to 127.99 °C in the other format** proves nothing, but is told once the format is known: it is a temperature, only the two marks are not.
- **The time of the flame** starts when the flame counts as burning everywhere else, that is after two equal answers of message 0, and starts again after a lost link.
- **Reaches only the display:** `exhaustTemperature` in `/system-status` and `ExhaustTemp` by MQTT. Nothing in the control uses it, the OpenTherm log keeps the raw word. Neither the page nor the screen of
  the original shows the value; ours does not either.
- **Ours says when the switch is needed (decision 87):** with the switch off and two values in a row from 501 to 32,000 the System page shows the raw number and where the switch is. MQTT is not changed.
- **Tests:** this boiler's format from cold to hot (raw 0x0A00 to 0x3700), with a restart while hot and while cold; a standard boiler that never exceeds 500, over several burns; -10 to 2 °C in both formats;
  DATA-INVALID and a lost link in between; one odd value alone decides nothing; the switch off equals the original in every case;
  other format at 1 °C with the flame on for 1 min 59 s, then warmer; a wrong "standard" that corrects itself; standard with only 90 s burns (no value) and with 3.5 min burns (decided after two); 0x8000 and 0x7FFF twice;
  one answer read twice proves nothing; a flame bit that is always on, with a cold flue in both formats; flame time across the counter wrap; the link lost during a burn (the flame time starts again).
