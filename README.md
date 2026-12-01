# SkopGO HealthMon

A NodeMCU (ESP8266) with a MAX7219 8×8 red LED matrix that shows whether the monitored devices are fine.

| Situation | Display |
|---|---|
| Every monitored device is OK | Small smiley, steady |
| At least one is in alarm, none down | Bell, steady, with rays around it blinking 2 s on / 0.5 s off |
| At least one is down | Exclamation mark, flashing 2 s on / 0.5 s off |
| Nothing ticked as monitored | Blank, only the check LED |
| Setup portal running | Wi-Fi symbol, steady |
| Installing an update | Down arrow |
| Flash pressed for 0.5–2 s | The IP address rolls by once |

It checks every 15 s (configurable). The top-right LED lights while each check runs and for 0.3 s after it. None of the shapes use that LED.

### How a device is judged

Each monitored device is an HTTP(S) URL with a check type. No answer at all (timeout, connection refused, Wi-Fi down) is always down.

| Check type | OK | Alarm (bell) | Down (exclamation mark) |
|---|---|---|---|
| OK/ALARM text (JOTA2 `/api/monitor`) | 200 `OK` | `ALARM` or 503; 404 (not deployed); other answers | No answer |
| Web page | HTTP < 400 (a redirect counts) | Slower than its slow limit (ms; 0 = none) | HTTP ≥ 400, or no answer within 10 s |
| JSON status (`{"status":"ok"}`) | `status` is `ok` | `status` is `degraded`, or HTTP 404 | Any other `status`, no `status`, or no answer |

Times include the ESP8266's own HTTPS handshake, about 1 s, so a site looks slower from the board than from a computer.

Devices are set on each board (setup page or serial menu), not in the firmware. Only JOTA2 is there by default.

## Wiring

| MAX7219 module | NodeMCU |
|---|---|
| VCC | VIN (5 V from USB) |
| GND | G |
| DIN | D7 |
| CS | D6 |
| CLK | D5 |

Pins are set at the top of `HealthMon/display.cpp`.

## Settings page on the network

Once it's on Wi-Fi, the board serves the same settings page at its own address, for example `http://192.168.1.50`. At the top, a status section shows the overall result and each device's last answer. It asks for a login: user **`admin`** and the setup hotspot's password (`healthmon` until you change it). The firmware upload page asks for the same login.

To find the address, press the Flash button briefly (0.5 to 2 s) at any time after start-up. The IP address rolls across the display from right to left, once. The serial menu's header shows it too. While the setup hotspot is open, the same press shows `192.168.4.1`.

## Setup portal

1. Power the NodeMCU. The top-right LED lights for 3 s.
2. **While it's lit, press the Flash button** (next to the USB socket). Holding Flash *before* power-up doesn't work: the ESP8266 then starts its own USB bootloader instead of this program.
3. The display shows a Wi-Fi symbol. Join the hotspot **`HealthMon-XXXXXX`** (password **`healthmon`** until you change it). The settings page opens by itself, or go to <http://192.168.4.1>.

A device with no saved Wi-Fi starts the portal on its own.

On the page:
- **Wi-Fi:** the router to join, picked from a scan or typed in.
- **Setup hotspot:** the name and password of the hotspot used for this setup.
- **Monitored devices:** up to 10, each with a name, a URL, and a tick for whether it's monitored. The first one defaults to JOTA2 `http://10.2.1.5:8000/api/monitor`.
- **Display:** brightness (0–15), image rotation (0°, 90°, 180° or −90°) and how often to check.
- **Updates:** automatic update on or off, the hour of the daily check, and the time zone.
- **Check devices now:** tests every saved device and shows each answer.
- **Update now:** installs the latest GitHub release if it's newer.
- **Upload a firmware file:** installs a `.bin` by hand.
- **Finish and restart:** goes back to monitoring. With no page opened for 10 minutes, it restarts on its own.

While the portal runs, the NodeMCU also joins the saved router, so *Check devices now* and *Update now* work from there.

Settings live in the board's flash (LittleFS) and survive updates.

## Serial console

