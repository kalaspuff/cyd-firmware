# cyd-firmware

Firmware for a CYD (ESP32-2432S028: a 320x240 touch display with an ESP32) worn on a bag at 40C3. It loops demo effects; a tap shows the talks that run now and next: those in English, and four in German.

```sh
make sim test                                 # needs only g++ and make
build/sim --effect rings --gif rings.gif      # needs ffmpeg
```

[AGENTS.md](AGENTS.md) says how the code is laid out and how to write an effect.
