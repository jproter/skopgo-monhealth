# SkopGO HealthMon

An ESP8266 board (Wemos D1 mini, or a NodeMCU) with a MAX7219 8×8 red LED matrix that shows whether the monitored devices are fine.

| Situation | Display |
|---|---|
| Every monitored device is OK | Small smiley, steady |
| At least one is in alarm, none down | Bell, steady, with rays around it blinking 2 s on / 0.5 s off |
| At least one is down | Exclamation mark, flashing 2 s on / 0.5 s off |
| Nothing ticked as monitored | Blank, only the check LED |
| Setup hotspot open | `192.168.4.1` rolls by once, then a Wi-Fi symbol, steady |
| Installing an update | Down arrow |
| Start-up window (3 s) | Top-right LED; a **1** next to it after a RST press |
| RST pressed once, then on Wi-Fi | The IP address rolls by once |
| Factory reset | Every LED blinks three times |

It checks every 15 s (configurable). The top-right LED lights while each check runs and for 0.3 s after it. None of the shapes use that LED.

### How a device is judged

Each monitored device is an HTTP(S) URL with a check type. No answer at all (timeout, connection refused, Wi-Fi down) is always down.

| Check type | OK | Alarm (bell) | Down (exclamation mark) |
|---|---|---|---|
| OK/ALARM text (JOTA2 `/api/monitor`) | 200 `OK` | `ALARM` or 503; 404 (not deployed); other answers | No answer |
| Web page | HTTP < 400 (a redirect counts) | Slower than its slow limit (ms; 0 = none) | HTTP ≥ 400, or no answer within 10 s |
| JSON status (`{"status":"ok"}`) | `status` is `ok` | `status` is `degraded`, or HTTP 404 | Any other `status`, no `status`, or no answer |

Times include the ESP8266's own HTTPS handshake, about 1 s, so a site looks slower from the board than from a computer.

Devices are set on each board (settings page or serial menu), not in the firmware. Only JOTA2 is there by default.

## Wiring

### Wemos D1 mini soldered onto the module (default)

No wires. On one side of the D1 mini, the last five pins are D2, D3, D4, G and 5V. Seen from the back of the module, its input pins are CLK, CS, DIN, GND and VCC, in the same order and at the same 2.54 mm pitch.

| MAX7219 module | D1 mini | GPIO |
|---|---|---|
| CLK | D2 | 4 |
| CS | D3 | 0 |
| DIN | D4 | 2 |
| GND | G | |
| VCC | 5V | |

![The D1 mini soldered straight onto the module](docs/solda-direta-d1-mini.png)

1. Leave the module's input pins as they are. Cut off the output (DOUT) header if you want it smaller; it isn't used.
2. Put the five pins through the D1 mini's D2 to 5V holes. The ESP-12 side faces up, and the D1 mini lies flat behind the display.
3. **Before soldering, check that VCC lands on 5V and GND on G.** If the order comes out reversed, the D1 mini is the wrong way up.
4. Solder the five joints and trim the pins.

The matrix's weight sits in front of the D1 mini, so the display tips forward on its own. Bend the pins so it leans back about 15°, or give it a foot.

D3 and D4 must be high when the board powers up. The D1 mini's pull-ups keep them so, as the MAX7219's inputs don't pull them down. D4 also drives the D1 mini's blue LED, so the firmware leaves DIN high between transfers to keep it off.

### Wired (NodeMCU, or a D1 mini on a breadboard)

| MAX7219 module | NodeMCU / D1 mini |
|---|---|
| VCC | VIN (NodeMCU) or 5V (D1 mini), 5 V from USB |
| GND | G |
| DIN | D7 |
| CS | D6 |
| CLK | D5 |

![The D1 mini wired to the module](docs/wiring-d1-mini.png)

In this wiring the NodeMCU's Flash button (D3) also works. On a D1 mini, a push button from D3 to G does the same.

### Choosing the wiring

The firmware drives either wiring; the board keeps the choice in its settings. A new board starts as **D1 mini soldered**. A board updated from 1.x keeps the **wired** pins it had. To change it: settings page **System → Wiring**, or serial menu 5 → 4. The board restarts. With the wrong choice the display stays dark, but the settings page and the serial menu still work.

## Buttons

### RST (every board)

The RST button restarts the board, so the board tells the presses apart when it starts again:

| Press | What happens |
|---|---|
| Once | The board restarts and, once it's on Wi-Fi, scrolls its IP address. Without Wi-Fi it opens the setup hotspot. |
| Twice | Press again while the display shows **1** (the 3 s start-up window): the setup hotspot opens. |
| Held 10 to 20 s, then let go | Factory reset: every setting is erased, the page's password included. The board restarts into the setup hotspot. |

While RST is held the chip is stopped, so it can't time the hold itself. The board notes the internet time every 0.2 s, and after the next start-up, once it knows the time again, the gap is the hold. So the hold only works when the board was online with the time known before the press, and gets back online after it (it waits up to 20 s for the time). Otherwise a long hold counts as one press. Without Wi-Fi, use the factory reset on the settings page or in the serial menu instead.

### Flash (wired NodeMCU only)

| Press | What happens |
|---|---|
| 0.5 to 2 s, at any time | The IP address rolls by once (`192.168.4.1` while the hotspot is open) |
| While the top-right LED is lit at power-up | The setup hotspot opens |

Holding Flash *before* power-up doesn't work: the ESP8266 then starts its own USB bootloader instead of this program. On a soldered D1 mini, D3 drives the display, so there's no Flash button.

## Without Wi-Fi

The setup hotspot opens by itself when:

- no network is saved;
- the board can't get an address on its network within 20 s of starting;
- it loses the network for a minute while monitoring.

While the hotspot is open, the board keeps trying its saved network. When it can join again and nobody has used the page for a minute, it restarts into monitoring. While someone is joined to the hotspot and the network still can't be reached, it pauses that search: searching makes the hotspot change channel and drop whoever is on it.

## Settings page

On the network, the board serves its settings page at its own address, for example `http://192.168.1.50` (press RST once to see it). While the setup hotspot is open, join **`HealthMon-XXXXXX`** (password **`healthmon`** until you change it). The page opens by itself, or go to <http://192.168.4.1>.

### Password

The page always asks for a password, on the network and on the hotspot.

- **First access:** a new board has no password. Leave the field empty and sign in. The page then asks you to choose one, at least 6 characters, before showing anything else.
- **Boards updated from 1.x** keep the login they had: their password is the setup hotspot's password (`healthmon` unless it was changed).
- **Change it** on the page under **Access**. Other browsers signed in to the board are signed out.
- **Forgot it?** Serial menu 12 removes it, and the next sign-in sets a new one. A factory reset erases it too.

The sign-in screen also explains the RST button. After 5 wrong passwords in a row, sign-in pauses for 30 s. Each sign-in lasts until you sign out, or 8 hours without using the page.

### Menu

| Page | What's in it |
|---|---|
| Status | Overall result, when it last checked, Wi-Fi, address, signal and time, each device's last answer. **Check now** and **Show IP on display**. |
| Devices | Up to 10, each with a name, URL, check type, slow limit (web pages) and an on/off switch. Add and remove. |
| Network | The Wi-Fi to join, picked from a scan or typed in, and the setup hotspot's name and password. |
| Display | Brightness (0–15), image rotation (0°, 90°, 180° or −90°), seconds between checks. |
| Updates | Automatic daily update, its hour and time zone, **Update now**, and installing a `.bin` file. |
| Access | Changing the password, signing out. |
| System | Board details, the wiring, the RST guide, **Restart** and **Factory reset** (type `ERASE` to confirm). |

While the hotspot is open, a banner says that monitoring is paused, with **Finish and restart**. With no page use for 10 minutes, the board restarts on its own.

Settings live in the board's flash (LittleFS) and survive updates.

## Serial console

The USB serial port (115200 baud) always runs a numbered menu: while monitoring, in the setup hotspot and during start-up. Everything on the settings page is in it, and changes are saved straight away. Type a number and press Enter. Enter on its own redraws the menu, and 0 goes back.

```bash
arduino-cli monitor -p /dev/cu.usbserial-0001 -c baudrate=115200
```

```
----------------------------------------------
 SkopGO HealthMon 2.0.0 - monitoring - OK
 Wi-Fi: connected to MyNetwork (192.168.1.50)
----------------------------------------------
  1  Status
  2  Wi-Fi (router)
  3  Setup hotspot
  4  Monitored devices
  5  Display
  6  Updates
  7  Check devices now
  8  Live check log: off
  9  Open the setup hotspot now
 10  Restart
 11  Factory reset
 12  Settings page password: set (remove it)
Choose:
```

