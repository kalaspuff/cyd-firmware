#include <cstring>
#include <string>
#include <vector>

#include "check.h"
#include "core/runner.h"
#include "schedule/schedule.h"

#if defined(__SANITIZE_ADDRESS__)
#include <sanitizer/asan_interface.h>
#endif

namespace {

struct Solid final : Effect {
  const char* name_;
  uint8_t shade;
  bool races;
  int starts = 0;
  uint32_t last_t = 0;
  Solid(const char* n, uint8_t s, bool r) : name_(n), shade(s), races(r) {}
  const char* name() const override { return name_; }
  uint32_t duration_ms() const override { return 2000; }
  bool races_beam() const override { return races; }
  void start(FrameCtx& ctx, Canvas&, Palette& pal) override {
    starts++;
    CHECK(ctx.t_ms == 0 && ctx.arena.used == 0);
    CHECK(ctx.arena.alloc(ARENA_BYTES - 64));
    pal.set(16, shade, shade, shade);
  }
  void frame(FrameCtx& ctx, Canvas& canvas, Palette& pal) override {
    CHECK(ctx.dt_ms <= 100);
    last_t = ctx.t_ms;
    canvas.fill(16);
    pal.set(3, 255, 0, 0);  // against the rules
  }
};

struct Panel final : Screen {
  int opened = 0, taps = 0;
  int64_t seen = 0;
  bool open_ = false;
  void open(FrameCtx& ctx, Canvas&, Palette&, const WallTime& wall) override {
    opened++, open_ = true, seen = wall.unix_s;
    CHECK(ctx.arena.used == 0);
  }
  bool frame(FrameCtx&, Canvas& canvas, Palette&, const WallTime&) override {
    canvas.fill(color::Light);
    return open_;
  }
  void tap(int, int) override { taps++, open_ = false; }
};

// Lends most of the arena, as TLS needs it, with the real effects.
void lending() {
  constexpr size_t LENT = 33 * 1024;  // NET_ROOM in src/hal/net.h
  std::vector<uint8_t> pixels(size_t(W) * H);
  std::vector<uint64_t> memory(ARENA_BYTES / 8);
  const WallTime wall{schedule::kEventBegin + 50000, TimeTrust::Certain};
  for (int first = 0; first < EFFECT_COUNT; first++) {
    Arena arena(memory.data(), ARENA_BYTES);
    Runner r(Canvas{pixels.data()}, arena, uint32_t(first + 1));
    uint32_t now = 5;
    const auto run = [&](uint32_t ms) {
      for (const uint32_t end = now + ms; now < end; now += 40) {
        r.frame(now, wall);
        CHECK(!arena.overflowed);
        // Whoever has it writes all over it.
        if (r.lent()) {
          CHECK(arena.size == ARENA_BYTES - LENT && arena.used <= arena.size);
#if defined(__SANITIZE_ADDRESS__)
          ASAN_UNPOISON_MEMORY_REGION(arena.base + arena.size, LENT);
#endif
          memset(arena.base + arena.size, int(now), LENT);
        }
      }
    };
    r.play(EFFECTS[first]->name());
    run(1500);
    CHECK(!r.lent());
    r.lend(LENT);
    CHECK(!r.lent());
    uint32_t waited = 0;
    while (!r.lent() && waited < 5000) run(40), waited += 40;
    CHECK(waited < 5000);

    // Whatever anybody asks for, and through every change of the effects.
    if (first % 3 == 0) {
      run(200000);
    } else {
      for (int i = 0; i < EFFECT_COUNT; i++) r.play(EFFECTS[i]->name()), run(2500), r.next(), run(2500);
      r.restart(), r.play("greetings"), run(2500);
    }
    // The talks open and close all the same.
    r.tap(1, 1), run(3000);
    CHECK(!strcmp(r.playing(), "screen") && r.lent());
    // Taken back while a screen is open, and asked for anew: only once that has closed.
    r.lend(0), run(80);
    CHECK(!r.lent() && arena.size == ARENA_BYTES);
    r.lend(LENT), run(1000);
    CHECK(!r.lent() && !strcmp(r.playing(), "screen"));
    r.tap(W - 5, 5), run(4000);
    CHECK(r.lent());
    // And everything plays again afterwards.
    r.lend(0);
    r.play("greetings"), run(3000);
    CHECK(!strcmp(r.playing(), "greetings"));
  }

  // Without an effect that can do without it, it never comes, and nothing changes.
  Solid a("a", 255, false), b("b", 128, true);
  Effect* const effects[] = {&a, &b};
  Arena arena(memory.data(), ARENA_BYTES);
  Runner r(Canvas{pixels.data()}, arena, 1, effects, 2, nullptr);
  r.lend(LENT);
  for (uint32_t t = 0; t < 1900; t += 40) r.frame(t, wall);
  CHECK(!r.lent());
  CHECK(a.starts == 1);
}

}  // namespace

