#include "core/runner.h"

#include <cstring>

namespace {

// Nothing covers the picture sooner than this after the last time. With the lengths below, that
// keeps light and dark from changing more than three times in a second, which a crowd needs to be
// safe from: tests/test_flicker.cpp measures it.
constexpr uint32_t CALM_MS = 700, SCREEN_CALM_MS = 1000;  // the second after a screen opened

constexpr uint32_t DEAF_MS = 300;    // taps don't count for that long after the screen opened or closed
constexpr uint32_t INVERT_MS = 360;  // yellow on black for that long
constexpr uint32_t LINE_MS = 180;    // from one line to the next

struct Text {
  const char* text;
  enum : uint8_t { Any, Lines, NeedsScreen } how;
};
constexpr Text TEXTS[] = {
    {"CCC", Text::Any},
    {"40C3", Text::Any},
    {"CYBER", Text::Any},
    {"CYBER CYBER CYBER", Text::Lines},
    {"HACK THE PLANET", Text::Any},
    {"USE MORE BANDWIDTH", Text::Any},
    {"BE EXCELLENT", Text::Any},
    {"TAP FOR TALKS", Text::NeedsScreen},
    {"DON'T PANIC", Text::Any},
    {"TUWAT", Text::Any},
    {"MODEL CITIZEN", Text::Any},
};
constexpr int TEXT_COUNT = sizeof TEXTS / sizeof TEXTS[0];

// 0 to 65536, slow at the end or at the start.
uint32_t part(uint32_t t, uint32_t of) { return t >= of ? 65536 : t * 65536 / of; }
int ease_out(uint32_t t, uint32_t of, int whole) {
  const uint32_t rest = (65536 - part(t, of)) >> 4;  // 0 to 4096
  return whole - int(rest * rest / 4096) * whole / 4096;
}
int ease_in(uint32_t t, uint32_t of, int whole) { return whole - ease_out(t < of ? of - t : 0, of, whole); }

// Letters that come down hard, in one step: each one more would turn light dark and back again.
uint16_t slam(uint32_t t) { return t < 90 ? 500 : 256; }

}  // namespace

const char* Runner::playing() const {
  if (phase_ == Phase::Screen) return "screen";
  return count_ ? effect().name() : "none";
}

bool Runner::races_beam() const {
  // What starts an effect or opens a screen may write anywhere.
  return count_ && phase_ == Phase::Play && !open_screen_ && !switches() && effect().races_beam();
}

void Runner::tap(int x, int y) {
  if (deaf_ms_) return;  // the second half of a double tap
  if (phase_ == Phase::Screen) return screen_->tap(x, y);
  if (phase_ == Phase::Play && index_ == ALERT) alert_->tapped(x, y);
  if (screen_) open_screen_ = true;
  else next();
}

// Picks the effect that comes next, from those that haven't played in this round.
int Runner::following() {
  const uint64_t all = ~0ull >> (64 - count_);
  if (played_ == all) played_ = 0;
  int left = 0, of_group[int(Group::Count)] = {};
  for (int i = 0; i < count_; i++)
    if (!(played_ >> i & 1)) left++, of_group[int(effects_[i]->group())]++;

  // Whether a group would have too many left to keep them apart, once this group has its turn.
  auto stuck = [&](Group turn) {
    for (int g = 1; g < int(Group::Count); g++) {
      const bool now = g == int(turn);
      if (of_group[g] - now > (left - now) / 2) return true;
    }
    return false;
  };
  const Group before = effects_[looped_]->group();
  int best = looped_, best_rank = 0;
  uint32_t ties = 0;
  for (int i = 0; i < count_; i++) {
    if (played_ >> i & 1 || i == looped_) continue;
    const Group g = effects_[i]->group();
    const int rank = g != Group::None && g == before ? 1 : stuck(g) ? 2 : 3;
    if (rank > best_rank) best_rank = rank, ties = 0;
    if (rank == best_rank && !order_.below(++ties)) best = i;
  }
  return best;
}

void Runner::next(int kind) {
  if (!count_) return;
  if (target_ < 0) target_ = following();
  if (kind) asked_kind_ = kind;
}

