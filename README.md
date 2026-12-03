# SkopGO HealthMon

An ESP8266 board (Wemos D1 mini, or a NodeMCU) with a MAX7219 8×8 red LED matrix that shows whether the monitored devices are fine.

| Situation | Display |
|---|---|
| Every monitored device is OK | Small smiley, steady |
| At least one is in alarm, none down | Bell, steady, with rays around it blinking 2 s on / 0.5 s off |
| At least one is down | Exclamation mark, flashing 2 s on / 0.5 s off |
| Nothing ticked as monitored | Blank, only the check LED |
| The board lost its Wi-Fi | The Wi-Fi symbol struck through, blinking 0.6 s on / 0.4 s off. The checks pause and every device keeps its last result (see *Without Wi-Fi*) |
| Setup hotspot open | `192.168.4.1` rolls by once, then a Wi-Fi symbol, steady. Opened because the saved network can't be reached: the struck-through symbol, blinking, until it can be joined again |
| Installing an update | Down arrow |
| Starting, until the first round of checks is done | The start-up image: by default a square on the outermost LEDs, steady |
| RST pressed once, then on Wi-Fi | The IP address rolls by once |
| Tapped once / twice / three times | The error list rolls by / the IP address rolls by / the current errors are silenced (see *Tapping the box*) |
| Errors silenced | The shape as if those devices were fine, and the bottom-right LED lit |
| Factory reset | Every LED blinks three times |

It checks every 15 s (configurable). The top-right LED lights while each check runs and for 0.3 s after it (it can also blink, or stay off). Of the default shapes, only the start-up square uses that LED.

### Status images

The smiley, the bell, the exclamation mark and the start-up square above are only the defaults. On the settings page, **Display → Status images**:

- **Blink types:** three speeds, each with its own ON and OFF time (0.1 to 10 s). Defaults: type 1 = 2.0 s / 0.5 s, type 2 = 0.5 s / 0.5 s, type 3 = 0.2 s / 0.8 s.
- **All good, Alarm, Error, Start-up:** an 8×8 matrix like the display, where clicking an LED switches it (or drag across several). Tick **Blink** and pick a blink type, and a second matrix appears: the display then alternates between the ON and OFF images. **Try on display** shows the image on the box for 8 s before you save; **Default** brings the original back.
- The images are edited as built (0°), whatever the image rotation: the rotation only turns them on the display. Two LEDs (dashed) also light by themselves: the top-right one during checks, the bottom-right one while errors are silenced.
- **Top-right LED while checking** (in the first card, next to *Check every*): off, lit, or blinking with one of the three types.

The display's own timer does the blinking, so it keeps its beat while the board waits on a slow device. The serial menu (5 → 7, 8, 9) sets the blink types and the check LED, and puts the images back to the defaults.

### How a device is judged

Each monitored device is an HTTP(S) URL with a check type. No answer at all (timeout, connection refused) is always down. When the board itself has no Wi-Fi it doesn't check at all (see *Without Wi-Fi*), so a dropped Wi-Fi never shows every device down.

| Check type | OK | Alarm (bell) | Down (exclamation mark) |
|---|---|---|---|
| OK/ALARM text (JOTA2 `/api/monitor`) | 200 `OK` | `ALARM` or 503; 404 (not deployed); other answers | No answer |
| Web page | HTTP < 400 (a redirect counts) | Slower than its slow limit (ms; 0 = none) | HTTP ≥ 400, or no answer within 10 s |
| JSON status (`{"status":"ok"}`) | `status` is `ok` | `status` is `degraded`, or HTTP 404 | Any other `status`, no `status`, or no answer |

Times include the ESP8266's own HTTPS handshake, 1 to 2 s, so a site looks slower from the board than from a computer: skopgo.com answers a computer in about 0.3 s and the board in 1.5 to 2.3 s, now and then over 3 s.

