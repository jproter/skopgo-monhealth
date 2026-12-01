# SkopGO HealthMon

A NodeMCU (ESP8266) with a MAX7219 8×8 red LED matrix that shows whether the monitored devices are fine.

| Situation | Display |
|---|---|
| Every monitored device answers OK | Small smiley, steady |
| At least one answers `ALARM` (or another non-2xx status), none down | Small bell, flashing 2 s on / 0.5 s off |
| At least one doesn't answer within 4 s (or Wi-Fi is down) | Exclamation mark, flashing 2 s on / 0.5 s off |
| Nothing ticked as monitored | Blank, only the check LED |
| Setup portal running | Wi-Fi symbol, steady |
| Installing an update | Down arrow |

It checks every 15 s (configurable). The top-right LED lights while each check runs and for 0.3 s after it. None of the shapes use that LED.

### How a device is judged

Each monitored device is an HTTP(S) URL:

- **No answer** (timeout, connection refused, Wi-Fi down): down.
- **Body `ALARM`** (JOTA2's `/api/monitor` sends it with HTTP 503): alarm.
- **HTTP 2xx**: OK. JOTA2 answers `OK` with 200. Any web page that loads counts as OK too.
- **Any other HTTP status**: alarm. The device answered, but isn't healthy.

## Wiring

| MAX7219 module | NodeMCU |
|---|---|
| VCC | VIN (5 V from USB) |
| GND | G |
| DIN | D7 |
| CS | D6 |
| CLK | D5 |

Pins are set at the top of `HealthMon/display.cpp`.

## Setup portal

1. Power the NodeMCU. The top-right LED lights for 3 s.
2. **While it's lit, press the Flash button** (next to the USB socket). Holding Flash *before* power-up doesn't work: the ESP8266 then starts its own USB bootloader instead of this program.
3. The display shows a Wi-Fi symbol. Join the hotspot **`HealthMon-XXXXXX`** (password **`healthmon`** until you change it). The settings page opens by itself, or go to <http://192.168.4.1>.

A device with no saved Wi-Fi starts the portal on its own.

On the page:
- **Wi-Fi:** the router to join, picked from a scan or typed in.
- **Setup hotspot:** the name and password of the hotspot used for this setup.
- **Monitored devices:** up to 10, each with a name, a URL, and a tick for whether it's monitored. The first one defaults to JOTA2 `http://10.2.1.5:8000/api/monitor`.
- **Display:** brightness (0–15) and how often to check.
- **Updates:** automatic update on or off, the hour of the daily check, and the time zone.
- **Check devices now:** tests every saved device and shows each answer.
- **Update now:** installs the latest GitHub release if it's newer.
- **Upload a firmware file:** installs a `.bin` by hand.
- **Finish and restart:** goes back to monitoring. With no page opened for 10 minutes, it restarts on its own.

While the portal runs, the NodeMCU also joins the saved router, so *Check devices now* and *Update now* work from there.

Settings live in the board's flash (LittleFS) and survive updates.

## Serial console

The USB serial port (115200 baud) always takes commands: while monitoring, in the setup portal, and during start-up. Everything on the setup page can be done here too. Changes are saved straight away. Type `help` for the list.

```bash
arduino-cli monitor -p /dev/cu.usbserial-0001 -c baudrate=115200
```

| Command | What it does |
|---|---|
| `status` | Firmware, mode, Wi-Fi, time, overall result and each device's last result |
| `show` | All settings (passwords show only as set or none) |
| `set wifi <name>` / `set pass <password>` | Router to join and its password (`set pass` alone = open network); rejoins at once |
| `set ap <name>` / `set appass <password>` | Setup hotspot name and password (8+ characters) |
| `set bright <0-15>` / `set every <5-3600>` | Brightness, seconds between checks |
| `set auto on\|off` / `set hour <0-23>` / `set tz <n\|POSIX>` | Automatic update, its hour, time zone (`tz` lists them) |
| `dev` | List the devices |
| `dev <n> url <url>` / `dev <n> name <name>` / `dev <n> on\|off` / `dev <n> clear` | Edit device 1–10 |
| `scan` | Nearby Wi-Fi networks |
| `check` | Ask every saved device now |
| `update` | Install the latest release if it's newer |
| `setup` | Open the setup hotspot now |
| `restart` | Restart |
| `factory confirm` | Erase all settings and restart |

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

## Serial log

At 115200 baud it logs each check, for example `check: JOTA2 -> ALARM (HTTP 503 ALARM)`, and each update check.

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
