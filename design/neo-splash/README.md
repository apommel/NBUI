# NBUI Neo splash concepts

Vector source and PNG render for the Neo-style startup/update logo, plus
earlier layout previews for the boot/splash and update/install screens.

Dark-mode Neo palette (boot and install screens are always dark):
background `#161B23`, paper `#202430`, ink `#EDEDE9`, accent ink `#13110E`,
yellow `#F1CC63`, black shadow `#000000`.

- `nbui-logo.png` (440x192 RGBA, transparent) — horizontal `NBUI` wordmark
  inside a rounded selected-row card with ink border and hard shadow.
- `nbui-splash-screen.png` (1024x768) — earlier boot/splash screen layout preview.
- `nbui-update-screen.png` (1024x768) — earlier "Updating NBUI" installer screen preview.
- `nbui-install-screen.png` (1024x768) — earlier "Installing NBUI" installer screen preview.

The logo asset is the shipped logo for boot logos, install/update splashes and
the `res/logo.png` system logo. Boot and install screens are always dark mode,
so the logo uses the dark-mode palette rather than following the user's theme.

## Boot logo backgrounds

The TrimUI bootloader displays `bootlogo.bmp` at its native size centered on
a black screen. The older NextUI boot logos were small `216x235` / `216x300`
BMPs with black backgrounds, so they needed no resolution-specific art but
could not show a non-black background around the logo. The NBUI boot logos
are full-screen 24-bit BMPs on `#161B23`, generated for each panel resolution
(Brick `1024x768`, Smart Pro `1280x720`, H700 sizes under
`skeleton/EXTRAS/Tools/h700/Bootlogo.pak/*/`).

`generate_bootlogos.py` regenerates every known preset from
`skeleton/SYSTEM/res/logo.png`. For a new device resolution:

```sh
python3 design/neo-splash/generate_bootlogos.py \
  --size 1280x720 --out skeleton/EXTRAS/Tools/tgXXXX/Bootlogo.pak/<device>/bootlogo.bmp
```

Add the new device/resolution (and its `Bootlogo.pak` folders if needed) to
`TARGETS` in the script so full regeneration covers it too.
