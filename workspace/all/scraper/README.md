# ScreenScraper backend

Headless ScreenScraper client for the NBUI ROM library. It stores metadata and
the physical-media scans the launcher uses for its floating 3D artwork.

## What it does

- Walks `Roms/<system>/` recursively and skips sidecars such as saves,
  screenshots and existing artwork.
- Maps NextUI system folders to ScreenScraper system ids, including disc
  systems such as PlayStation, PSP, Sega CD, Saturn and Dreamcast, plus DS and
  arcade sets.
- Hashes raw cartridge ROMs with CRC32, MD5 and SHA-1. Disc images and
  archives are matched by filename/size because their on-disk hash is not the
  hash ScreenScraper indexes.
- Recognises cue/gdi/ccd/mds descriptors and skips their track files, so a
  folder-based disc game is scraped once instead of once per track.
- Calls `jeuInfos.php` and stores a normalized metadata sidecar.
- Downloads the `support-2D` media: the 2D cartridge label or disc scan.
  Multi-disc games get one image per disc.
- Downloads the best-region `box-2D` front cover as `<rom-name>.png` (or
  `.jpg` when ScreenScraper only provides JPEG), which Game Tracker uses for
  its game-row thumbnails.
- Uses metadata schema version 2; existing schema 1 sidecars are re-scraped
  once on the next run so they pick up box art.
- Never stores raw ScreenScraper responses. They contain the API credentials
  in `commandRequested` and in media URLs.

## Output

For `Roms/Game Boy Advance (GBA)/Metroid Fusion (USA).gba`:

```text
Roms/Game Boy Advance (GBA)/.media/Metroid Fusion (USA).json
Roms/Game Boy Advance (GBA)/.media/Metroid Fusion (USA).support.png
Roms/Game Boy Advance (GBA)/.media/Metroid Fusion (USA).png
```

Multi-disc example:

```text
Roms/Sony PlayStation (PS)/Final Fantasy VII.m3u
Roms/Sony PlayStation (PS)/.media/Final Fantasy VII.json
Roms/Sony PlayStation (PS)/.media/Final Fantasy VII.support-1.png
Roms/Sony PlayStation (PS)/.media/Final Fantasy VII.support-2.png
Roms/Sony PlayStation (PS)/.media/Final Fantasy VII.support-3.png
```

The metadata file contains the matched game id/rom id, selected title, release
date, developer, publisher, players, rating, genres, English synopsis (falling
back to another language) and the downloaded media entries. A lookup with no
match writes a small `not_found` sidecar so it is not retried on every run.

## Credentials

ScreenScraper uses two credential pairs:

- `devid`/`devpassword` identify the **application** (`NBUI-Scraper`).
- `ssid`/`sspassword` identify an optional **user** account and raise limits.

### Release builds

Official NBUI release builds compile in the application's developer pair. The
Scraper shows `Credentials: BUILT-IN` and works out of the box at the basic
rate. Users can add their own account in `/.userdata/shared/screenscraper.txt`
for a higher request limit.

The developer pair is injected at build time from a gitignored
`workspace/all/scraper/credentials.env`:

```text
SCREENSCRAPER_DEVID=...
SCREENSCRAPER_DEVPASSWORD=...
SCREENSCRAPER_SOFTNAME=NBUI-Scraper
```

`gen_credentials_header.py` turns that into `sc_builtin.h`; the values never
appear on the compiler command line or in build logs. Both files are
gitignored. In CI, the release workflow writes `credentials.env` from the
`SCREENSCRAPER_DEVID` and `SCREENSCRAPER_DEVPASSWORD` repository secrets.

### Source builds without app credentials

Without `credentials.env`, the build requires each user to supply their own
developer credentials. The first launch of **Tools → Scraper** creates
`/.userdata/shared/screenscraper.txt` as a template. The `.userdata` folder is
hidden in Finder and Explorer, so enable hidden files or open the card over
adb. The file looks like this:

```text
devid=...
devpassword=...
softname=NBUI-Scraper

# Optional: a personal ScreenScraper account raises the request rate.
ssid=...
sspassword=...
```

To get the developer values:

1. Create a free ScreenScraper account if you want the higher rate limit.
2. Request developer API access in the ScreenScraper forum:
   https://www.screenscraper.fr/forumsujets.php?frub=12
   (API documentation: https://www.screenscraper.fr/webapi2.php)
3. Put the issued `devid` and `devpassword` in the file.

`devid`/`devpassword` are **developer** credentials, not your normal site
login. `ssid`/`sspassword` are optional and only raise the request limit.

The tool shows `Credentials: INCOMPLETE` and a reminder until both developer
values are filled in. Do not commit this file. A different location can be
passed with `--credentials`.

## Usage

On the Brick, launch **Tools → Scraper**. The tool lists the ROM folders on
the card, shows Wi-Fi and credential tags, and turns into a live game list
while scraping: the current game is highlighted in yellow, finished games are
shown in black above, upcoming games are dimmed below, and two progress bars
show the current game's progress and the overall `x of y done` count. The
finished screen summarizes matched, not-found, skipped and error counts and
returns to the main screen with **A OK**. Press **X** on the main screen to
clear the scraped cache: after confirming, every `.media` folder under `Roms`
(metadata and support artwork) is removed while ROMs and credentials stay.
Counts include disc descriptors inside game folders, so folder-based
PlayStation and Dreamcast libraries appear alongside cartridge systems.
Choose **All systems** or one system, press A, and press B to stop a running
scrape. Press **Y** at any time for the on-device credential setup screen.

The backend accepts `--events` to emit structured `@@` progress lines for the
UI; `SC_download` streams byte progress while downloading support artwork.

The same backend can still be run over adb:

```sh
scraper.elf                        # all mapped systems
scraper.elf --system GBA           # one folder or suffix
scraper.elf --force                # overwrite existing metadata/images
scraper.elf --no-media             # metadata only
scraper.elf --dry-run --verbose    # list candidates without network calls
scraper.elf --limit 5              # stop after five ROMs
```

On the Brick the release copies the binary to
`/.system/tg5040/bin/scraper.elf`, so it can be run over adb:

```sh
adb shell /.system/tg5040/bin/scraper.elf --system GBA
```

The device must be online before running a real scrape. The scraper uses the
same curl/DNS path as the rest of NextUI; if Wi-Fi is disconnected it reports
`HTTP -1`. `--dry-run` still works offline and is a quick check that the
credentials file and folder mappings are correct.

Credentials for the current device are at
`/.userdata/shared/screenscraper.txt`; they are not part of the release.

## Limitations / next steps

- Only `support-2D` and `box-2D` are downloaded. Screenshots, wheels, 3D boxes
  and manuals are not fetched yet.
- The system table covers the bundled NextUI systems and common suffixes.
  Unknown folders are skipped; add their suffix to `system_suffixes` in
  `scraper.c`.
- Disc hashing (CHD/CUE/GDI/M3U) is not implemented; those are matched by
  filename so a heavily renamed or translated disc may miss.
