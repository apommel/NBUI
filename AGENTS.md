# Agent workflow

- Commit after every turn.
- Never push unless the user explicitly asks for a push in that turn.
- One push is not permission for future pushes. Ask for and receive fresh
  explicit permission before every push.
- After every push, ask the user whether a CI build and release should be
  run. Do not trigger one until they confirm.
- Keep experimental work on its own branch. Do not merge an experiment into
  `main` without explicit permission.

## CI builds and releases

- `CI` (`ci.yaml`) and `Development/Desktop` (`dev.yaml`) are disabled manually
  in GitHub Actions; do not wait on them. Verify with local builds or a release.
- **NBUI versioning:** releases are tagged `YY.X` (no `v` prefix), where `YY`
  is the current two-digit UTC year and `X` increments by 1 on every NBUI
  release, independent of year changes. Counting from 0 at the first public
  NBUI release, the eight releases `v6.15.1` through `v6.18.0` are updates
  `0` through `7`, so the first release under the new scheme is `26.8`.
  The release workflow computes the next tag from the latest `YY.X` tag (and
  defaults to `26.8` before the first one exists).
- Releases are cut from `main` by manually dispatching the active
  **Release NextUI** workflow (`release.yaml`). It computes and pushes the next
  `YY.X` tag, builds `all`/`base`/`extras` zips plus `UpdaterNB.pakz`, and
  publishes the GitHub release:
  ```sh
  gh workflow run release.yaml --repo radther/NBUI --ref main
  gh run list --repo radther/NBUI --workflow release.yaml --limit 3
  gh run watch <run-id> --repo radther/NBUI --exit-status
  gh release view <tag> --repo radther/NBUI
  ```
- Before reporting a release as done, confirm the run succeeded, the tag points
  at the expected `main` SHA, and every asset (including `UpdaterNB.pakz`) is
  attached.
- ScreenScraper app credentials are injected from repository secrets
  (`SCREENSCRAPER_DEVID`, `SCREENSCRAPER_DEVPASSWORD`). Never put real
  credentials in git, public files, or build logs.

# Project notes

- See `UI_NOTES.md` for the Neo UI design language and the in-game UI notes.
- Always use the shared UI library, palette roles, and styles in
  `workspace/all/common/neo.h` / `neo.c` (and the shared chrome:
  `NEO_header`, `NEO_blitHardwareGroup`, `NEO_blitButtonGroup`, `NEO_message`).
  This library is used by both the main UI and every pak/app bundled with the
  firmware.
- Put common visual patterns (e.g. offset hard shadows, thick outlines, cards,
  badges, text helpers) in reusable shared functions instead of duplicating
  them per screen. If you create a new component, add it to the shared library
  so the main UI and all bundled paks/apps can use it.
- Use `NEO_color(...)` roles (`NEO_ROLE_*`) and shared geometry/constants
  rather than hard-coded colours so light/dark themes and layouts stay
  consistent.
