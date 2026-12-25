#include <cstring>
#include <string>
#include <vector>

#include "check.h"
#include "core/runner.h"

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

  advance(1000);
  CHECK(is("a") && a.starts == 1 && a.last_t == 980 && !r.races_beam());
  CHECK(shown->rgb565[16] == 0xFFFF && shown->rgb565[3] == Palette::pack(0x13, 0xAE, 0xA3));
  advance(1100);  // the transition has begun, so the effect stands still
  CHECK(is("a") && a.last_t < 2000 && !r.races_beam());
  advance(500);
  CHECK(is("b") && b.starts == 1 && r.races_beam());
  advance(1000);
  CHECK(shown->rgb565[16] == Palette::pack(128, 128, 128));

  r.tap(1, 2);
  CHECK(!r.races_beam());
  advance(20);
  CHECK(is("screen") && panel.opened == 1 && panel.taps == 0 && panel.seen == 1000 && pixels[0] == color::Light);
  advance(60000);
  CHECK(is("screen"));
  r.tap(3, 4);
  advance(1000);
  CHECK(panel.taps == 1 && is("a") && a.starts == 2);

  CHECK(r.play("b") && !r.play("c"));
  advance(1000);
  CHECK(is("b"));
  r.hold(true);
  advance(10000);
  CHECK(is("b") && b.last_t > 9000);
  r.next();
  advance(1000);
  CHECK(is("a"));

  // Without a screen, a tap plays the next effect. Without effects, nothing breaks.
  Runner bare(Canvas{pixels.data()}, arena, 1, effects, 2, nullptr);
  bare.frame(0, wall);
  bare.tap(0, 0);
  bare.frame(20, wall);
  bare.frame(600, wall);
  CHECK(!strcmp(bare.playing(), "b"));
  Runner empty(Canvas{pixels.data()}, arena, 1, effects, 0, nullptr);
  empty.next();
  empty.frame(0, wall);
  arena.reset();
  return check_result();
}
