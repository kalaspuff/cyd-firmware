# cyd-firmware

Firmware that turns a CYD, a cheap ESP32 board with a 320x240 touch display, into a badge for your bag at 40C3. It loops demo effects in the "Model Citizens" style, and a tap shows the talks that run now and next in the five halls.

**[Put it on your CYD ↓](#put-it-on-a-cyd)**

<p>
<img src="docs/rocket.png" width="320" alt="A rocket flying past a planet">
<img src="docs/scanner.png" width="320" alt="The citizen scanner: too many opinions">
<img src="docs/cyber.png" width="320" alt="CYBER CYBER CYBER, black on yellow">
<img src="docs/talks.png" width="320" alt="The talks in all five halls">
<img src="docs/alert.png" width="320" alt="A split-flap board: fork, 14:20, in 5 minutes, Celestial navigation with lots of math">
</p>

## Use it

**Tap** while the effects play to see the talks. Then:

| Tap | and you get |
| --- | --- |
| a hall | its talk in full, and the next ones (tap one to read it) |
| the arrow, or the hall's name | back |
| the **X** | the effects, which also come back after 25 seconds without a tap |
| the top bar (in a hall, the time) | setting the clock |

- A **filled** tag means a talk is running in that hall, an **outlined** one that none is. White titles run now, green ones are still to come.
- The **German flag** marks a talk in German. The schedule holds the talks in English, plus four German events: Opening Ceremony, Closing Ceremony, Hacker Jeopardy and Security Nightmares. So a hall without a talk here isn't necessarily free.
- **Set the clock:** pick the day, set the time in Hamburg with **+** and **−**, then tap the green bar at the bottom.
- **WiFi:** at 40C3 the CYD joins the open `40C3-legacy` network for a few seconds every half an hour, sets its clock and fetches changes of the schedule. Big yellow texts play while it does. It works without WiFi too.
- **Talk alerts:** 10 and 5 minutes before talks start, a departures board interrupts the effects and shows the hall, time, title and speakers, all of it twice in a row. The yellow one is the last call. A tap opens the talk that is on it. Alerts come only when the clock is right, and never over the talks screens: if you close those within two minutes, a missed alert comes then.
- **BOOT button:** a short press plays the next effect (from the talks too), a long one turns the picture upside down.

## Put it on a CYD

You need an **ESP32-2432S028 with an ILI9341 display** (ST7789 variants haven't been tried), a USB data cable and [uv](https://docs.astral.sh/uv/getting-started/installation/), on macOS or Linux.

> This **replaces the firmware** on the board and resets its settings. The SD card isn't touched: the firmware never uses it.

```sh
curl -LO https://github.com/kalaspuff/cyd-firmware/releases/download/latest/cyd-firmware.bin
uvx esptool write-flash 0 cyd-firmware.bin
```

`esptool` looks for the board by itself. If it picks the wrong port or finds none, list them and name yours with `uvx esptool --port PORT write-flash 0 cyd-firmware.bin`:

```sh
uvx --from pyserial pyserial-ports     # macOS: /dev/cu.usbserial-…   Linux: /dev/ttyUSB0
```

- No port at all: try another cable, many only charge.
- "Permission denied" on Linux: `sudo usermod -aG dialout $USER` (`uucp` on Arch), then log out and in.
- Want the old firmware back later? Save it first: `uvx esptool read-flash 0 0x400000 old.bin`

### Wrong colors, direction or touch

Open the board's console, type a command and press Enter. Ctrl+] quits. `help` lists the commands. The settings are saved on the board.

```sh
uvx --from pyserial pyserial-miniterm -e PORT 460800
```

| Problem | Command |
| --- | --- |
| colors look like a negative | `panel invert` |
| red and blue are swapped | `panel rgb` |
| picture is upside down | `flip` (or hold BOOT) |
| taps land in the wrong place | `touch`, see below |

To calibrate touch, with the picture not flipped: type `touch 20`, then tap close to the left edge, the right edge, the top and the bottom within 20 seconds. Each tap prints a line with two numbers after `raw`. Take the first one of the left and right taps and the second one of the top and bottom taps, and enter `touch LEFT RIGHT TOP BOTTOM` with those four. The default is `touch 107 3700 422 3604`.

## If something goes wrong at the event

**Before you leave home**, keep `cyd-firmware.bin` on the laptop and run the `uvx` commands above once, so that they work without internet.

**The time is wrong** (orange bar, `?` or `~`): after losing power, the clock goes on from the last time it saved, so it is behind. Tap the top bar and set it. If it happens to be right, just tap the green bar.

**The time or the talks don't update over WiFi:** it needs the open `40C3-legacy` network, and tries again after a minute, then less and less often, up to every half an hour. Opening the talks while the time is uncertain makes it try sooner. With a computer connected, `tools/cyd.py wifi` says why the last try failed, `tools/cyd.py wifi try` tries now, and `tools/cyd.py schedule` says which talks are in use. To test it somewhere else, add a network with `tools/cyd.py wifi set <name> <password>`, and remove it with `tools/cyd.py wifi clear`: the board keeps the password in plain text.

**No talks show:** check the date and time first. The talks are those of December 27th to 30th and are built into the firmware, so no card is needed. If the clock is right and they are still missing, flash the latest release.

**It doesn't start:**

1. Unplug it and plug it in again, with another cable or power source. Don't hold BOOT while you do: that leaves the screen dark, waiting to be flashed.
2. Open the console (above) and press the board's reset button: it may say why. If it answers, `light 100` turns the backlight up, and `info` shows why it last started.
3. Flash it again, as above.

With a clone of this repository, this flashes the latest release, **keeps the settings** and sets the clock from the laptop:

```sh
CYD_PORT=PORT tools/cyd.py flash latest
```

## Change it

It's C++, with a simulator that needs only `g++` and `make` (`make sim test`), so most changes need no board. [AGENTS.md](AGENTS.md) says how the code is laid out, how to write an effect and how to build the firmware.

## Credits

- Logo, citizens, icons and patterns: the 40C3 design team, [CC0](https://events.ccc.de/congress/2026/infos/styleguide/).
- [Jersey 10](https://github.com/scfried/soft-type-jersey) by The Soft Type Project Authors, under the [SIL Open Font License](src/assets/LICENSE-Jersey10.txt).
- Hack, under the [MIT and Bitstream Vera licenses](src/assets/LICENSE-Hack.txt).
- The board's pins come from Kiwi's [cyd-video-player](https://github.com/kiwiholmberg/cyd-video-player).
- The CYBER logo: its origin and license aren't known. Ask before you use it elsewhere.
