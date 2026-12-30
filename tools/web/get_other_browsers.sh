#!/usr/bin/env bash
# Gets Firefox and WebKit, the engine of Safari, for tests/web/other_browsers.py: Playwright and its two browsers, about 0.3 GB.
# Everything goes to .toolchain/other-browsers (not in git), nothing is installed on the computer. To get rid of it, delete that folder.
set -euo pipefail
cd "$(dirname "$0")/../.."
folder=$PWD/.toolchain/other-browsers
mkdir -p "$folder/packages" "$folder/home"
export PIP_CACHE_DIR=$folder/cache PIP_DISABLE_PIP_VERSION_CHECK=1 PLAYWRIGHT_BROWSERS_PATH=$folder/browsers
python3 -m venv --system-site-packages "$folder/venv"   # Pillow of the system, for tools/web/compare_pages.py
"$folder/venv/bin/pip" install --quiet --only-binary=:all: playwright==1.66.1 greenlet==3.5.6
"$folder/venv/bin/playwright" install firefox webkit || true   # it also complains about missing libraries; they come next

# Libraries that WebKit needs and this computer has not: unpacked beside WebKit, not installed (Debian and Ubuntu).
libraries=$(echo "$folder"/browsers/webkit-*/minibrowser-wpe/lib)
[ -d "$libraries" ] || { echo 'WebKit was not downloaded'; exit 1; }
(cd "$folder/packages" && apt-get download libmanette-0.2-0 libhidapi-hidraw0 && for package in *.deb; do dpkg-deb -x "$package" .; done)
cp -P --remove-destination "$folder"/packages/usr/lib/*/lib*.so.* "$libraries/"

HOME=$folder/home "$folder/venv/bin/python" - <<'END'   # do both start?
from playwright.sync_api import sync_playwright
with sync_playwright() as playwright:
    for browser in (playwright.firefox, playwright.webkit):
        program = browser.launch()
        print(browser.name, program.version)
        program.close()
END
echo "Firefox and WebKit are in $folder"
