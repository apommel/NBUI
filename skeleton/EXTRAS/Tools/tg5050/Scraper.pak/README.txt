Scraper (ScreenScraper)

The first launch creates this file on the SD card:

  /.userdata/shared/screenscraper.txt

The ".userdata" folder is hidden on macOS and Windows. Enable hidden
files (Finder: Cmd+Shift+., Explorer: View > Hidden items) or open the
card over adb.

Open it on a computer and fill in:

  devid=...
  devpassword=...

Those are ScreenScraper developer credentials, not your normal
ScreenScraper account. Request them at:

  https://www.screenscraper.fr/

You can optionally add your own account to raise the request limit:

  ssid=...
  sspassword=...

The tool shows "Credentials: INCOMPLETE" until devid and devpassword
are filled in.
