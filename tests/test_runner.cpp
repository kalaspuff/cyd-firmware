#include <cstring>
#include <set>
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

// Stands for an effect in the order, and draws nothing.
struct Tagged final : Effect {
  const char* name_ = "";
  Group group_ = Group::None;
  const char* name() const override { return name_; }
  Group group() const override { return group_; }
  void start(FrameCtx&, Canvas&, Palette&) override {}
  void frame(FrameCtx&, Canvas&, Palette&) override {}
};

// The names in the order that `next` plays them. At `jump`, the console asks for one of them.
std::vector<std::string> order(Canvas canvas, Arena& arena, uint32_t seed, Effect* const* effects, int count, int plays, int jump = -1) {
  Runner run(canvas, arena, seed, effects, count, nullptr);
  std::vector<std::string> seen;
  for (uint32_t now = 0; int(seen.size()) < plays; now += 40) {
    run.frame(now, {});
    if (run.overlay().kind) continue;
    if (seen.empty() || seen.back() != run.playing()) seen.push_back(run.playing());
    if (int(seen.size()) == jump) run.play(effects[count / 2]->name());
    else run.next(Overlay::Wipe);
  }
  return seen;
}

void orders(Canvas canvas, Arena& arena) {
  // As many as the real effects with their groups, and a set that only just fits: half of them are
  // of one group.
  const size_t count = size_t(EFFECT_COUNT);
  std::vector<Tagged> real_ones(count), few(8);
  std::vector<Effect*> real, tight;
  for (Tagged& e : real_ones) {
    const Effect& like = *EFFECTS[real.size()];
    e.name_ = like.name(), e.group_ = like.group();
    real.push_back(&e);
  }
  static constexpr const char* NAMES[8] = {"0", "1", "2", "3", "4", "5", "6", "7"};
  for (Tagged& e : few) {
    e.name_ = NAMES[tight.size()];
    if (tight.size() % 2) e.group_ = Group::Text;
    tight.push_back(&e);
  }
  struct Set {
    Effect* const* effects;
    int count;
  };
  for (const Set set : {Set{real.data(), EFFECT_COUNT}, Set{tight.data(), 8}}) {
    const size_t n = size_t(set.count);
    auto group = [&](const std::string& name) {
      for (int i = 0; i < set.count; i++)
        if (name == set.effects[i]->name()) return set.effects[i]->group();
      return Group::None;
    };
    std::set<std::vector<std::string>> all;
    for (uint32_t seed = 1; seed <= 12; seed++) {
      const auto names = order(canvas, arena, seed, set.effects, set.count, set.count * 3);
      CHECK(names[0] == set.effects[0]->name());
      for (size_t round = 0; round < 3; round++)
        CHECK(std::set<std::string>(names.begin() + long(round * n), names.begin() + long(round * n + n)).size() == n);
      for (size_t i = 1; i < names.size(); i++)
        CHECK(names[i] != names[i - 1] && (group(names[i]) == Group::None || group(names[i]) != group(names[i - 1])));
      CHECK(order(canvas, arena, seed, set.effects, set.count, set.count * 3) == names);
      all.insert(names);
    }
    CHECK(all.size() == 12);
  }
  // One that was asked for by name counts as played, so each still plays once in the round.
  const char* const asked = real[real.size() / 2]->name();
  for (uint32_t seed = 1; seed <= 12; seed++) {
    if (order(canvas, arena, seed, real.data(), EFFECT_COUNT, 2)[1] == asked) continue;
    const auto names = order(canvas, arena, seed, real.data(), EFFECT_COUNT, EFFECT_COUNT, 2);
    CHECK(names[2] == asked && std::set<std::string>(names.begin(), names.end()).size() == names.size());
  }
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

  orders(Canvas{pixels.data()}, arena);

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
  return check_result();
}
