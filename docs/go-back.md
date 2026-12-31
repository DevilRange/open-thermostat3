# Go back to the original

There are three ways. The first two need only the thermostat's web page. So far only the automatic return after a power cut has happened on a real thermostat; the three ways were tested in an emulator and on a computer.

Your settings stay. The new functions end, and the page lists the ones you use before you confirm. Their settings are kept too, and act again if you return.

## 1. "Go back" on the page

Menu, Firmware update, "Go back…". This works until your first update from a file, because the original is still in the second memory slot.

## 2. With `original-app.bin`

Menu, Firmware update, "Install from a file". Choose `original-app.bin` from the backup folder that you made before the first installation.

> [!WARNING]
> Use only the file from the backup of this thermostat. The page refuses an original that was made for another one.

After 1 and 2, keep the thermostat powered for a minute. If the power goes earlier, Open Thermostat 3 comes back.

## 3. By cable

Use this way if the page can't be reached or the screen stays dark. It also brings back the settings from the day of the backup. Set up the tool as in [the guide for switching](switch.md#2-set-up-the-tool), then:

    python first_install.py restore --port PORT --folder ~/thermostat-backup
    python first_install.py restore --port PORT --folder ~/thermostat-backup --write

If the cable or the power is lost meanwhile, repeat the second command.

If the tool can't reach the thermostat: unplug it, hold the button "Boot" near the upper hole, plug the cable in, let go, and repeat the command. If the screen stays dark afterwards, unplug it once more. The button has not been tried yet.

## Afterwards

- The original sends measured values to DIYLESS by default. You can switch that off in its settings.
- If your boiler needs a lowest water temperature, enter "CH setpoint min" again. It is 0 if you answered "Use as PID floor". From 10 °C on, the original's PID then goes on heating in a warm room too.
- Kp and Ki stay as they were here. A thermostat that started new with this firmware has 20 and 0.005; the original's own values are 30 and 0.01, and it warms up faster with them.
- The switch "Boost" and other new entities stay in Home Assistant. [How to remove them](settings.md#after-going-back)
- To use Open Thermostat 3 again you need the cable. Restore the backup first (way 3), then repeat [step 4](switch.md#4-install).
