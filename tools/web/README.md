# Tools for the web page
Python 3 with the standard library; the comparison also needs Pillow (`python3-pil`), the browser parts Chrome or Chromium and `unshare`. The browser runs in a network of its own: only our simulated thermostat can be reached.

| File | Purpose |
|---|---|
| `mock_thermostat.py FOLDER [--scenario NAME]` | simulated thermostat for a folder of page files (specs 03c, 04b); values in `mock_scenarios.py`, rules in `mock_state.py` |
| `mock_update.py` | its part for the update from a file (F08): checks, requests, and example files, one for each refusal |
| `compare_pages.py capture FOLDER OUT` | opens the page in all states of `page_cases.py` on four screens and records pictures, texts, controls and requests |
| `compare_pages.py compare REFERENCE NEW` | reports every difference, exit code 1 if there is one; details and marked pictures in `NEW` |
| `read_comparison.py RESULT EARLIER` | reads the text result of a comparison with the original's recordings; exit code 1 if an area is new or fewer pictures are equal, an error for a line it does not understand |
| `selftest.py` | proves that the comparison finds planted faults and nothing else; uses its own small page, runs without vendor files |
| `other_browser.py` | Firefox, or WebKit, the engine of Safari, with the same methods as `browser.py`; for `tests/web/other_browsers.py` and `compare_pages.py capture --browser` |
| `get_other_browsers.sh` | gets these two browsers, about 0.3 GB, into `.toolchain/other-browsers/` |

`--only home` and `--screen phone-light` limit both commands. A full recording opens four browsers and takes about 4 minutes; start it with `tools/run/heavy.sh`.
Limits of the comparison are 0 pixels and 0 colour steps. Known exception: a few computer pictures differ by 1 or 2 colour steps from one recording to the next; check only those states again with `--colour-tolerance 2`. Record both pages on the same computer: fonts and browser version count.
The reference recordings of the original are private (`reference/web-screens/`).

## Firefox and WebKit
`tools/web/get_other_browsers.sh` once, then `.toolchain/other-browsers/venv/bin/python` instead of `python3` for `tests/web/other_browsers.py` and for `compare_pages.py capture --browser firefox` or `webkit`.
Fonts and lines are drawn differently there: compare two pages in the same browser, never Chrome's pictures with those of another one.
Not covered: Safari itself and iPhones (enlarging a tapped field, the bars of the browser, a real finger), and Firefox on Android.
