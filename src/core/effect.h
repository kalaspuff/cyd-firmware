// What an effect is. src/effects/fx_rings.cpp is an example.
#pragma once
#include <cstdint>

#include "core/arena.h"
#include "core/canvas.h"
#include "core/palette.h"
#include "core/rng.h"

struct FrameCtx {
  uint32_t t_ms;   // since the effect started: 0 in start()
  uint32_t dt_ms;  // since the previous frame, at most 100
  Rng& rng;
  Arena& arena;  // 40 KB, reset before start()
};

// What an effect looks like. Two of the same group don't follow each other in the loop.
enum class Group : uint8_t { None, Flight, Text, Citizens, Solids, Pattern, Count };

struct Effect {
  virtual const char* name() const = 0;
  // The canvas holds what was there before, and the palette only the fixed colors.
  virtual void start(FrameCtx&, Canvas&, Palette&) = 0;
  // Motion follows t_ms, never the frame count. The canvas holds the previous frame.
  virtual void frame(FrameCtx&, Canvas&, Palette&) = 0;

  // How long the effect stays in the loop.
  virtual uint32_t duration_ms() const { return 20000; }

  virtual Group group() const { return Group::None; }

  // Return true for about twice the frame rate, when frame() writes each row only after it asked
  // for that row with canvas.row(y), and asks for them from top to bottom. Then the next frame is
  // drawn while the previous one is still being sent, right behind it. The drawing primitives
  // don't wait for a row by themselves: call canvas.row() with the last row they touch first.
  virtual bool races_beam() const { return false; }

 protected:
  ~Effect() = default;  // effects are static, nobody deletes one
};

// The effects, the one that plays first at the start: from src/effects/registry.cpp.
extern Effect* const EFFECTS[];
extern const int EFFECT_COUNT;
