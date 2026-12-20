# NBUI Neo splash concepts

Vector source and PNG render for the Neo-style startup/update logo, plus
earlier layout previews for the boot/splash and update/install screens.

Dark-mode Neo palette (boot and install screens are always dark):
background `#181A21`, paper `#232630`, ink `#ECEEF2`, accent ink `#15161A`,
yellow `#F2D05A`, black shadow `#000000`.

- `nbui-logo.png` (440x192 RGBA, transparent) — horizontal `NBUI` wordmark
  inside a rounded selected-row card with ink border and hard shadow.
- `nbui-splash-screen.png` (1024x768) — earlier boot/splash screen layout preview.
- `nbui-update-screen.png` (1024x768) — earlier "Updating NBUI" installer screen preview.
- `nbui-install-screen.png` (1024x768) — earlier "Installing NBUI" installer screen preview.

The logo asset is the shipped logo for boot logos, install/update splashes and
the `res/logo.png` system logo. Boot and install screens are always dark mode,
so the logo uses the dark-mode palette rather than following the user's theme.