bool Runner::play(const char* name) {
  for (int i = 0; i < count_; i++) {
    if (strcmp(effects_[i]->name(), name)) continue;
    if (phase_ == Phase::Boot) index_ = i;
    else target_ = i;
    return true;
  }
  return false;
}

bool Runner::flash(const char* text) {
  wanted_.lines = 0;
  if (text && !wanted_.set(text)) return asked_text_ = false;
  wanted_index_ = -1;
  for (int i = 0; text && i < TEXT_COUNT; i++)
    if (!strcmp(text, TEXTS[i].text)) wanted_index_ = i;
  return asked_text_ = true;
}

void Runner::restart() {
  if (lent()) return;  // it will be, with the next effect
  end();
  if (index_ == ALERT) index_ = following();
  phase_ = Phase::Boot, target_ = -1, asked_kind_ = 0, calm_ms_ = deaf_ms_ = 0;
  open_screen_ = asked_text_ = false;
}

void Runner::start(int index, uint32_t now_ms) {
  index_ = index;
  if (index != ALERT) looped_ = index, played_ |= 1ull << index;
  phase_ = Phase::Play;
  phase_start_ = now_ms;
  target_ = -1, asked_kind_ = 0;
  still_ = false;
  if (covered_) canvas_.fill(color::Dark);
  covered_ = false;
  const uint32_t length = effect().duration_ms();
  text_at_ = index != ALERT && length >= 10000 && !rng_.below(3) ? length / 100 * uint32_t(rng_.range(35, 65)) : 0;
  arena_.reset();
  pal_.reset();
  FrameCtx ctx{0, 0, rng_, arena_};
  effect().start(ctx, canvas_, pal_);
}

// --- What covers the picture --------------------------------------------------------------------

void Runner::end() {
  stage_ = Stage::Idle;
  over_.kind = Overlay::None;
  calm_ms_ = CALM_MS;
}

void Runner::begin_mask(int kind) {
  if (!kind) kind = 1 + (last_kind_ + int(rng_.below(Overlay::MASKS - (last_kind_ ? 1 : 0)))) % Overlay::MASKS;
  over_.kind = Overlay::Kind(kind);
  // The style guide's colors but for the last three, which are too dark, and yellow, which is close
  // to that of the texts. These are all about as bright, so an edge in another one doesn't flicker.
  auto pick = [&](int other) {
    int c;
    do c = rng_.range(color::Style0, color::Style8);
    while (c == color::Yellow || c == other || c == last_color_);
    return uint8_t(c);
  };
  const uint8_t c = over_.color = pick(-1);
  over_.edge = kind == Overlay::Tiles ? uint8_t(color::Dark) : pick(c);
  last_kind_ = uint8_t(kind), last_color_ = c;
  const bool cube = kind == Overlay::Cube;
  cover_ms_ = cube ? 700 : 520, full_ms_ = cube ? 200 : 60, uncover_ms_ = cube ? 700 : 560;
}

void Runner::begin_text() {
  int i = -1;  // which text, or -1 for one of the console's
  if (wanted_.lines) {
    over_.text = wanted_;
    wanted_.lines = 0;
    i = wanted_index_;
  } else {
    do i = int(rng_.below(TEXT_COUNT));
    while (i == last_text_ || (TEXTS[i].how == Text::NeedsScreen && !screen_));
    over_.text.set(TEXTS[i].text);
  }
  last_text_ = i;
  const auto how = i < 0 ? Text::Any : TEXTS[i].how;
  const uint32_t more = over_.text.lines - 1u;
  over_.kind = Overlay::Text;
  style_ = how == Text::Lines ? Style::Lines : Style(rng_.below(3));
  // One line of large letters scrolls instead. As several do, or the bars of the logo, light and
  // dark pass the same place too often.
  if (style_ == Style::Lines && !more) style_ = over_.text.line[0].logo ? Style::Slam : Style::Scroll;
  switch (style_) {
    case Style::Slam: cover_ms_ = 0, full_ms_ = 1200, uncover_ms_ = 300; break;
    case Style::Inverted: cover_ms_ = 0, full_ms_ = 1300, uncover_ms_ = 260; break;
    case Style::Scroll: cover_ms_ = 550, full_ms_ = 900, uncover_ms_ = 400; break;
    case Style::Lines: cover_ms_ = more * LINE_MS, full_ms_ = 1100, uncover_ms_ = 200 + more * 100; break;
  }
}

