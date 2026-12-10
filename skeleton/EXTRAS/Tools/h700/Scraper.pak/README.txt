Scraper (ScreenScraper)

In the Scraper tool, press Y for the setup screen at any time.

Release builds may include NBUI's app developer credentials. If the tool
shows "Credentials: BUILT-IN", no developer keys are needed. You can still
add your own ScreenScraper account for a higher request limit.

If it shows "Credentials: INCOMPLETE", this build needs your own developer
credentials. The first launch creates this file on the SD card:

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

Optional: add your own ScreenScraper account to raise the request limit:

  ssid=...
  sspassword=...

Developer credentials are not your normal ScreenScraper account.
