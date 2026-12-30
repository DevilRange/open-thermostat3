#!/usr/bin/env bash
# Everything about the web page that can be checked without the original: syntax, rules, size, unit tests, use in Chrome if there is one.
# Needs node 22 or newer and python3; installs nothing.
set -u
cd "$(dirname "$0")/../.." || exit 1
failed=0

echo '== syntax'
while IFS= read -r file; do
  node --check "$file" || failed=1
done < <(find firmware/web tests/web -name '*.js')

echo '== rules and size'
python3 tests/web/check_files.py firmware/web || failed=1

echo '== unit tests'
node --test --test-reporter=dot 'tests/web/*.test.js' || failed=1

echo '== use in the browser'
if [ "${1:-}" = --no-browser ]; then
  echo 'LEFT OUT as asked'   # the gate: these tests need a quiet machine; run them before every change of the web page is merged
elif command -v google-chrome || command -v chromium || command -v chromium-browser; then
  python3 tests/web/browser_test.py || failed=1
else
  echo 'LEFT OUT: no Chrome here. Run tests/web/browser_test.py where there is one.'
fi

[ "$failed" -eq 0 ] && echo 'WEB TESTS PASSED' || echo 'WEB TESTS FAILED'
exit "$failed"