// A text that covers the canvas at once, while someone else has it: the first one, or the next.
void Runner::begin_cover() {
  if (target_ < 0) target_ = following();
  begin_text();
  style_ = Style::Slam, cover_ms_ = 0, full_ms_ = 1200, uncover_ms_ = 300;
  covered_ = true;
}

// Begins what is due, if anything.
void Runner::begin() {
  const bool alert = index_ == ALERT, over = last_ms_ - phase_start_ >= effect().duration_ms();
  if (target_ < 0) {
    if (alert && !over) return;
    if (due_ == Interruption::Due::Soon) return;
    if (due_ == Interruption::Due::Now) target_ = ALERT;
    else if (alert) target_ = following();
  }
  if (target_ == ALERT) {
    begin_mask(Overlay::Blinds);  // the slats are flaps, too
  } else if (lend_) {
    begin_cover();
    asked_text_ = false, asked_kind_ = 0;
  } else if (target_ >= 0) {
    if (asked_kind_ == Overlay::Text) begin_text();
    else begin_mask(asked_kind_);
    asked_kind_ = 0;
  } else if (asked_text_) {
    asked_text_ = false;
    begin_text();
  } else if (!hold_) {
    const uint32_t t = last_ms_ - phase_start_;
    if (count_ > 1 && over) {
      target_ = following();
      // About every second time, and rarely the same thing twice in a row.
      text_was_cover_ = rng_.below(4) < (text_was_cover_ ? 1 : 3);
      if (text_was_cover_) begin_text();
      else begin_mask(0);
    } else if (text_at_ && t >= text_at_) {
      text_at_ = 0;
      begin_text();
    } else {
      return;
    }
  } else {
    return;
  }
  stage_ = cover_ms_ ? Stage::Cover : Stage::Full;
  stage_ms_ = 0;
}

void Runner::step(uint32_t dt, uint32_t now_ms) {
  calm_ms_ -= dt < calm_ms_ ? dt : calm_ms_;
  if (stage_ == Stage::Idle) {
    if (!calm_ms_) begin();
  } else if (switches()) {
    // The last frame covered everything, so nobody sees how long this takes.
    start(target_, now_ms);
    stage_ = Stage::Uncover, stage_ms_ = 0;
  } else if (stage_ == Stage::Full && stage_ms_ >= full_ms_ && lent()) {
    begin_cover();
    stage_ms_ = 0;
  } else if (stage_ == Stage::Full && stage_ms_ >= full_ms_) {
    stage_ = Stage::Uncover, stage_ms_ = 0;
  } else {
    stage_ms_ += dt < 60 ? dt : 60;  // rather late than jumping
    if (stage_ == Stage::Cover && stage_ms_ >= cover_ms_) stage_ = Stage::Full, stage_ms_ = 0;
    if (stage_ == Stage::Uncover && stage_ms_ >= uncover_ms_) end();
  }
  if (stage_ != Stage::Idle) pose();
}

// Sets how over_ looks now.
void Runner::pose() {
  if (over_.kind == Overlay::Text) return pose_text(stage_ == Stage::Full ? cover_ms_ + stage_ms_ : stage_ms_);
  over_.leaving = stage_ == Stage::Uncover;
  over_.amount = uint16_t(stage_ == Stage::Full ? 256 : stage_ms_ * 256 / (over_.leaving ? uncover_ms_ : cover_ms_));
}

