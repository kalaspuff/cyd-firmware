# cyd-firmware

Firmware for a CYD (ESP32-2432S028: ESP32 without PSRAM, 4 MB flash, 320x240 ILI9341, XPT2046 touch). It loops demo effects, and a tap opens a screen with the 40C3 talks.

## Commands

```sh
make sim                 # build the simulator, build/sim
make test                # build and run every tests/test_*.cpp, with the address sanitizer
build/sim --help         # all options; times are in milliseconds
build/sim --effect rings --to 8000 --sheet build/out/rings.png     # 16 frames on one sheet
build/sim --effect rings --to 3000 --shot build/out/r.png --scale 3
build/sim --from 19000 --to 22000 --gif build/out/transition.gif   # the whole loop; --mp4 too
build/sim --effect rings --flash "1000:HACK THE PLANET" --to 3500 --gif build/out/flash.gif
build/sim --effect rings --next 1000:iris --to 2500 --gif build/out/iris.gif
build/sim --tap 1000:160,120 --to 3000 --shot build/out/tap.png --now 2026-12-27T14:20:00+01:00
build/sim --alert 1000:5 --to 42000 --gif build/out/alert.gif     # the next talks' alert, as if 5 minutes before
build/sim --schedule FILE --trust uncertain ...   # other talks; a clock that is only a guess; --wifi: it looks for one
```

The firmware needs PlatformIO (`uv tool install platformio`):

```sh
pio run                  # .pio/build/cyd/firmware.factory.bin, which flashes at offset 0
make fake && tools/test_cyd.py   # test tools/cyd.py against the console on a pseudo-terminal
export CYD_PORT=...      # a serial port, or a pyserial URL such as rfc2217://host:2217
tools/cyd.py --help      # flash, backup, shot, tap, fx, next, text, alert, bench, time, info, log; `run` does several at once
```

## Layout

- `src/core/`: portable C++17, no Arduino or ESP-IDF: canvas, palette, arena, random numbers, sines, `Effect`, `Screen`, the runner, and the `Overlay` of transitions and texts.
- `src/effects/`: one `fx_<name>.cpp` per effect, listed in `registry.cpp`. Portable.
- `src/ui/`: the talks screens, `talks.cpp`, and the talk alerts, `alert.cpp`. `ui.cpp` says which `Screen` a tap opens. Portable.
- `src/schedule/`: the schedule's format, reader and now/next queries. Portable.
- `src/assets/`: generated fonts and pictures.
- `src/net/`: decides when and how to get the time and schedule changes, and what to believe. Portable: `updater.h` says what it needs of the hardware (`Link`).
- `src/hal/`: everything ESP32. For the network, `net.cpp` has sockets, TLS and flash, `wifi.cpp` the radio, and `qemu_ethernet.cpp` takes its place in QEMU.
- `sim/`: the simulator. `tools/`: Python tools, each a `uv run` script with inline dependencies.
- `tests/test_*.cpp`: standalone programs whose `main()` returns non-zero on failure (`tests/check.h` helps). They run from the top of the repository.

Includes start at `src`: `#include "core/effect.h"`. `make` picks up new `.cpp` files by itself. Portable code compiles with `-Wall -Wextra -Wshadow -Wdouble-promotion -Werror`.

## The drawing contract

- The canvas is 320x240 with one palette index per pixel, and the only full-screen buffer: there is no memory for a second one.
- Palette indices 0 to 15 are fixed (`color::` in `palette.h`): 0 dark, 1 light, 2 to 13 the style guide's colors 0 to 11, 14 black, 15 white. Effects own 16 to 255; the runner restores the rest.
- An effect gets 40 KB of scratch, `ctx.arena`, emptied when it starts. No `malloc`, no `new`, and no big members: those take memory while other effects play. Big tables are `const`, so they stay in flash.
- Motion follows `ctx.t_ms`, which counts from the effect's start, never the frame count.
- The canvas keeps the previous frame between calls, and nothing else draws on it while an effect plays.
- No floats in loops over pixels. Aim for 25 frames a second: about 30 ms for each frame on the ESP32.
- Sending a frame to the display takes 31 ms. By default an effect draws only when that is nearly over. It can draw at the same time, and run about twice as fast, when it returns true from `races_beam()` and gets each row with `canvas.row(y)`, from top to bottom, before it writes to it. `make test` checks that.

## Transitions and texts

- The runner puts an `Overlay` (`src/core/overlay.h`) over the effect: a mask between two effects, or a text. It is painted row by row where the strips are made, on core 0, and never into the canvas. So the old effect moves on while it is covered, the new one starts while everything is covered and moves as it appears, and a text leaves the effect as it was.
- `strip_us` in the console's `info` says how long the slowest strip took, mask included. It must stay well below the 512 us that sending one takes. `gap_us` says how long, and how often, the display waited inside a frame because no strip was ready.
- To add a mask, give it a kind, a name and a function in `overlay.cpp`. To add a text, add it to `TEXTS` in `runner.cpp`.
- This hangs in a crowd: light and dark must never change more than three times in any second. `tests/test_flicker.cpp` measures the whole loop, every pair of effects that can follow each other, and masks and texts over black and white.

## Write an effect

Copy `src/effects/fx_rings.cpp` to `fx_<name>.cpp`, rename it, and add `X(<name>)` to `registry.cpp`. `duration_ms()` sets how long it plays (20 seconds by default), and `group()` what it looks like: the logo plays first, then the runner shuffles the others, and keeps two of a group apart. `src/effects/dither.h` has the thresholds for ordered dithering, which suits the style better than smooth blends. Look at a contact sheet, at a frame at 100% and enlarged, then run `make test`.