**One failed check is not an error.** A device that comes back worse than at its last check (OK → alarm, OK → offline, alarm → offline) is checked again, 3 s apart, up to *Retries before an error* times more (Display page, or serial menu 5 → 10; 0 to 5, default 2). Its new state shows only if every try agrees; the first try that comes back as before ends it, and the result says so, e.g. `HTTP 200, 1800 ms (try 2 of 3)`. A device that stays in the same state, or gets better, is not asked again, so one that is really down doesn't slow every round.

Devices are set on each board (settings page or serial menu). A new board, or one after a factory reset, starts with these:

| Name | URL | Check type |
|---|---|---|
| JOTA2 | `http://10.2.1.5:8000/api/monitor` | OK/ALARM text |
| SkopKD | `http://10.2.1.2:8088/health?format=json` | JSON status |
| LMM | `https://lmm.skopgo.com/api/health` | JSON status |
| RingCentral gw | `https://backupvai.duckdns.org:5136/health` | Web page |
| launchdoral.com | `https://launchdoral.com` | Web page, slow above 3000 ms |
| skopgo.com | `https://skopgo.com` | Web page, slow above 3000 ms |
| n8n | `http://10.0.2.153:5678/healthz` | JSON status |

They're in `settingsDefaults()` in `HealthMon/settings.cpp`.

### Uptime and the log

The Status page shows, for each device, how much of the time it answered (OK or alarm) over the last 24 hours, 7 days and 30 days, and a **Log** of the past 7 days, newest first. Each row has a time, a type and what happened:

