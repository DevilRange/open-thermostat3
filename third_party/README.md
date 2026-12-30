# Third-party code

Unmodified copies, except the icons named under "Changed icons". A file of ours that takes code from here keeps the original copyright line and names the source.

**For a release:** the finished file also contains ESP-IDF, its libraries and the compiler's. `tools/release/make_notices.py` finds all parts in the link map and writes their licences into one file, which belongs next to every `open_thermostat3.bin`:
`python3 -I tools/release/make_notices.py releases/VERSION THIRD_PARTY_NOTICES.txt`. A part without an entry in `tools/release/parts.toml` stops it.

Read while this was written, and not included: DIYLESS's open repositories [ble-repeater](https://github.com/diyless/ble-repeater), [esp32-wifi-thermostat](https://github.com/diyless/esp32-wifi-thermostat), [home-assistant-opentherm-thermostat](https://github.com/diyless/home-assistant-opentherm-thermostat), [opentherm-gateway-simple](https://github.com/diyless/opentherm-gateway-simple) and [esphome-opentherm-thermostat](https://github.com/diyless/esphome-opentherm-thermostat) (all MIT).

| Folder | Source | Commit | Licence |
|---|---|---|---|
| ihormelnyk_opentherm_library (only read, not in the firmware) | https://github.com/ihormelnyk/opentherm_library | 66cded4 | MIT |
| doctest (tests only) | https://github.com/doctest/doctest | v2.5.3 | MIT |
| `firmware/patches/nvs_interrupted_update.patch` (house build) | https://github.com/espressif/esp-idf | 40da083 | Apache 2.0 |
| `core/src/hybrid_pow.cpp` (made from it; the notice stands in the file) | https://github.com/freebsd/freebsd-src, `lib/msun/src/e_powf.c` | - | Sun Microsystems 1993: free if the notice is kept |
| LovyanGFX (library of the build, not in this folder; panel) | https://github.com/lovyan03/LovyanGFX | 1.2.26 | FreeBSD (BSD 2-clause); parts MIT |
| `firmware/components/board/src/panel_commands.h` (recorded from the original; nearly the same list stands in LovyanGFX, `Panel_ST7701`) | the same | 1.2.26 | the same |
| mdns (library of the build, not in this folder) | https://github.com/espressif/esp-protocols, `components/mdns` | 1.11.3 | Apache 2.0 |
| licence_texts (only texts that the publishers' packages lack) | https://github.com/freebsd/freebsd-src, head of `sys/net80211/ieee80211.c`; https://www.mozilla.org/media/MPL/2.0/index.txt | 2026-12-30 | BSD 2-clause; MPL 2.0 |
| lvgl (screen) | https://github.com/lvgl/lvgl | v8.4.0 | MIT |
| phosphor (screen; `cpu-bold` is the built-in sensor) | https://github.com/phosphor-icons/core, npm package @phosphor-icons/core | 2.1.1 | MIT |
| mage-icons (screen) | https://github.com/Mage-Icons/mage-icons, through npm package @iconify/json | @iconify/json 2.2.574 | Apache 2.0 |
| health-icons (screen) | https://github.com/resolvetosavelives/healthicons, through @iconify/json; only its calendar, as a part of `calendar-time-five` of boxicons | 3.1.0 | icons CC0 1.0 |
| keyline-icons (screen) | https://github.com/keyline-icons/keyline-icons, through @iconify/json | @iconify/json 2.2.574 | MIT |
| material-icons (screen) | https://github.com/google/material-design-icons, `src/action/settings_brightness/materialicons/24px.svg` and `wb_cloudy`, style sharp | 4.0.0 | Apache 2.0 |
| vk-icons (screen) | https://github.com/VKCOM/icons, npm @vkontakte/icons | 3.86.0 | MIT |
| energy-icons (screen) | https://github.com/Sam-r-passmore/energy-icons, through @iconify/json | @iconify/json 2.2.574 | MIT |
| fluent-icons (screen) | https://github.com/microsoft/fluentui-system-icons, through @iconify/json | 1.1.348 | MIT |
| boxicons (screen) | https://github.com/box-icons/boxicons, through @iconify/json | 2.1.4 | MIT |
| noto-emoji (screen) | https://github.com/google/fonts/tree/main/ofl/notoemoji, npm @fontsource-variable/noto-emoji | 6.0.0 | OFL 1.1 |
| lucide-screen (screen; apart from `lucide`, because a test of the web page allows only its own icons there) | npm `lucide-static`, https://github.com/lucide-icons/lucide | 0.330.0 | ISC |
| basil (screen: `fire-solid`) | Basil Icons by Craftwork, through @iconify/json | @iconify/json 2.2.574 | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| opentherm (screen) | the symbol on the cover of the OpenTherm Protocol Specification 2.2 (2003) | 2003 | none: trademark of the OpenTherm Association. This project is not certified by the association or connected with it; the symbol only shows the OpenTherm connection |
| lovyangfx_font4 (screen) | https://github.com/lovyan03/LovyanGFX, `src/lgfx/Fonts/Font32rle.h`: "Font4", which comes from https://github.com/Bodmer/TFT_eSPI | 1.2.26 | FreeBSD (BSD 2-clause) |
| tex-gyre-heros (screen) | https://ctan.org/pkg/tex-gyre-heros, `opentype/texgyreheros-regular.otf` | 2.004 | GUST Font License (LPPL 1.3c) |

**Changed icons.** Files whose names end in `-fitted`, `-cut` or `-mqtt`, and `calendar-time-five`, were changed for the screen; each says how in a comment, and the file it was made from lies next to it. **Credit:** "fire-solid" is from
[Basil Icons by Craftwork](https://www.figma.com/community/file/931906394678748246), licence [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); it was changed for the heating symbol
of the screen: mirrored, other size and line width, a smaller copy of the flame cut out. The word in `wb_cloudy-mqtt` is set in Raleway ExtraBold (OFL 1.1); only its outlines are here, not the font.
The icons in `tools/assets/shapes/` are our own simple shapes; `tools/assets/icon_fit/shapes.py` fitted their sizes and places to the original's pictures.

## Time zones of the web page
| Folder | Source | Commit | Licence |
|---|---|---|---|
| posix_tz_db | https://github.com/nayarsystems/posix_tz_db, file `zones.json` (tzdata 2022g) | 4b9caa30 | MIT; the holder's name was never filled in there |

`firmware/web/js/time-zones.js` holds the same names and rules in a shorter form; `tests/web/week.test.js` compares both.
The 19 newer rules there (tzdata 2026f, public domain) were read from the files of the system package `tzdata`; `tests/web/check_time_zones.py` compares them.

## Icons of the web page
Only the files that the page uses, unaltered (in `icons.js` the two strokes of `x` stand in one path). `tests/web/icons.test.js` compares them with `firmware/web/js/icons.js` and `firmware/web/img/icon.svg`.

| Folder | Source | Version | Licence |
|---|---|---|---|
| feather | npm `feather-icons` 4.29.2 (SHA-1 b03a4758...), https://github.com/feathericons/feather | 4.29.2 | MIT, (c) 2013-2023 Cole Bemis |
| lucide | npm `lucide-static` 0.330.0 (SHA-1 c72f0517...), https://github.com/lucide-icons/lucide; `wifi` from 0.105.0 (SHA-1 7fa1d724...) | 0.330.0, 0.105.0 | ISC, (c) Lucide Contributors; parts MIT, (c) Cole Bemis. Same text in both versions |
| basil | [Basil Icons by Craftwork](https://www.figma.com/community/file/931906394678748246), file from https://api.iconify.design/basil/processor-solid.svg | 2026-12-29 | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Colour and size were changed for the tab picture |

## Screen
| Folder | Downloaded file, SHA-256 | Left out |
|---|---|---|
| lvgl | `archive/refs/tags/v8.4.0.tar.gz`, `3b454d602e1667b9bd2c434f5e8156753d92cf3e71fc40a0cb0d99fca9a605be` | everything except `src/`, `lvgl.h`, `LICENCE.txt`; in `src/font/` all fonts except Montserrat 14, 20, 26, 32, 36, 38; `src/extra/libs/freetype/arial.ttf` (Arial is not free) |
| phosphor | `core-2.1.1.tgz`, `313332be6190b724da24107addd781799b48bf76b13963f24501112ffe1baadd` | all icons that `tools/assets/make_public_assets.py` does not name |
| mage-icons, health-icons, keyline-icons, energy-icons, fluent-icons, boxicons, basil (`fire-solid`) | `json-2.2.574.tgz` (@iconify/json), `ec5fb9df8ab2f24090c1acf075848bc3bb826f05fcd1b3db22f7c0c2299f88ca` | the same. The drawings are unchanged, except in the changed icons; the `<svg>` element around them is ours. Licence texts from the main branch of each project, 2026-12-29 |
| material-icons | the two files, `1e5083f9246662bf9055410778bc736f424d4615570fbe22f20e657b52b8914d` (settings_brightness) and `926db977d8459b5bab6d54a499dfab5eebb72d133e3624a114c21e1722571ac2` (wb_cloudy) | everything else |
| vk-icons, noto-emoji, opentherm | not the packages but the files as they lie here: `3fe6457d681b9388501c4872961ba86d507564b2f80eac3d7b55db365c24e8bb` (hand_20), `01d1a413acf14f79f50cc21afbdfbc6624de8d4c32d18aaf7aa57e0a0c7836f3` (u1fa78), `f63a6d3cb0fa6e1667139dba6b36473724154aae8355333a54a6b184d93d7ab2` (opentherm) | everything else |
| tex-gyre-heros | the font file, `6ae1a09d5a940367b7aaaa91ee8bd8a2c333bfe193e7096e23f931357d62081f` | all other styles and formats |
| lovyangfx_font4 | the font file, `611a53d8e1c89ec55ac0ac49e954d36ba6308a5e35aca34647b05a7a48d5f20b`, and the library's `license.txt` | everything else |

- `lvgl_config/lv_conf.h` is ours: the settings of LVGL for the screen.
- LVGL's Montserrat fonts are Montserrat Medium (OFL 1.1) with symbols of Font Awesome 5 Free (font: OFL 1.1). Licence texts: `lvgl_fonts/`, from the publishers' repositories on 2026-12-29 (JulietaUla/Montserrat; FortAwesome/Font-Awesome, branch 5.x). The OFL text itself stands in the first.
- Made from these files, not copied: `firmware/components/screen/assets/` (icons as pictures, large digits as a bitmap font) and `.../fonts/` (Font4 as an LVGL font, unchanged pixel by pixel). The digits are TeX Gyre Heros in another format and therefore have another name, as its licence asks.
  Converter of the digits: lv_font_conv 1.5.3 (npm, MIT), `9f64fb8eb553dbab1990402eae74afbafd80b4f39a8314a01484083b6ed1000d`, only needed to convert again.
