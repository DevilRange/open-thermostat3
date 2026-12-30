// Sets the colours before anything is drawn (spec 03e, 5.4). A plain script in the head: the browser waits for it.
(() => {
  const STORAGE_KEY = 'dl_theme';
  const PAGE_COLOURS = { light: '#F7F9FA', dark: '#11161B' };
  const root = document.documentElement;
  const computerIsDark = matchMedia('(prefers-color-scheme: dark)');

  function chosen() {
    try {
      const stored = localStorage.getItem(STORAGE_KEY);
      return Object.hasOwn(PAGE_COLOURS, stored) ? stored : 'auto';
    } catch {
      return 'auto'; // storage is switched off in this browser
    }
  }

  function apply(choice) {
    const automatic = computerIsDark.matches ? 'dark' : 'light';
    const theme = choice === 'auto' ? automatic : choice;
    root.dataset.theme = theme;
    root.toggleAttribute('data-chosen', choice !== 'auto');
    document.querySelector('meta[name="theme-color"]').content = PAGE_COLOURS[theme];
  }

  function choose(choice) {
    try {
      if (choice === 'auto') localStorage.removeItem(STORAGE_KEY);
      else localStorage.setItem(STORAGE_KEY, choice);
    } catch {
      // Not stored; it still applies to this page.
    }
    apply(choice);
  }

  computerIsDark.addEventListener('change', () => apply(chosen()));
  apply(chosen());
  window.ot3Theme = { chosen, choose };
})();