// t counts from the start, and again from 0 when it leaves.
void Runner::pose_text(uint32_t t) {
  const bool leaving = stage_ == Stage::Uncover;
  const bool inverted = style_ == Style::Inverted && !leaving && t < INVERT_MS;
  over_.ink = inverted ? uint8_t(Overlay::LOGO_YELLOW) : uint8_t(color::Black);
  over_.paper = inverted ? uint8_t(color::Black) : uint8_t(Overlay::LOGO_YELLOW);
  over_.top = 0, over_.height = H;
  for (Overlay::Band& b : over_.band) b = {0, W, 256};

  for (uint32_t i = 0; i < over_.text.lines; i++) {
    Overlay::Band& b = over_.band[i];
    if (style_ == Style::Lines) {
      const uint32_t from = i * (leaving ? 100 : LINE_MS);
      if (leaving) b.from = int16_t(t < from ? 0 : ease_in(t - from, 200, W));
      else if (t < from) b.to = 0;
      else b.zoom = slam(t - from);
    } else if (style_ == Style::Slam) {
      if (!leaving) b.zoom = slam(t);
      else if (i & 1) b.to = int16_t(W - ease_in(t, uncover_ms_, W));
      else b.from = int16_t(ease_in(t, uncover_ms_, W));
    }
  }
  if (style_ == Style::Scroll) {
    if (leaving) over_.top = int16_t(ease_in(t, uncover_ms_, H));
    else over_.top = int16_t(ease_out(t, cover_ms_, H) - H);
  } else if (style_ == Style::Inverted && leaving) {
    // Like an old television that is switched off.
    over_.height = int16_t(H - ease_out(t, uncover_ms_, H - 4));
    over_.top = int16_t((H - over_.height) / 2);
  }
}

// ------------------------------------------------------------------------------------------------

const Palette& Runner::frame(uint32_t now_ms, const WallTime& wall) {
  if (!count_ && !screen_) {
    pal_.reset();
    canvas_.fill(color::Dark);
    return pal_;
  }
  if (phase_ == Phase::Boot) {
    last_ms_ = now_ms;
    canvas_.fill(color::Dark);
    if (count_) {
      start(index_, now_ms);
    } else {
      open_screen_ = true;
      pal_.reset();
    }
  }

  const uint32_t passed = now_ms - last_ms_, dt = passed < 100 ? passed : 100;
  last_ms_ = now_ms;
  deaf_ms_ -= passed < deaf_ms_ ? passed : deaf_ms_;

  due_ = alert_ && count_ ? alert_->due(wall) : Interruption::Due::No;

  if (phase_ != Phase::Screen && open_screen_ && !lent()) {
    if (covered_) canvas_.fill(color::Dark);
    covered_ = false;
    deaf_ms_ = DEAF_MS;
    end();
    calm_ms_ = SCREEN_CALM_MS;
    open_screen_ = still_ = false;
    phase_ = Phase::Screen;
    phase_start_ = now_ms;
    target_ = -1, asked_kind_ = 0;
    if (index_ == ALERT) index_ = looped_;  // its memory is the screen's now
    arena_.reset();
    pal_.set_fixed();
    FrameCtx ctx{0, 0, rng_, arena_};
    screen_->open(ctx, canvas_, pal_, wall);
  }

  if (phase_ == Phase::Screen) {
    calm_ms_ -= dt < calm_ms_ ? dt : calm_ms_;
    FrameCtx ctx{now_ms - phase_start_, dt, rng_, arena_};
    const bool stay = screen_->frame(ctx, canvas_, pal_, wall);
    pal_.set_fixed();
    if (count_ && (!stay || target_ >= 0)) {
      if (target_ < 0) target_ = due_ == Interruption::Due::Now ? ALERT : following();
      phase_ = Phase::Play;
      still_ = true;
      deaf_ms_ = DEAF_MS;
    }
    return pal_;
  }

  step(dt, now_ms);
  if (still_) return pal_;
  if (stage_ == Stage::Full) {
    phase_start_ += passed;  // nobody sees the effect, so its time stands still
    return pal_;
  }
  const uint32_t t = now_ms - phase_start_;
  FrameCtx ctx{t, t < dt ? t : dt, rng_, arena_};
  effect().frame(ctx, canvas_, pal_);
  pal_.set_fixed();
  return pal_;
}
