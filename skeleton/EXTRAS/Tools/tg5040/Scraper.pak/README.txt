Scraper (ScreenScraper)

NBUI does not include or embed ScreenScraper developer credentials.
You must request your own developer access from ScreenScraper.

In the Scraper tool, press Y for the setup screen at any time. It shows
these steps on the device.

The first launch creates this file on the SD card:

  /.userdata/shared/screenscraper.txt

The ".userdata" folder is hidden on macOS and Windows. Enable hidden
files (Finder: Cmd+Shift+., Explorer: View > Hidden items) or open the
card over adb.

Open it on a computer and fill in:

  devid=...
  devpassword=...

To get them:

  1. Create a free ScreenScraper account (optional, for higher limits).
  2. Request developer API access in the ScreenScraper forum:
     https://www.screenscraper.fr/forumsujets.php?frub=12
     (API documentation: https://www.screenscraper.fr/webapi2.php)
  3. Put the issued devid and devpassword in the file.

Those are developer credentials, not your normal ScreenScraper account.
You can optionally add your own account to raise the request limit:

  ssid=...
  sspassword=...

The tool shows "Credentials: INCOMPLETE" until devid and devpassword
are filled in.
