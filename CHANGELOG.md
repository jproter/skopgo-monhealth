# Release notes

Each release's section below becomes its notes on GitHub. The release workflow refuses to publish a tag without one.

## v3.5.0

**A start-up image instead of the "1" and the corner dot.**

- From power-up until the first round of checks is done, the display shows a start-up image. By default it's a square on the outermost LEDs, steady.
- The start-up image is set on the settings page with the others (**Display → Status images → Start-up**): draw it, make it blink, try it on the display, or bring the default back.
- The **1** after a RST press and the top-right dot during the first 3 s are gone. Pressing RST twice still opens the setup hotspot: press it again within 3 s, while the start-up image shows.
- The Display page's "What the display shows" list now includes the start-up image and the struck-through Wi-Fi symbol.

## v3.4.0

**Wi-Fi lost: the display says so instead of showing every device down.**

- When the board loses its Wi-Fi, the display blinks the Wi-Fi symbol struck through (0.6 s on, 0.4 s off).
- Checks pause, and every device keeps its last result. A round of checks under way is cut short, and the result of the check running when the Wi-Fi dropped is thrown away.
- When the Wi-Fi is back, every device is checked at once. A loss of 10 s or more is logged as an Error.
- The setup hotspot that opens after a minute without Wi-Fi keeps blinking the same symbol until the network can be joined again. A hotspot opened on purpose still shows the plain Wi-Fi symbol.
- The daily update check waits for the Wi-Fi too.

## v3.3.2

**Reinstall the version already installed.**

- On the Updates page, the installed version can now be picked and reinstalled from GitHub (**Reinstall vX**). It's a way to try the update path without a newer release.

## v3.3.1

**Updates resume a stalled download.**

- Installing v3.3.0 could stop near the end with "Stream Read Timeout": the connection went silent and the whole download was thrown away.
- Now, after 20 s with no data or a dropped connection, the board reconnects and asks only for the rest, keeping what it already has. It tries up to 5 times.
- The log notes how many times a download was resumed.

## v3.3.0

**The Status page's "Recent failures" becomes the Log.**

- One row per event of the past 7 days, newest first: device alarms and outages, restarts, updates, errors and info. At most 200 rows.
- Each start-up is logged with its cause: power on, RST or USB, a crash, the watchdog, or a planned restart and what asked for it.
- A new firmware is logged with the version it replaced and how it came: from GitHub, uploaded on the page, or flashed by USB.
- Failed update checks and installs, Wi-Fi drops of 10 s or more, and the setup hotspot opening are logged.

## v3.2.2

**Updates no longer run out of memory; planned restarts keep failures open.**

- Fixes "Unable to allocate memory for SSL structures and buffers" on update checks after hours of running. Updates now use small 4 KB TLS buffers and download the firmware from the new `firmware` branch through api.github.com. Older releases fall back to the release file.
- Restart from the page or the serial menu, settings that need a restart, and updates no longer close failures under way as "reset": after the restart they carry on.
- Error messages end with the free memory and its largest block. The System page shows the largest block.

## v3.2.1

**Updates: fixes "Wrong HTTP Code".**

- After some hours of running, an install could stop at GitHub's redirect: its very long headers didn't fit in memory. The redirect is now read a byte at a time.

## v3.2.0

**Uptime and failures on the Status page; clearer update errors.**

- Each device's uptime over 24 hours, 7 days and 30 days.
- Recent failures: when each started and ended, "still failing", or "reset" when the board restarted first. Kept in flash for 7 days.
- A failed update says which step failed and what GitHub answered, with the free memory.

## v3.1.1

**Updates install every time.**

- An update could download, restart and still come back on the old version: a note the board keeps for the RST button overwrote the boot loader's "copy the new firmware" command. The note moved elsewhere, and the timers that write it stay off while an update installs.
