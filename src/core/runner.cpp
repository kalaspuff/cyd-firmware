#include "core/runner.h"

#include <cstring>

namespace {
constexpr uint32_t COVER_MS = 480;
constexpr uint32_t FADE_IN_MS = 400;
constexpr int TILE = 40;
}  // namespace

const char* Runner::playing() const {
  if (phase_ == Phase::Screen) return "screen";
  return count_ ? effects_[index_]->name() : "none";
}

bool Runner::races_beam() const {
  if (!count_ || phase_ != Phase::Play || open_screen_ || target_ >= 0) return false;
  // The frame that ends the effect freezes it instead, so it draws nothing that would need to wait.
  return effects_[index_]->races_beam();
}

void Runner::tap(int x, int y) {
  if (phase_ == Phase::Screen) screen_->tap(x, y);
  else if (screen_) open_screen_ = true;
  else next();
}

void Runner::next() {
  if (count_ && target_ < 0) target_ = (index_ + 1) % count_;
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

void Runner::start(int index, uint32_t now_ms) {
  index_ = index;
  phase_ = Phase::Play;
  phase_start_ = last_ms_ = now_ms;
  target_ = -1;
  fading_in_ = true;
  arena_.reset();
  pal_.reset();
  FrameCtx ctx{0, 0, rng_, arena_};
  effects_[index_]->start(ctx, canvas_, pal_);
}

// Transitions first cover the old picture, which stands still, with one of the fixed colors, and
// then fade the palette from that color to the new effect's. So neither needs a second canvas, and
// effects that feed on their previous frame never see a transition's pixels.
void Runner::cover(int amount) {  // 0 to 256
  if (cover_kind_ == 0) {
    // Tiles grow from the top left to the bottom right.
    for (int ty = 0; ty < H / TILE; ty++) {
      for (int tx = 0; tx < W / TILE; tx++) {
        const int size = (amount * 3 - (tx + ty) * 512 / (W / TILE + H / TILE - 2)) * TILE / 256;
        if (size <= 0) continue;
        const int s = size < TILE ? size : TILE;
        canvas_.rect(tx * TILE + (TILE - s) / 2, ty * TILE + (TILE - s) / 2, s, s, cover_color_);
      }
    }
  } else {
    // Blinds close from alternating sides.
    const int len = W * amount / 256;
    for (int i = 0; i < 8; i++) canvas_.rect(i & 1 ? W - len : 0, i * H / 8, len, H / 8, cover_color_);
  }
}

void Runner::leave(int index) {
  target_ = index;
  phase_ = Phase::Cover;
  phase_start_ = last_ms_;
  out_.set_fixed();  // in case it was still fading in
  cover_kind_ = uint8_t(rng_.below(2));
  cover_color_ = uint8_t(color::Style0 + rng_.below(9));  // the last three are too dark
}

const Palette& Runner::frame(uint32_t now_ms, const WallTime& wall) {
  if (!count_ && !screen_) {
    pal_.reset();
    canvas_.fill(color::Dark);
    return pal_;
  }
  if (phase_ == Phase::Boot) {
    if (count_) {
      canvas_.fill(color::Dark);
      start(index_, now_ms);
    } else {
      open_screen_ = true;
      pal_.reset();
      canvas_.fill(color::Dark);
    }
  }

  uint32_t dt = now_ms - last_ms_;
  if (dt > 100) dt = 100;
  last_ms_ = now_ms;

  if (phase_ != Phase::Screen && open_screen_) {
    open_screen_ = false;
    phase_ = Phase::Screen;
    phase_start_ = now_ms;
    target_ = -1;
    arena_.reset();
    pal_.set_fixed();
    FrameCtx ctx{0, 0, rng_, arena_};
    screen_->open(ctx, canvas_, pal_, wall);
  }

  if (phase_ == Phase::Screen) {
    FrameCtx ctx{now_ms - phase_start_, dt, rng_, arena_};
    const bool stay = screen_->frame(ctx, canvas_, pal_, wall);
    pal_.set_fixed();
    if (count_ && target_ >= 0) leave(target_);
    else if (!stay && count_) leave((index_ + 1) % count_);
    return pal_;
  }

  if (phase_ == Phase::Play) {
    if (target_ < 0 && !hold_ && count_ > 1 && now_ms - phase_start_ >= effects_[index_]->duration_ms())
      target_ = (index_ + 1) % count_;
    if (target_ >= 0) leave(target_);
  }

  if (phase_ == Phase::Cover) {
    const uint32_t t = now_ms - phase_start_;
    if (t < COVER_MS) {
      cover(int(t * 256 / COVER_MS));
      return fading_in_ ? out_ : pal_;
    }
    canvas_.fill(cover_color_);
    start(target_, now_ms);
    dt = 0;
  }

  FrameCtx ctx{now_ms - phase_start_, dt, rng_, arena_};
  effects_[index_]->frame(ctx, canvas_, pal_);
  pal_.set_fixed();
  fading_in_ = ctx.t_ms < FADE_IN_MS;
  if (!fading_in_) return pal_;
  out_.blend(pal_, FIXED_RGB[cover_color_], int(256 - ctx.t_ms * 256 / FADE_IN_MS));
  return out_;
}