The names that `greetings` shows are in the list at the top of `fx_greetings.cpp`: add a line to greet someone else.

## A screen over the effects

A `Screen` (`src/core/screen.h`) gets the canvas and palette as the effect left them, the arena, taps, and a `WallTime`, which says whether the time is certain, uncertain (after a power cut) or unknown.

The talks screens (`src/ui/talks.cpp`) draw everything anew each frame. A target is a `zone()` added where it is drawn, and fixed texts go through `label()`: one that doesn't fit makes `cramped()` true, which `tests/test_talks_sweep.cpp` looks for at every time of the congress. A downloaded schedule goes in with `talks_use_schedule()`. The schedule leaves out most German talks, so a hall without a talk isn't free: the screens say "Next in English", never "break". White titles run now, sage ones are still to come. `sim/clock.cpp` stands in for `hal/clock.h` outside the device.

## WiFi

- A client only: no access point, no open port, no mDNS, no update of the firmware. It's on for some seconds after power-on and every 30 minutes, sooner after a failure or while someone looks at a clock that isn't certain. `wifi` in the console says how the last try went, and why it failed; `wifi try` tries now, and `wifi try <bytes> [start|join|download [unchecked]]` does it with that much memory held back; `wifi set <ssid> [password]` adds a second network for tests.
- Whatever arrives is hostile. Two of four NTP servers must agree, in December 2026, and a jump has to be confirmed. The `Date` that comes over HTTPS overrules them. The prebuilt mbedTLS doesn't check the dates of certificates (`MBEDTLS_HAVE_TIME_DATE` is off): `Updater::download` does.
- A download goes into the slot of the `schedule` partition that isn't in use, and counts only if `Schedule::open()` takes the whole file. At boot the newest of both slots and the built-in one wins, so a cut-off write does no harm.
- TLS needs more memory than is left beside WiFi. So the runner lends it the canvas (`Runner::lend`) for the 2 to 3 seconds of a download: texts that need no canvas follow each other meanwhile. A tap ends the download at once.
- The driver runs on core 1, beside the effects: its task comes before all others and blocks interrupts, which on core 0 delayed the strips.
- Running out of memory must end in a reason, never in a restart. `Updater` checks before the radio, the join and the download that there is enough. After that WiFi and lwIP drop packets rather than take the last 4 KB (`PACKET_FLOOR` in `src/hal/radio.h`), because lwIP restarts the ESP32 when it can't have even 16 bytes. Some of ESP-IDF's convenience functions abort when they fail, such as `esp_netif_create_default_wifi_sta()`: call what is inside them instead.
- `radio_begin()` takes 13 KB for lwIP, the event loop and the one network interface at boot, and keeps them: lwIP can't be stopped, and loses 40 bytes with each interface that goes. A try gives back all it takes.
- After a crash, a watchdog or a brownout the first try waits 5 minutes, and 30 after the second in a row, so that something in the air can't keep the CYD restarting. An hour of running, power-on and `reboot` clear the count, which is in RTC memory.
- `tests/test_net.cpp` plays a network that is slow, absent, strange or hostile. The real TLS runs in QEMU: `-nic user,model=open_eth` gives `pio run -e qemu` a network, and `wifi try` starts.

## The talk alerts

`TalkAlert` (`src/ui/alert.cpp`) is an `Interruption` (`src/core/screen.h`): the runner asks it before each frame whether an alert is due, and plays it like an effect, after a transition. It remembers which alerts it has shown, so none comes twice when the clock changes. Its texts are copied into the arena, so a new schedule may arrive meanwhile. All of its scenes play twice: `AlertBoard::repeat()` begins the second round, with the minutes that are left by then. Keep an alert under 40 seconds, as the WiFi waits no longer than that for the canvas (`ROOM_MS`).

The board is made of `Row`s of `Flap`s: `send()` turns a flap to another letter, and only flaps that move are painted. Letters are at most 7 dots wide; `NARROW` redraws the wider ones. `tests/test_alert.cpp` plays the alerts of the whole congress, and `tests/test_flicker.cpp` measures some of them.

## The device

- Core 1 draws (`loop()` in `src/hal/main.cpp`). Core 0 turns the canvas into RGB565 strips and sends them by DMA, reads touch and the BOOT button, and answers the serial console at 460800 baud.
- BOOT: a short press plays the next effect, a long one turns the picture upside down.
- Taps: `TapDetector` in `src/core/input.h`, tuned by hand on the real board. `tests/touch_recording.h` has the taps it must catch. When touch misbehaves, `tools/cyd.py touch 20` shows each tap live, and touches that didn't count.
- `src/core/console.h` describes the console and how pictures travel. `bench` times every effect: look there when one is slow.
- The canvas and the arena are allocated first thing in `setup()`. About 63 KB of heap is left, and the WiFi takes most of it while it's on: `wifi` says how much was left at the worst moment of the last try, which should stay above 10 KB. `stacks_free` in `info` says what each task's stack never used.
- `loop()` has 10 seconds to come round, or the task watchdog restarts the CYD: call `feedLoopWDT()` in whatever makes it wait longer. `crash panic` and `crash hang` in the console test that it recovers.
- An SD card may sit in the slot. It isn't ours: never drive its pins (5, 18, 19, 23).
- `partitions.csv` keeps 512 KB for downloaded schedules (`schedule`, data, subtype 0x40).
- `pio run -e qemu` builds without the display's SPI, whose interrupt Espressif's QEMU lacks: boot, console, clock, storage, drawing and the network (over Ethernet) work there.
