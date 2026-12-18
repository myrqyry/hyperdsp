# HyperDSP GitHub Pages

The project site is a dependency-free static build in `docs/`.

- Live URL: https://myrqyry.github.io/hyperdsp/
- Entry point: `docs/index.html`
- Project styles: `docs/assets/site.css`
- Shared visual contract: `docs/assets/expressive-ui/`
- Progressive enhancement: `docs/assets/site.js`

The `pages.yml` workflow validates local references, uploads `docs/`, and deploys through GitHub Pages. It runs for site changes on `main` and can also be dispatched manually.

## Local preview

```sh
python3 -m http.server 8080 --directory docs
```

Open http://localhost:8080/.

## Validation

```sh
python3 .github/scripts/check_pages_site.py docs
node --check docs/assets/site.js
node ../neumorphic-ui/scripts/sync-web-style.mjs --check docs/assets/expressive-ui
```

The shared files are vendored so Pages has no external runtime dependency. Change project-specific presentation in `site.css`; resync the shared contract from `neumorphic-ui` instead of hand-editing the vendored files.