| Type | When |
|---|---|
| **Alarm**, **Offline** | A device failed. The row says when it was OK again and how long it lasted, *still failing*, or that *the board restarted before it ended* (see below). |
| **Restart** | The board started: powered on, the RST button (or the USB port), or a planned restart, with what asked for it (the page's **Restart**, the serial menu, a setting, an update, the setup hotspot going back to monitoring). |
| **Update** | It started on a new firmware: installed from GitHub, uploaded on the page, or flashed by USB, with both versions. |
| **Error** | A crash or the watchdog restarted it, an update check or install failed (with the free memory), Wi-Fi was lost for 10 s or more, or it opened the setup hotspot because it had no Wi-Fi. |
| **Info** | The setup hotspot was opened on purpose. |

About device failures:

- **A failure** starts when a device that was OK is confirmed in alarm or offline (after the retries above; it's dated from the first failed try), and ends when it's OK again. Alarm and offline in between are one failure, shown as the worse of the two.
- When the board restarts unexpectedly (RST, a power cut, a crash, the setup hotspot) while a device is still failing, the failure is closed as *the board restarted before it ended*: it can't know what happened while it was off.
- A **planned restart** doesn't do that: **Restart** on the page or in the serial menu, a setting that needs a restart (Wi-Fi, wiring), and installing an update. Before restarting, the board notes the failures under way in its RTC memory (kept through a restart, cleared by a power cut), and after it they carry on as *still failing* until a check finds the device OK again. If the board crashes or loses power instead, the note is ignored and those failures become *Reset* as usual.
- Kept: the past 7 days (at most 200 rows).
- **Uptime** is measured from the board's own checks: the time between two checks counts as up when the earlier one found the device answering. While the board is off, or in the setup hotspot for long, nothing counts. The hour under way is saved every 10 minutes and before a planned restart, so a power cut loses at most 10 minutes of it. Changing a device's URL starts its uptime again.

Both are kept in the flash (`/events.txt`, `/uptime.bin`, up to about 25 KB) and need the internet time. Rows from before the board knows it (the start-up row, for one) wait in memory and are dated once it does; a failure that starts and ends before then isn't logged. A factory reset clears them.

## Wiring

### Wemos D1 mini soldered onto the module (default)

No wires. On one side of the D1 mini, the last five pins are D2, D3, D4, G and 5V. Seen from the back of the module, its input pins are CLK, CS, DIN, GND and VCC, in the same order and at the same 2.54 mm pitch.

| MAX7219 module | D1 mini | GPIO |
|---|---|---|
| CLK | D2 | 4 |
| CS | D3 | 0 |
| DIN | D4 | 2 |
| GND | G | |
| VCC | 5V, through a diode (see *Power*) | |

![The D1 mini soldered straight onto the module](docs/solda-direta-d1-mini.png)

1. Leave the module's input pins as they are. Cut off the output (DOUT) header if you want it smaller; it isn't used.
2. Put the five pins through the D1 mini's D2 to 5V holes. The ESP-12 side faces up, and the D1 mini lies flat behind the display.
3. **Before soldering, check that VCC lands on 5V and GND on G.** If the order comes out reversed, the D1 mini is the wrong way up.
4. Solder the five joints and trim the pins. For VCC, bend the module's pin away from the 5V hole and put the diode in its place (see *Power*).

The matrix's weight sits in front of the D1 mini, so the display tips forward on its own. Bend the pins so it leans back about 15°, or give it a foot.

D3 and D4 must be high when the board powers up. The D1 mini's pull-ups keep them so, as the MAX7219's inputs don't pull them down. D4 also drives the D1 mini's blue LED, so the firmware leaves DIN high between transfers to keep it off.

### Power

The MAX7219 reads an input as high only above 0.7 × its supply. At 5 V that's 3.5 V, but the ESP8266 sends 3.3 V: the module then misreads bits and flickers with every LED nearly on, or stays dark. Two ways out:

- **A diode in series with VCC (recommended):** a 1N4001 to 1N4007 from the board's 5V to the module's VCC, its band towards the module. It drops about 0.7 V, so the module runs on about 4.3 V (inside its 4.0–5.5 V range) and 3.3 V counts as high. The NodeMCU's VIN already has a diode like it, which is why that board worked on VIN.
- **VCC on 3V3:** it works and is steady, a bit dimmer, but it's below the MAX7219's 4 V minimum, and every LED at full brightness (the display test's first step) draws more than the D1 mini's 3.3 V regulator likes alongside Wi-Fi.

Without either, straight on 5V, the firmware works around it. CS (LOAD) rests at 0 V and only rises for a moment at the end of each command: resting at a marginal 3.3 V, noise gave it false rising edges, and on each one the module acted on random bits. And every 100 ms it sends the module its whole set-up and all 8 rows again, from a timer that keeps going during slow checks, so a command that was still misread doesn't stay. It's out of the MAX7219's specification, so a diode is still the sure way.

Not a Schottky diode (1N5817, 1N5819): it drops only about 0.3 V, which leaves the signals at the edge again. Nor a 1N4148: with every LED lit the module draws up to about 300 mA, more than it is made for.

### Wired (NodeMCU, or a D1 mini on a breadboard)

| MAX7219 module | NodeMCU / D1 mini |
|---|---|
| VCC | VIN (NodeMCU, already behind a diode) or 5V through a diode (D1 mini; see *Power*) |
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
| Twice | Press again within 3 s (the start-up window, while the start-up image shows): the setup hotspot opens. |
| Held 10 to 20 s, then let go | Once it's back online, the display flashes an **X** for 8 s. Press RST once more then: factory reset, every setting erased (the page's password included), and the board restarts into the setup hotspot. Without that press nothing is erased. |

While RST is held the chip is stopped, so it can't time the hold itself. The board notes the internet time every 0.2 s, and after the next start-up, once it knows the time again, the gap is the hold. So the hold only works when the board was online with the time known before the press, and gets back online after it (it waits up to 20 s for the time). Otherwise a long hold counts as one press. Without Wi-Fi, use the factory reset on the settings page or in the serial menu instead.

Flashing over USB also stops the board for 10 to 20 s and ends with a reset on the RST line. So a start right after a firmware change is never taken for a hold, and even a real hold needs the confirming press, which a flash never makes.

### Flash (wired NodeMCU only)

| Press | What happens |
|---|---|
| 0.5 to 2 s, at any time | The IP address rolls by once (`192.168.4.1` while the hotspot is open) |
| In the first 3 s after power-up | The setup hotspot opens |

Holding Flash *before* power-up doesn't work: the ESP8266 then starts its own USB bootloader instead of this program. On a soldered D1 mini, D3 drives the display, so there's no Flash button.

## Tapping the box

With a vibration sensor fitted, tapping the case with a finger (about 3 or 4 taps a second) does this once you stop:

| Taps | What happens |
|---|---|
| 1 | The devices in alarm or down roll by: `2 errs`, `1- RingCentral gw`, `2- n8n`, `end`. A silenced one says `(silenced)`. With none: `0 errs`, `end`. |
| 2 | The IP address rolls by (`192.168.4.1` while the hotspot is open). |
| 3 | The devices failing now are silenced for 60 minutes (configurable). The display shows them as fine, with the bottom-right LED lit, and `2 silenced till 15:30` rolls by. With nothing failing it shows `0 errs`, `end`. |
| 4 or more | A `?` rolls by: not a command. |

Taps during a rolling text start the new one. Names are shown without accents (`Câmera` → `Camera`).

### Silence rules

A silence covers only the devices failing when you tapped. Any other device failing shows at once. These are on the settings page (**Display → Tap sensor and silence**) and in serial menu 14:

| Setting | Default | |
|---|---|---|
| Silence for | 60 min | 1 to 1440 minutes. When it's over, everything still failing shows again. |
| Show again when it gets worse | on | A silenced device in alarm that goes down shows at once. |
| Show again after it recovers | on | A silenced device that comes back fine leaves the silence, so if it fails again it shows at once. |
| Keep the silence after a restart | on | Kept in the flash with its end in internet time. Without the time after the restart, it ends after 10 minutes. |

Tapping 3 times again starts a new silence for what is failing then. The settings page's **Status** also has **Silence errors** / **End silence** and **Show errors on display**. Saving the device list ends the silence.

### The sensor

A vibration switch module: a black spring sensor (SW-18010P) and an LM393 comparator on a small board with four pins, **VCC, AO, DO, GND**. It runs on 3.3 V. The firmware only reads DO. AO isn't used: the spring is a switch, so AO only flips between two levels, and reading it often enough to catch a knock would upset the Wi-Fi. A microphone module (sound sensor) is not suitable: it hears voices and doors.

**Soldered D1 mini:** one short wire. The D1 mini's other row ends **D5, D6, D7, D8, 3V3**. Put the module's GND, DO and AO pins through **D5, D6 and D7**, and solder them. Its VCC leg must **not** go into D8: cut it off (or bend it away), and solder a short wire from it to the **3V3** hole next to D8. D8 stays empty. The firmware switches the module on by driving D5 to 0 V, a few mA. Glue the module down if it can move: the spring must feel the case, not rattle on its own.

| Module | D1 mini |
|---|---|
| VCC | 3V3, by a short wire (not D8) |
| AO | D7 (not used) |
| DO | D6 |
| GND | D5 |

Why not VCC in D8: D8 must be low when the chip starts, or it doesn't run the firmware. While the chip is in reset it pulls D5, D6 and D7 up a little, and through the module that raises a VCC leg sitting in D8. Every RST press or USB reset then hung the board: the serial port shows `boot mode:(7,6)` and `waiting for host` at 74880 baud, and only unplugging it helped.

**Wired (NodeMCU):** VCC to 3V3, GND to G, DO to D1 (D5 to D7 drive the display there).

Settings page **Display → Tap sensor fitted** (on by default) or serial menu 14 → 1 switches it off. Without a module the input rests high, so nothing happens.

### How hard a tap must be

A knock makes the spring ring, and DO switches many times; the harder the knock, the more it switches. The firmware counts those changes for each knock (it ends after 50 ms of stillness): that number is the knock's **strength**. A knock counts as a tap when its strength reaches the **minimum strength** (1 = every knock counts, the default) and it starts at least 150 ms after the last tap.

1. Turn the module's trimmer once, as sensitive as it goes without its DO LED flickering while nothing moves.
2. Open the settings page, **Display → Tap sensor and silence**, and press **Calibrate…**. Step 1: tap the box 3 times the way you'll use it. Step 2: do what shouldn't count (knock the table, put a cup down next to it), then **Done**. It suggests a minimum strength between the two and saves it with **Use N and save**. While it calibrates, taps do nothing on the display.
3. Or set it by hand with the **How hard a tap must be** slider (Light ↔ Hard, or type the number). **Knocks, live** shows each knock as it happens: its strength, how long it rang, and whether it counted (green); a blue line marks the minimum strength and moves with the slider. Then **Save**.

If calibrating says bumps were as strong as taps, turn the trimmer a little towards less sensitive and calibrate again.

In the serial menu: 14 → 9 switches on the live knock log, `[tap] burst: 14 changes, 38 ms -> tap`, and 14 → 8 sets the minimum strength. A finished run of taps is always printed, `[tap] 2 taps`.

## Without Wi-Fi

When the board loses its Wi-Fi while monitoring, the display shows the Wi-Fi symbol struck through, blinking. It stops checking: without Wi-Fi every device would look down, and that says nothing about them. Each device keeps its last result, and its failures and uptime carry on from there. A round of checks under way when the Wi-Fi drops is cut short, and the result of the check running at that moment is dropped. When the Wi-Fi is back the board checks every device at once, and a loss of 10 s or more goes in the log as an **Error**. The daily update check waits too.

The setup hotspot opens by itself when:

- no network is saved;
- the board can't get an address on its network within 20 s of starting;
- it loses the network for a minute while monitoring.

Opened for either of the last two, the display keeps blinking the struck-through Wi-Fi symbol (after `192.168.4.1` rolls by) until the network can be joined again.

While the hotspot is open, the board keeps trying its saved network. When it can join again and nobody has used the page for a minute, it restarts into monitoring. While someone is joined to the hotspot and the network still can't be reached, it pauses that search: searching makes the hotspot change channel and drop whoever is on it.

## Settings page

On the network, the board serves its settings page at its own address, for example `http://192.168.1.50` (press RST once to see it). While the setup hotspot is open, join **`HealthMon-XXXXXX`** (password **`healthmon`** until you change it). The page opens by itself, or go to <http://192.168.4.1>.

### Password

The page always asks for a password, on the network and on the hotspot.

- **First access:** a new board has no password. Leave the field empty and sign in. The page then asks you to choose one, at least 6 characters, before showing anything else.
- **Boards updated from 1.x** keep the login they had: their password is the setup hotspot's password (`healthmon` unless it was changed).
- **Change it** on the page under **Access**. Other browsers signed in to the board are signed out.
- **Forgot it?** Serial menu 12 removes it, and the next sign-in sets a new one. A factory reset erases it too.

The sign-in screen also explains the RST button and, with a tap sensor fitted, what the taps do. After 5 wrong passwords in a row, sign-in pauses for 30 s. Each sign-in lasts until you sign out, or 8 hours without using the page. A sign-in survives the board restarting (an update, RST, a crash): it's kept in the chip's RTC memory, which only a power cut clears. **System** shows how long the board has been running, why it last restarted, and the most of BearSSL's stack an HTTPS connection has used.

### HTTPS and memory

An HTTPS check needs about 30 KB of the ESP8266's memory at once, and BearSSL (the TLS library) runs on a stack of its own. The ESP8266 core makes that stack 6200 bytes; a handshake with these servers (ECDHE-ECDSA, P-256) reaches about 5940, so one interrupt at the wrong moment overflowed it ("Stack smashing detected", a crash, a restart). The firmware therefore:

- swaps BearSSL's stack for a 7680-byte one at start-up, taken once and kept;
- pauses the display timer and the tap sensor, and lets the serial port finish, while a connection is set up;
- starts each HTTPS connection with a 4 KB receive buffer instead of 16 KB (health answers come in small TLS records). A server that sends a bigger record is asked again with the full buffer, and that device keeps it until the next restart (the live check log says so);
- ends each check with a reset rather than a close, and clears connections left in TIME_WAIT, so they don't scatter small blocks through the memory;
- keeps its fixed texts in flash rather than in memory.

Wi-Fi runs in 802.11g, not n: the ESP8266's Wi-Fi driver crashed now and then (Exception 29 in `ieee80211_setup_ratetable`) while reading a router's beacons and setting up 802.11n rates.

Serial menu 1 prints the stack peak and the free memory; with the live check log on (menu 8), every check line ends with them.

### Menu

| Page | What's in it |
|---|---|
| Status | Overall result, when it last checked, Wi-Fi, address, signal and time, each device's last answer, the silence. **Check now**, **Show IP on display**, **Show errors on display**, **Silence errors** / **End silence**. Then each device's uptime and the log (below). |
| Devices | Up to 10, each with a name, URL, check type, slow limit (web pages) and an on/off switch. Add and remove. |
| Network | The Wi-Fi to join, picked from a scan or typed in, and the setup hotspot's name and password. |
| Display | Brightness (0–15), image rotation (0°, 90°, 180° or −90°), seconds between checks, the top-right LED while checking, the blink types and the status images, the display test, and the tap sensor and silence rules. |
| Updates | Automatic daily update, its hour and time zone, **Update now**, **Check now** (every release: install a newer one, reinstall the installed one, or go back to an older one), and installing a `.bin` file. |
| Access | Changing the password, signing out. |
| System | Board details, the wiring, the RST guide, **Restart** and **Factory reset** (type `ERASE` to confirm). |

While the hotspot is open, a banner says that monitoring is paused, with **Finish and restart**. With no page use for 10 minutes, the board restarts on its own.

Settings live in the board's flash (LittleFS) and survive updates.

## Serial console

The USB serial port (115200 baud) always runs a numbered menu: while monitoring, in the setup hotspot and during start-up. Everything on the settings page is in it, and changes are saved straight away. Type a number and press Enter. Enter on its own redraws the menu, and 0 goes back.

```bash
arduino-cli monitor -p /dev/cu.usbserial-0001 -c baudrate=115200 -c dtr=off -c rts=off
```

Keep `dtr=off` and `rts=off`: the board's reset and programming-mode circuit listens to those lines, and opening the port with them on can leave it in its USB bootloader instead of running HealthMon.

```
----------------------------------------------
 SkopGO HealthMon 2.1.0 - monitoring - OK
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
 13  Display test
 14  Taps and silence
Choose:
```

| Menu | What's in it |
|---|---|
| 1 Status | Firmware, mode, wiring, whether the page has a password, Wi-Fi and signal, time, overall result, the silence, the last tap, last update check, each device's last result |
| 2 Wi-Fi (router) | Pick a network from a scan or type its name, then its password; change the password |
| 3 Setup hotspot | Its name and password |
| 4 Monitored devices | List with on/off, last result and check type; `a` adds one (URL, name, check type, slow limit); a number opens it to rename, change the URL or check type or slow limit, switch monitoring, check it, or remove it |
| 5 Display | Brightness (0–15), seconds between checks, image rotation, wiring, display test, glitch hunt, blink types, top-right LED while checking, status images back to the defaults, retries before an error |
| 6 Updates | Automatic daily update on/off, its hour, the time zone, update now, check versions (install one, or go back to an older one) |
| 7 Check devices now | Asks every saved device and prints each answer |
| 8 Live check log | Prints each device's answer at every check (off by default, so the menu stays readable) |
| 9 Open the setup hotspot now | Same as pressing RST twice |
| 10 Restart | |
| 11 Factory reset | Erases every setting after you type `YES` |
| 12 Settings page password | Removes it after you type `YES`; the next sign-in sets a new one |
| 13 Display test | Same as on the settings page (see *Display test*) |
| 14 Taps and silence | Tap sensor on/off, silence length, the three silence rules, silence or end the silence now, show the error list, minimum strength, live knock log |

Passwords show as `*` while you type them.

## Updates

Devices update from the releases of this repository (`jproter/skopgo-monhealth`). Once a day, at the chosen hour (default 03:00, New York time), each device:

1. reads the latest release tag;
2. downloads that release's firmware if the tag is newer than its own version;
3. flashes it and restarts (a planned restart: failures under way stay open in the log).

Every release is published twice by the workflow: as `HealthMon.bin` on the release, and as `HealthMon-vX.Y.Z.bin` on the **`firmware` branch**. Boards on 3.2.2 or later download from the branch, through `api.github.com`. The reason is memory. An HTTPS connection needs a receive buffer as large as the biggest TLS record the server sends: 16 KB, unless the server agrees to smaller ones. After a few hours of running, the board's ~28 KB of free memory no longer holds 17 KB in one piece, and the check or the install failed with *Unable to allocate memory for SSL structures and buffers*. github.com and api.github.com agree to 2 KB records; GitHub's release file host does not. So every update connection now uses a 4 KB buffer (about 5 KB in all). If the download stalls or drops on the way (it did once, at 97%), the board opens a new connection and asks for the rest of the file only (an HTTP Range request): what it already wrote to the flash stays. It tries up to 5 times; the log notes a resumed download. A release that isn't on the branch (older than 3.0.0) still comes from the release file host, which needs the full buffer and may fail on a board that has been running for long: restart it and install right away. The **System** page shows the free memory and its largest block.

The same `HealthMon.bin` runs on the D1 mini and the NodeMCU: both have 4 MB of flash and the same pins. Each board's wiring comes from its settings.

**Boards on 2.0.0 to 3.1.0 can't install an update by themselves**: they restart on their old version, or crash during the download. The RST button's note in the RTC memory sat where the boot loader keeps its "copy the new firmware" instruction, and its 0.2 s timer overwrote that instruction between the download and the restart; the display's timer also ran while the new firmware was written to flash. 3.1.1 moves the note and pauses every timer and interrupt of its own while an update installs. Such a board needs 3.1.1 or later flashed by USB once (see *Building and flashing by USB*); after that, updates install from GitHub.

Up to 3.2.0, an install (and *Update now*) could also stop at **Wrong HTTP Code** once the board had been running for a while. github.com answers with about 6 KB of headers, one line of them over 4 KB, and the HTTP library read each line whole and copied it: with the HTTPS connection open, more memory in one piece than was left. The redirect's address was lost and the install stopped at GitHub's 302. From 3.2.1, github.com's answers are read a byte at a time, keeping only the status and the address.

When a check or an install fails, the message says which step (GitHub's answer, the download, or flashing the file) and ends with the free memory and its largest block at that moment.

A board on 3.2.1 or earlier still downloads with the full 16 KB buffer. If its update fails with the memory message, restart it (**System → Restart**) and install as soon as it's back: right after a restart the memory is still in one piece.

### By hand: picking a version, or going back

On the settings page, **Updates**:

- **Update now** installs the latest release if it's newer. The page dims and says *Updating…* until it's done: the board restarts into the new version (the page reloads, and you sign in again), or the page shows why not, such as *Up to date*.
- **Check now** lists every release on GitHub: the newer ones, the installed one, and the older ones, each with its date and a link to its release notes. Pick one and **Install** it, pick the installed one and **Reinstall** it (from 3.3.2; handy to test the update path), or pick an older one and **Go back** to it (downgrade). Going back asks for a confirmation and says what changes: settings are kept, but ones added after that version are ignored by it until you update again. Before 2.1.0 there's no tap sensor; before 2.0.0 the page has no password and only the wired pins are driven, so the display of a soldered D1 mini stays dark.

The serial menu has the same list: 6 → 5. Going back there asks you to type `YES`.

The daily automatic update only ever moves forward: after going back, it installs the latest release again at its hour. Switch off **Automatic daily update** to stay on an older version.

To publish a new version:

1. Raise `FW_VERSION` in `HealthMon/version.h`, for example to `2.0.1`.
2. Add a `## v2.0.1` section at the top of `CHANGELOG.md`: a short summary of what changed, for the people installing it. Commit both.
3. Tag and push it:

```bash
git tag v2.0.1 && git push origin main v2.0.1
```

The *Firmware* workflow builds the firmware and creates the release with `HealthMon.bin`, with that `CHANGELOG.md` section as its notes. It refuses a tag that doesn't match `FW_VERSION`, or that has no section in `CHANGELOG.md`.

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

## Display test

Settings page **Display → Run test**, or serial menu 13. In about 8 s, printing each step on the serial port:

1. every LED at full brightness for 3 s, from the MAX7219's own test mode;
2. each row, top to bottom;
3. each column, left to right;
4. every LED at the set brightness for 2 s.

Then the display goes back to what it showed. If step 1 stays dark, the module gets no power or no data: check VCC on 5V (VIN on a NodeMCU), GND on G, and CLK, CS and DIN on the pins of the wiring in use. If step 1 lights but the rest doesn't, the data reaches the module only unreliably.

The firmware also sends the module its whole set-up and every row again every 100 ms, from a timer, so a module that missed a command, or misread one, is right again before you can see it.

## Orientation

The default start-up square looks the same any way round, so check with the smiley or with **Try on display**. If the shapes come out sideways or mirrored, or the dashed corner LEDs light in another corner, change `TRANSPOSE`, `FLIP_X` and `FLIP_Y` at the top of `HealthMon/display.cpp`.

If the matrix is mounted turned, set **Image rotation** (settings page **Display**, or serial menu 5 → 3) instead of rebuilding: 0°, 90° clockwise, 180° or −90° (counter-clockwise), measured from the image as built. Everything turns with it, including the check LED, the corner shown at power-up and the IP scroll, and the change shows at once.

## Serial log

Switch on menu 8, *Live check log*, to see each check, for example `[check] JOTA2 -> ALARM (HTTP 503 ALARM)`.

## Files

| File | What it does |
|---|---|
| `HealthMon/HealthMon.ino` | Start-up, the start-up window, joining Wi-Fi, the check loop, what the display shows |
| `HealthMon/button.cpp` | RST presses and holds, the Flash button, showing the IP address |
| `HealthMon/taps.cpp` | The tap sensor, the error list, the silence and its rules |
| `HealthMon/history.cpp` | The failure log and each device's uptime (24 h, 7 days, 30 days), kept in the flash |
| `HealthMon/display.cpp` | MAX7219 driver, pins for each wiring, orientation, the shapes, the font and scrolling text |
| `HealthMon/monitor.cpp` | Asking one device and judging its answer |
| `HealthMon/quiettls.h` | The HTTPS client: the display timer and the tap sensor pause while it connects (BearSSL's stack, enlarged at start-up, is in `monitor.cpp`) |
| `HealthMon/portal.cpp` | The setup hotspot, the web server, sign-in and the page's JSON API |
| `HealthMon/webpage.h` | The settings page itself (HTML, styles and script) |
| `HealthMon/settings.cpp` | Saving and loading settings, the page's password, factory reset |
| `HealthMon/console.cpp` | The serial console |
| `HealthMon/updater.cpp` | Daily and manual updates from GitHub releases |
| `HealthMon/version.h` | The firmware version |
| `docs/` | Wiring pictures |
