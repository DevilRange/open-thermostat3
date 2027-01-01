# Open Thermostat 3

Open firmware for the DIYLESS OpenTherm Thermostat 3. It replaces the original firmware 3.0.0 and keeps the look of the screen and the web page, your settings and your Home Assistant entities. An owner of the thermostat made it. It is not a DIYLESS product.

<p>
  <img src="docs/images/screen.png" width="300" alt="Heating page on the thermostat's screen">
  <img src="docs/images/home-page.png" width="230" alt="Home page in the browser of a phone">
</p>

> [!WARNING]
> This firmware controls a heating boiler. So far it has run on one thermostat with one boiler, since 30 December 2026.
> The boiler's own safety devices keep working; this firmware does not replace them.
> Make the backup first, and be at home for the first heating. Don't use it where a heating failure does damage, for example in an empty house in winter.
> You use it at your own risk. If your thermostat does what you need, keep the original.

## Status

Version 1.1.1. On the real thermostat, with an Immergas combi boiler, version 0.9.0 was installed, came back to the original by itself after a power cut, was installed again and has heated. 1.1.0 and 1.1.1 were installed from a file on 1 January 2027. 1.1.1 runs there now, but has not heated yet, and its restart of the second chip has not been needed yet. [What was tried, and where](docs/tested.md).

I can't promise updates or support. Forks are welcome.

## What is different

These are the main points, and [there are more](docs/differences.md). Otherwise it should behave like the original 3.0.0. Your settings stay as they are, and new ones start switched off or with the original's values. A thermostat that has never heated starts with a gentler PID.

New:
- PID floor: the lowest water temperature the PID may ask for, as a setting of its own
- Burner protection: the boiler rests after short burns, so it starts less often
- The built-in sensor can take over if the chosen room sensor fails
- Boost with your own temperature and duration; Boost, Away and Vacation also from Home Assistant
- Bluetooth thermometers that send BTHome v2 (unencrypted) are found
- Updates from a file; if the new version does not work, the old one comes back

Corrected, for example:
- PID switches the heating off in a warm room, also with "CH setpoint min" at 10 or more
- The link to the boiler no longer stops 49.7 days after a start (seen in the emulator)
- After a restart the schedule applies at once
- A built-in or wired room sensor that fails is noticed after 2 minutes

Not included: DIYLESS's app, account, remote access, weather and update servers.

## Guides

- [Switch to it](docs/switch.md): once with a USB cable and a computer with Python
- [Go back to the original](docs/go-back.md)
- [New settings and Home Assistant](docs/settings.md)
- [Develop](docs/develop.md), with a [map of the code](docs/architecture.md#code-map)

## Known limits

- It has not yet run for a winter, or with a second boiler.
- Burner protection has only paused simulated boilers so far.
- "Go back" on the page and restoring the backup by cable have not been tried on a real thermostat.
- There is no web installer. The first installation needs a backup of your own thermostat, and the tool on your computer makes it.

## Why this exists, and thanks

This project would not have been possible without DIYLESS: the hardware, their firmware and the code they have published. Thank you.

From the outside, they seem to have less time for the Thermostat 3 than they used to. Some owners still have problems with it or wish for more. This is meant for them, and I don't want to infringe on DIYLESS's work. Please don't ask DIYLESS for help with this firmware.

I don't have the time to maintain it in the long run. If you want to take it further, please fork it.

## How this was made

AI agents (Claude, by Anthropic) wrote the code, the tests and most of the documents, from 29 to 31 December 2026. I decided what it should do and tried it on my own thermostat. I have read parts of the code, not every line, and C++ is not my main language.

The agents read the original firmware and ran it in an emulator, wrote down how it behaves (`specs/`), and wrote this program from those descriptions. It contains no code of the closed firmware. The look, the names of settings and many short texts follow the original on purpose, so that switching is easy.

The heating control is compared with recorded behaviour of the original and was run in simulated houses.

The work was done in a local repository. This one begins with a single commit.

## Report a problem

[Open an issue](../../issues) with the version, your boiler and what happened. Reports are read, but I can't promise an answer or a fix. Others are welcome to help. Never attach a backup, a settings file or a crash report: they contain your passwords.

## Licence and names

Our own code: [MIT](LICENSE). Third-party parts keep their own licences: see the [list](third_party/README.md), and for the finished file `THIRD_PARTY_NOTICES.txt` in each release. The flame and the tab icon are from [Basil Icons by Craftwork](https://www.figma.com/community/file/931906394678748246), [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/), changed.

DIYLESS and OpenTherm are names and marks of their owners. This project is not affiliated with or certified by them. The name DIYLESS stays in Home Assistant and in the set-up Wi-Fi, so that Home Assistant keeps working after you switch.