int main() {
  std::vector<uint8_t> pixels(size_t(W) * H);
  std::vector<uint64_t> memory(ARENA_BYTES / 8);
  Arena arena(memory.data(), ARENA_BYTES);
  Solid a("a", 255, false), b("b", 128, true);
  Effect* const effects[] = {&a, &b};
  Panel panel;
  const WallTime wall{1000, TimeTrust::Certain};

  Runner r(Canvas{pixels.data()}, arena, 1, effects, 2, &panel);
  uint32_t t = 0xFFFFFF00;  // wraps soon
  const Palette* shown = nullptr;
  auto advance = [&](uint32_t ms) {
    for (const uint32_t end = t + ms; t != end; t += 20) shown = &r.frame(t, wall);
  };
  auto is = [&](const char* name) { return !strcmp(r.playing(), name); };

  auto over = [&] { return int(r.overlay().kind); };
  auto until = [&](auto done, uint32_t most) {
    const uint32_t from = t;
    while (!done() && t - from < most) advance(20);
    CHECK(done());
    return t - from;
  };
  auto settle = [&] { until([&] { return !over(); }, 4000); };

  advance(1000);
  CHECK(is("a") && a.starts == 1 && a.last_t == 980 && !r.races_beam() && !over());
  CHECK(shown->rgb565[16] == 0xFFFF && shown->rgb565[3] == Palette::pack(0x13, 0xAE, 0xA3));

  // Both effects move while a mask covers the one and uncovers the other, which starts while
  // everything is covered.
  r.next(Overlay::Iris);
  advance(300);
  CHECK(over() == Overlay::Iris && is("a") && a.last_t == 1280 && r.overlay().amount > 0 && r.overlay().amount < 256);
  until([&] { return b.starts == 1; }, 1000);
  CHECK(is("b") && r.overlay().amount == 0 && r.overlay().leaving && b.last_t == 0 && r.races_beam());
  advance(200);
  CHECK(over() == Overlay::Iris && b.last_t == 200);
  settle();
  CHECK(shown->rgb565[16] == Palette::pack(128, 128, 128));

  // A text interrupts the effect, which goes on where it was.
  advance(720);
  CHECK(r.flash("cyber") && !r.flash("a text that is much too long for a screen this small") && r.flash("cyber"));
  const uint32_t before = b.last_t;
  advance(20);
  CHECK(over() == Overlay::Text && r.overlay().text.lines == 1 && r.overlay().text.line[0].logo);
  advance(500);
  CHECK(b.last_t <= before + 20 && b.starts == 1);
  settle();
  CHECK(is("b") && b.starts == 1 && b.last_t < before + 500);

  // In time, the next effect comes by itself.
  until([&] { return is("a"); }, 5000);
  CHECK(over() && a.starts == 2);
  settle();

  // A tap during a text opens the screen at once.
  advance(720);
  r.flash();
  advance(200);
  CHECK(over() == Overlay::Text);
  r.tap(1, 2);
  CHECK(!r.races_beam());
  advance(20);
  CHECK(is("screen") && !over() && panel.opened == 1 && panel.taps == 0 && panel.seen == 1000 && pixels[0] == color::Light);
  advance(60000);
  CHECK(is("screen") && !over());
  r.tap(3, 4);
  advance(300);
  CHECK(panel.taps == 1 && over() && pixels[0] == color::Light);
  until([&] { return is("b") && b.starts == 2; }, 3000);

  r.hold(true);
  settle();
  CHECK(r.play("a") && !r.play("c"));
  until([&] { return is("a"); }, 5000);
  settle();
  advance(30000);
  CHECK(is("a") && a.last_t > 29000 && !over());
  r.next();
  until([&] { return is("b"); }, 2000);
  r.restart();
  CHECK(!over());

  // In the loop, about every second transition is a text, all kinds come, and no text comes twice
  // in a row.
  {
    Solid c("c", 3, true), d("d", 4, true);
    Effect* const loop[] = {&c, &d};
    Runner run(Canvas{pixels.data()}, arena, 7, loop, 2, &panel);
    int seen[Overlay::Text + 1] = {}, last = 0;
    std::string text;
    for (uint32_t now = 0; now < 1000000; now += 40) {
      run.frame(now, wall);
      const Overlay& o = run.overlay();
      if (o.kind && !last) seen[o.kind]++;
      if (o.kind == Overlay::Text && !last) {
        std::string is_now;
        for (int i = 0; i < o.text.lines; i++)
          for (const auto& row : o.text.line[i].dots) is_now += o.text.line[i].logo ? "logo" : std::string(row, row + sizeof row);
        CHECK(is_now != text);
        text = is_now;
      }
      last = o.kind;
    }
    int masks = 0;
    for (int k = 1; k <= Overlay::MASKS; k++) {
      CHECK(seen[k] > 5);
      masks += seen[k];
    }
    CHECK(seen[Overlay::Text] > masks * 2 / 3 && masks > seen[Overlay::Text] * 2 / 3);
  }

  // Without a screen, a tap plays the next effect. Without effects, nothing breaks.
  Runner bare(Canvas{pixels.data()}, arena, 1, effects, 2, nullptr);
  bare.frame(0, wall);
  bare.tap(0, 0);
  for (uint32_t now = 20; now < 1000; now += 20) bare.frame(now, wall);
  CHECK(!strcmp(bare.playing(), "b"));
  Runner empty(Canvas{pixels.data()}, arena, 1, effects, 0, nullptr);
  empty.next();
  empty.frame(0, wall);
  arena.reset();
  lending();
  return check_result();
}
