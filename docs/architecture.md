# Architecture

Module details follow from the specs.

```
 touchscreen UI   web/API   MQTT/HA          firmware/   ESP-IDF app: tasks, drivers, storage, network
        \            |        /
         +---- app state ----+               core/       portable C++, no ESP-IDF, never allocates
         | settings schedule |
         | control: pid, on/off, curve, hybrid -> flow setpoint -> limits -> CH on/off
         | opentherm: frames, polling, boiler model
         +-- stm32 link: framing, messages --+
                     | UART
                 STM32 (vendor firmware, unchanged) <-> boiler
```

- **core/** knows nothing about hardware. Time, sensor values and bytes are passed in; decisions and bytes come out. So the same
  code runs in unit tests, in the parity tests against the original, and on the device.
- 32-bit `float` in control code, with operations in the order the spec gives, because P1 means bit-identical where possible.
- C++20 (for `std::span`), no exceptions or RTTI, no global state, one module per spec. Rules: `coding-standard.md`.
- **firmware/** uses plain ESP-IDF 5.5, like the original (decision 0002).

## Safety rules
The specs and decisions refer to them by number.
- **S1** Lost, stale or impossible room temperature must lead to the configured fail-safe: heating off, or, if the user chose "keep heating on sensor failure", the fixed water temperature set for it.
- **S2** The setpoint sent to the boiler never exceeds the lowest of user maximum and the boiler's own limits, as in the original.
- **S3** A crash, hang or reboot must not leave a heating demand standing. Watchdogs on every task that matters.
- **S4** Nothing is written to a thermostat unless its user asks for it. The other firmware slot always keeps a known-good image.
- **S5** First runs on hardware are done with the boiler disconnected.
- **S6** A silent OpenTherm line must not be read by the boiler as a heat demand (some boilers treat a shorted or silent line as "on").

## How close to the original
- **P1 identical:** same outputs as the original's machine code for the same inputs, checked automatically: heating control, setpoint limits, OpenTherm frames, STM32 link, curve formulas.
- **P2 equivalent:** same behaviour seen from outside, differences written down: settings, HTTP, WebSocket, MQTT, schedule, sensors, look of the screen and the web page.
- **Left out:** the DIYLESS app, accounts, remote access and the vendor's update server.
