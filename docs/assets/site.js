(() => {
  const root = document.documentElement;
  const toggle = document.querySelector('.theme-toggle');
  const media = window.matchMedia('(prefers-color-scheme: light)');
  const stored = localStorage.getItem('hyperdsp-theme');

  const applyTheme = (theme) => {
    const light = theme === 'light';
    root.dataset.euiTheme = light ? 'light' : 'dark';
    toggle?.setAttribute('aria-pressed', String(light));
    toggle?.setAttribute('aria-label', light ? 'Switch to dark theme' : 'Switch to light theme');
    document.querySelector('meta[name="theme-color"]')?.setAttribute('content', light ? '#e8eef2' : '#11171f');
  };

  applyTheme(stored || (media.matches ? 'light' : 'dark'));

  toggle?.addEventListener('click', () => {
    const next = root.dataset.euiTheme === 'light' ? 'dark' : 'light';
    localStorage.setItem('hyperdsp-theme', next);
    applyTheme(next);
  });

  if (!stored) {
    media.addEventListener('change', (event) => applyTheme(event.matches ? 'light' : 'dark'));
  }

  const revealTargets = document.querySelectorAll('[data-reveal]');
  if (!('IntersectionObserver' in window) || window.matchMedia('(prefers-reduced-motion: reduce)').matches) {
    revealTargets.forEach((target) => target.classList.add('is-visible'));
    return;
  }

  const observer = new IntersectionObserver((entries) => {
    entries.forEach((entry) => {
      if (!entry.isIntersecting) return;
      entry.target.classList.add('is-visible');
      observer.unobserve(entry.target);
    });
  }, { threshold: 0.14 });

  revealTargets.forEach((target) => observer.observe(target));
})();
