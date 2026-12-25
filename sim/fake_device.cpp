// A device on a pseudo-terminal, with the real console and effects, to test tools/cyd.py against.
// It can lose and damage bytes both ways, as a serial bridge does.
#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <termios.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "clock.h"
#include "core/console.h"
#include "core/runner.h"

namespace {

uint8_t pixels[W * H];
alignas(8) uint8_t scratch[ARENA_BYTES];
Arena arena(scratch, sizeof scratch);

uint64_t micros() {
  using namespace std::chrono;
  return uint64_t(duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
}

struct Fake final : ConsoleDevice {
  int fd;
  uint32_t faults;  // in a million bytes: half lose a burst of 1 to 26, half damage one byte
  Rng noise{12345};
  uint32_t losing = 0;
  Runner runner{Canvas{pixels}, arena, 1};
  const Palette* shown = nullptr;
  bool frozen = false;
  int taps = 0, flips = 0, last_x = -1, last_y = -1;
  uint32_t bad = 0;

  Fake(int f, uint32_t rate) : fd(f), faults(rate) {}

  std::vector<uint8_t> line_noise(const uint8_t* p, size_t n) {
    std::vector<uint8_t> out;
    for (size_t i = 0; i < n; i++) {
      if (losing) {
        losing--;
        continue;
      }
      if (faults && noise.below(1000000) < faults) {
        bad++;
        if (noise.below(2)) losing = noise.below(26);
        else out.push_back(uint8_t(p[i] ^ (1 + noise.below(255))));
        continue;
      }
      out.push_back(p[i]);
    }
    return out;
  }
  void write(const void* data, size_t n) override {
    const auto out = line_noise(static_cast<const uint8_t*>(data), n);
    for (size_t at = 0; at < out.size();) {
      const ssize_t sent = ::write(fd, out.data() + at, out.size() - at);
      if (sent < 0) return;
      at += size_t(sent);
    }
  }

  void info(Console& out) override {
    out.line("version fake");
    out.line("playing %s", runner.playing());
    out.line("over %s", overlay_name(runner.overlay().kind));
    out.line("taps %d last %d,%d", taps, last_x, last_y);
    out.line("flips %d", flips);
    out.line("faults %u", unsigned(bad));
  }
  void tap(int x, int y) override { taps++, last_x = x, last_y = y, runner.tap(x, y); }
  void next(int kind) override { runner.next(kind); }
  bool flash(const char* text) override { return runner.flash(text); }
  void alert(int minutes) override { runner.announce(minutes); }
  void play(const char* name) override { runner.play(name); }
  WallTime time() override { return clock_now(); }
  void set_time(int64_t unix_s) override { clock_set(unix_s * 1000); }
  void flip() override { flips++; }
  void reboot() override {
    static const char BOOT[] = "\r\nets Jul 29 2019 12:21:46\r\n\r\nrst:0xc (SW_CPU_RESET)\r\n";
    write(BOOT, sizeof BOOT - 1);
    taps = flips = 0, sim_clock_set(0, TimeTrust::None);
    runner.restart();
  }
  bool freeze(const uint8_t*& canvas, const Palette*& palette, const Overlay*& overlay) override {
    canvas = pixels, palette = shown, overlay = &runner.overlay();
    return frozen = shown != nullptr;
  }
  void resume() override { frozen = false; }
  bool bench(int effect, uint32_t ms, BenchResult& r) override {
    Effect& e = *EFFECTS[effect];
    Canvas canvas{pixels};
    Palette pal;
    pal.reset();
    Rng rng(1);
    r = {};
    arena.reset();
    const uint64_t begin = micros();
    FrameCtx start{0, 0, rng, arena};
    e.start(start, canvas, pal);
    r.start_us = uint32_t(micros() - begin);
    uint64_t total = 0;
    for (uint32_t t = 40; t <= ms; t += 40) {
      FrameCtx ctx{t, 40, rng, arena};
      const uint64_t before = micros();
      e.frame(ctx, canvas, pal);
      const uint32_t us = uint32_t(micros() - before);
      total += us, r.frames++;
      if (us > r.worst_us) r.worst_us = us;
    }
    r.average_us = r.frames ? uint32_t(total / r.frames) : 0;
    r.elapsed_us = uint32_t(micros() - begin);
    r.arena_used = uint32_t(arena.used);
    return true;
  }
  void end_bench() override { runner.restart(); }
  bool command(Console& out, const char* name, const char* args, const char*& error) override {
    if (strcmp(name, "touch")) return false;
    const int seconds = atoi(args);
    if (seconds < 1) return error = "touch <seconds>", true;
    out.line("touching for %d s", seconds);
    for (int i = 0; i < seconds * 5; i++) {
      usleep(200000);
      out.line("tap %d", i);
    }
    return true;
  }
};

}  // namespace

int main(int argc, char** argv) {
  const uint32_t faults = argc > 1 ? uint32_t(atoi(argv[1])) : 0;
  int fd, terminal;
  char path[128];
  if (openpty(&fd, &terminal, path, nullptr, nullptr)) return perror("openpty"), 1;
  termios raw;
  tcgetattr(terminal, &raw);
  cfmakeraw(&raw);
  tcsetattr(terminal, TCSANOW, &raw);
  printf("%s\n", path);
  fflush(stdout);

  static Fake device(fd, faults);
  static Console console(device);
  const uint64_t boot = micros();
  uint64_t next_frame = 0, next_log = 0;
  for (;;) {
    const uint32_t now = uint32_t((micros() - boot) / 1000);
    sim_clock(now);
    pollfd p{fd, POLLIN, 0};
    if (poll(&p, 1, 5) > 0 && (p.revents & POLLIN)) {
      uint8_t buffer[256];
      const ssize_t n = read(fd, buffer, sizeof buffer);
      if (n > 0) {
        const auto in = device.line_noise(buffer, size_t(n));
        console.feed(in.data(), in.size(), now);
      }
    }
    console.tick(now);
    if (now >= next_frame && !device.frozen) {
      device.shown = &device.runner.frame(now, device.time());
      next_frame = now + 40;
    }
    if (faults && now >= next_log) {  // the ESP-IDF logs on the same line
      static const char LOG[] = "I (4711) wifi: noise from another task\r\n";
      device.write(LOG, sizeof LOG - 1);
      next_log = now + 300;
    }
  }
}