| Menu | What's in it |
|---|---|
| 1 Status | Firmware, mode, wiring, whether the page has a password, Wi-Fi and signal, time, overall result, last update check, each device's last result |
| 2 Wi-Fi (router) | Pick a network from a scan or type its name, then its password; change the password |
| 3 Setup hotspot | Its name and password |
| 4 Monitored devices | List with on/off, last result and check type; `a` adds one (URL, name, check type, slow limit); a number opens it to rename, change the URL or check type or slow limit, switch monitoring, check it, or remove it |
| 5 Display | Brightness (0–15), seconds between checks, image rotation, wiring |
| 6 Updates | Automatic daily update on/off, its hour, the time zone, update now |
| 7 Check devices now | Asks every saved device and prints each answer |
| 8 Live check log | Prints each device's answer at every check (off by default, so the menu stays readable) |
| 9 Open the setup hotspot now | Same as pressing RST twice |
| 10 Restart | |
| 11 Factory reset | Erases every setting after you type `YES` |
| 12 Settings page password | Removes it after you type `YES`; the next sign-in sets a new one |

Passwords show as `*` while you type them.

## Updates

Devices update from the releases of this repository (`jproter/skopgo-monhealth`). Once a day, at the chosen hour (default 03:00, New York time), each device:

1. reads the latest release tag;
2. downloads its `HealthMon.bin` if the tag is newer than its own version;
3. flashes it and restarts.

The same `HealthMon.bin` runs on the D1 mini and the NodeMCU: both have 4 MB of flash and the same pins. Each board's wiring comes from its settings.

To publish a new version:

1. Raise `FW_VERSION` in `HealthMon/version.h`, for example to `2.0.1`, and commit.
2. Tag and push it:

```bash
git tag v2.0.1 && git push origin main v2.0.1
```

The *Firmware* workflow builds the firmware and creates the release with `HealthMon.bin`. It refuses a tag that doesn't match `FW_VERSION`.

The download doesn't check GitHub's certificate (the ESP8266 has no clock-checked certificate store). Anyone able to intercept the device's traffic could feed it other firmware. Signed updates would close that.

## Building and flashing by USB

ESP8266 core 3.1.2; no other libraries are needed. In the Arduino IDE, open `HealthMon/HealthMon.ino`, pick the board and upload: **LOLIN(WEMOS) D1 R2 & mini** for the D1 mini, **NodeMCU 1.0 (ESP-12E Module)** for the NodeMCU. From the command line:

```bash
arduino-cli compile --fqbn esp8266:esp8266:d1_mini HealthMon
```

```bash
arduino-cli upload --fqbn esp8266:esp8266:d1_mini -p /dev/cu.usbserial-XXXX HealthMon
```

For a NodeMCU, use `esp8266:esp8266:nodemcuv2`.

## Orientation

At power-up only the top-right LED lights. If a different corner lights, or the shapes come out sideways or mirrored, change `TRANSPOSE`, `FLIP_X` and `FLIP_Y` at the top of `HealthMon/display.cpp`.

If the matrix is mounted turned, set **Image rotation** (settings page **Display**, or serial menu 5 → 3) instead of rebuilding: 0°, 90° clockwise, 180° or −90° (counter-clockwise), measured from the image as built. Everything turns with it, including the check LED, the corner shown at power-up and the IP scroll, and the change shows at once.

## Serial log

Switch on menu 8, *Live check log*, to see each check, for example `[check] JOTA2 -> ALARM (HTTP 503 ALARM)`.

## Files

| File | What it does |
|---|---|
| `HealthMon/HealthMon.ino` | Start-up, the start-up window, joining Wi-Fi, the check loop, what the display shows |
| `HealthMon/button.cpp` | RST presses and holds, the Flash button, showing the IP address |
| `HealthMon/display.cpp` | MAX7219 driver, pins for each wiring, orientation, the shapes |
| `HealthMon/monitor.cpp` | Asking one device and judging its answer |
| `HealthMon/portal.cpp` | The setup hotspot, the web server, sign-in and the page's JSON API |
| `HealthMon/webpage.h` | The settings page itself (HTML, styles and script) |
| `HealthMon/settings.cpp` | Saving and loading settings, the page's password, factory reset |
| `HealthMon/console.cpp` | The serial console |
| `HealthMon/updater.cpp` | Daily and manual updates from GitHub releases |
| `HealthMon/version.h` | The firmware version |
| `docs/` | Wiring pictures |