The USB serial port (115200 baud) always runs a numbered menu: while monitoring, in the setup hotspot and during start-up. Everything on the setup page is in it, and changes are saved straight away. Type a number and press Enter. Enter on its own redraws the menu, and 0 goes back.

```bash
arduino-cli monitor -p /dev/cu.usbserial-0001 -c baudrate=115200
```

```
----------------------------------------------
 SkopGO HealthMon 1.3.0 - monitoring - OK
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
Choose:
```

| Menu | What's in it |
|---|---|
| 1 Status | Firmware, mode, Wi-Fi and signal, time, overall result, last update check, each device's last result |
| 2 Wi-Fi (router) | Pick a network from a scan or type its name, then its password; change the password |
| 3 Setup hotspot | Its name and password |
| 4 Monitored devices | List with on/off, last result and check type; `a` adds one (URL, name, check type, slow limit); a number opens it to rename, change the URL or check type or slow limit, switch monitoring, check it, or remove it |
| 5 Display | Brightness (0–15), seconds between checks, image rotation |
| 6 Updates | Automatic daily update on/off, its hour, the time zone, update now |
| 7 Check devices now | Asks every saved device and prints each answer |
| 8 Live check log | Prints each device's answer at every check (off by default, so the menu stays readable) |
| 9 Open the setup hotspot now | Same as pressing Flash at power-up |
| 10 Restart | |
| 11 Factory reset | Erases every setting after you type `YES` |

Passwords show as `*` while you type them.

## Updates

Devices update from the releases of this repository (`jproter/skopgo-monhealth`). Once a day, at the chosen hour (default 03:00, New York time), each device:

1. reads the latest release tag;
2. downloads its `HealthMon.bin` if the tag is newer than its own version;
3. flashes it and restarts.

To publish a new version:

1. Raise `FW_VERSION` in `HealthMon/version.h`, for example to `1.0.1`, and commit.
2. Tag and push it:

```bash
git tag v1.0.1 && git push origin main v1.0.1
```

The *Firmware* workflow builds the firmware and creates the release with `HealthMon.bin`. It refuses a tag that doesn't match `FW_VERSION`.

The download doesn't check GitHub's certificate (the ESP8266 has no clock-checked certificate store). Anyone able to intercept the device's traffic could feed it other firmware. Signed updates would close that.

## Building and flashing by USB

Board: **NodeMCU 1.0 (ESP-12E Module)** with the ESP8266 core 3.1.2. No other libraries are needed. In the Arduino IDE, open `HealthMon/HealthMon.ino` and upload. From the command line:

```bash
arduino-cli compile --fqbn esp8266:esp8266:nodemcuv2 HealthMon
```

```bash
arduino-cli upload --fqbn esp8266:esp8266:nodemcuv2 -p /dev/cu.usbserial-XXXX HealthMon
```

## Orientation

At power-up only the top-right LED lights. If a different corner lights, or the shapes come out sideways or mirrored, change `TRANSPOSE`, `FLIP_X` and `FLIP_Y` at the top of `HealthMon/display.cpp`.

If the matrix is mounted turned, set **Image rotation** (settings page or serial menu 5 → 3) instead of rebuilding: 0°, 90° clockwise, 180° or −90° (counter-clockwise), measured from the image as built. Everything turns with it, including the check LED, the corner shown at power-up and the IP scroll, and the change shows at once.

## Serial log

Switch on menu 8, *Live check log*, to see each check, for example `[check] JOTA2 -> ALARM (HTTP 503 ALARM)`.

## Files

| File | What it does |
|---|---|
| `HealthMon/HealthMon.ino` | Start-up, the Flash button window, the check loop, what the display shows |
| `HealthMon/display.cpp` | MAX7219 driver, pins, orientation, the shapes |
| `HealthMon/monitor.cpp` | Asking one device and judging its answer |
| `HealthMon/portal.cpp` | The setup hotspot and settings page |
| `HealthMon/settings.cpp` | Saving and loading settings |
| `HealthMon/console.cpp` | The serial console |
| `HealthMon/updater.cpp` | Daily and manual updates from GitHub releases |
| `HealthMon/version.h` | The firmware version |
