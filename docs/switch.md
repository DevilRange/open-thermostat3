# Switch to Open Thermostat 3

This guide is only for the DIYLESS OpenTherm Thermostat 3. The installation has been done on one real thermostat, with the original 3.0.0 and a computer with Ubuntu Linux. Windows and macOS have not been tried.

You need:
- a day when somebody is at home and the house can go without heating for a few hours
- a computer with Python 3.10 or newer and a USB-C cable that carries data, within reach of your Wi-Fi
- two files from the [release page](../../../releases): `open-thermostat3-1.1.0-update.bin` (the firmware) and `open-thermostat3-1.1.0-install.zip` (the tool that installs it)

## 1. Get ready

1. Unpack the zip. Put the `.bin` file into the folder `open-thermostat3-install` that comes out of it.
2. On the thermostat's screen open System Info and switch "Sleep mode" off. The computer can't find the thermostat while it sleeps. Leave it off for the first week or two.
3. Switch the boiler off. Take the thermostat off its power supply and off the two boiler wires, so that the USB cable is its only power.

> [!WARNING]
> DIYLESS's wall adapter carries mains voltage. Switch off the circuit breaker before you take the thermostat off it.

## 2. Set up the tool

Open a terminal in the folder `open-thermostat3-install`. On Linux and macOS:

    python3 -m venv .venv
    . .venv/bin/activate
    python -m pip install -r requirements.txt

On Windows, in the Command Prompt, the first two lines are `py -m venv .venv` and `.venv\Scripts\activate`. If Ubuntu or Debian refuses the first line: `sudo apt install python3-venv`.

## 3. Make a backup

Connect the thermostat and touch its screen so that it lights up. The first command lists the ports. Put the thermostat's port, for example `/dev/ttyACM0`, `/dev/cu.usbmodem1101` or `COM5`, in place of `PORT`:

    python first_install.py backup --folder ~/thermostat-backup
    python first_install.py backup --folder ~/thermostat-backup --port PORT

This only reads, and took about a minute. Go on if it says "Both readings are equal" and "original-app.bin is the original program for the way back without a cable". Otherwise the tool tells you why nothing can be installed.

> [!WARNING]
> The folder `thermostat-backup` is your way back to the original. Keep a second copy. It holds your passwords, so give it to nobody.

## 4. Install

The first command shows what would be written. The second one writes it, in about half a minute:

    python first_install.py install --port PORT --folder ~/thermostat-backup open-thermostat3-1.1.0-update.bin
    python first_install.py install --port PORT --folder ~/thermostat-backup open-thermostat3-1.1.0-update.bin --write

> [!WARNING]
> The new version now runs on trial. Until the trial is over, don't cut the power and don't use the tool: either brings the original back. That is meant to happen, and you can install again.

Open the thermostat's web page at its usual address: Menu, Firmware update. The trial is over when the page no longer says "on trial". That took a little over a minute and can take up to 11.

Your Wi-Fi, passwords, MQTT, sensors, schedule and heating settings are taken over.

## 5. The first heating

1. Unplug the cable. Put the thermostat back in its place while the circuit breaker is off, then switch the power and the boiler on.
2. Look at the Home page: "OpenTherm" has to say OK.
3. Set the target a degree above the room temperature. The dial says "Heating", and "Flame" shows a number once the burner is lit.
4. Set the target below the room temperature. Within a few minutes "CH setpoint" says "off" and the flame goes out.

[Go back](go-back.md) if it heats although the room is clearly too warm, if OpenTherm has no connection for more than 3 minutes, if settings are missing, or if it restarts again and again.

When you are away in winter, choose Vacation on the Home page, not Off: with the mode Off only Hybrid protects the house from frost ([more](settings.md#away-in-winter)).

## What is different at once

- PID switches the heating off in a warm room, also with "CH setpoint min" at 10 or more. For a lowest water temperature use the [PID floor](settings.md#pid-floor).
- MQTT commands that your broker keeps ("retain") are ignored when the thermostat connects.
- "DIYLESS cloud weather" is gone. If you used it, choose another source for the outside temperature on the Heating page. Its four entities "Diyless Out Sensor ..." disappear from Home Assistant.
- If you had the original with the PID floor patch, write down "CH setpoint min" before you switch. After the trial, answer "Use as PID floor" on the Heating page.

Later versions need no cable: Menu, Firmware update, "Install from a file".

## Trouble

| What you see | What to do |
|---|---|
| No port is listed, or the chip does not answer | Touch the screen so that it lights up. Try another cable or USB port |
| "Permission denied" on Linux | `sudo usermod -a -G dialout $USER`, then log in again |
| The screen stays dark after installing | Wait 12 minutes for the original to come back. Then unplug the thermostat, plug it in and wait a minute. Still dark: [restore the backup](go-back.md#3-by-cable) |
| The original is back | `python first_install.py trial --port PORT --folder ~/thermostat-backup` says why. Repeat step 4 |
| OpenTherm has no connection | Check both boiler wires, and that the boiler is on |
| No Wi-Fi | Choose the network again on the WiFi page of the screen |
| The time is wrong | Check the time zone on the Schedule page |
