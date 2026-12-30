#!/usr/bin/env python3
"""The browser tests of our page in Firefox and in WebKit, the engine of Safari, against the simulated thermostat.
Get them with tools/web/get_other_browsers.sh, then, one browser after the other, through tools/run/heavy.sh:
    .toolchain/other-browsers/venv/bin/python tests/web/other_browsers.py [--browser firefox|webkit] [TEST ...]
No real Safari and no real finger: see tools/web/other_browser.py. For pictures: tools/web/compare_pages.py capture --browser firefox."""
import argparse
import sys
from pathlib import Path

import browser_test  # first: it knows the folder of the next ones
from browser import isolate
from browser_test_pages import wait_for
from browser_test_server import ADDRESSES, SERVER_TESTS
from mock_thermostat import MockServer
from other_browser import OtherBrowser
from packed_page import page_as_sent
from page_cases import PAGE_CLOCK, TIME_ZONE

FOLDER = Path(__file__).resolve().parents[2] / 'firmware/web'
SCREENS = ((320, 640), (360, 740), (390, 844), (844, 390), (1280, 900))
# Controls that reach over the window or over the edge of a card, which cuts them off.
CUT_OFF = """[...document.querySelectorAll('button, a, input, select, summary')].filter(control => {
  if (!control.checkVisibility()) return false;
  const { right } = control.getBoundingClientRect();
  for (let around = control.parentElement; around; around = around.parentElement)
    if (getComputedStyle(around).overflowX !== 'visible' && right > around.getBoundingClientRect().right + 1) return true;
  return right > innerWidth + 1;
}).map(control => control.ariaLabel || control.textContent || control.type)"""
# Tests that say nothing about our page there: name -> (browsers, why). Each was looked at (2026-12-30).
LEFT_OUT = {
    'finger_beside_the_knob_scrolls': ('firefox webkit', 'only a real finger scrolls'),
    'long_topics_break': ('firefox', 'also expects the fault of the original (B103), which Firefox does not have'),
    'password_as_it_stands_in_the_field': ('firefox', "sets the password without an event, so Firefox's note stays open over the button"),
    'setpoints_fit_on_a_narrow_phone': ('webkit', 'needs AM/PM, and its time field always has 24 hours; every_page_fits looks at them'),
    'time_typed_with_keys': ('webkit', 'its time field does not go on to the minutes by itself; "11:45" works'),
}


def is_left_out(test, kind):
    browsers, _ = LEFT_OUT.get(test.__name__, ('', ''))
    return kind in browsers


def every_page_fits(browser, server):
    """On every screen, light and dark: nothing is wider than the window, no control is cut off."""
    server.fixes, found = True, []
    for address in ADDRESSES:
        for number, (width, height) in enumerate(SCREENS):
            server.load('schedule on')
            browser.new_page(width, height, 1, bool(number % 2), PAGE_CLOCK, TIME_ZONE)
            browser.open(server.address + address)
            wait_for(browser, "document.querySelector('main')?.children.length")
            browser.run("for (const section of document.querySelectorAll('details')) section.open = true")
            browser.settle()
            if browser.run('document.documentElement.scrollWidth > innerWidth') or browser.run(CUT_OFF):
                found.append(f'{address}, {width} px wide: {browser.run(CUT_OFF)}')
    assert not found, '; '.join(found)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--browser', choices=('firefox', 'webkit'), action='append', help='only this one')
    parser.add_argument('tests', nargs='*', metavar='TEST', help='only these')
    wanted = parser.parse_args()
    tests = [every_page_fits, *browser_test.TESTS, *map(browser_test.with_fixes, SERVER_TESTS)]
    if unknown := set(wanted.tests) - {test.__name__ for test in tests}:
        parser.error('no such test: ' + ', '.join(sorted(unknown)))
    isolate()  # no network but the simulated thermostat
    failed = 0
    with page_as_sent(FOLDER) as folder:
        server = MockServer(folder, clock=lambda: PAGE_CLOCK)
        server.start()
        try:
            for kind in wanted.browser or ('firefox', 'webkit'):
                chosen = [test for test in tests if test.__name__ in wanted.tests or not wanted.tests and not is_left_out(test, kind)]
                print(f'== {kind}', flush=True)
                with OtherBrowser(kind) as browser:
                    failed += browser_test.run_tests(chosen, browser, server)
        finally:
            server.stop()
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
