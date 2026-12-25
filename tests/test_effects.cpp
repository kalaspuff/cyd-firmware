// Runs every registered effect and holds it to the drawing contract.
#include <cstring>
#include <string>
#include <vector>

#include "check.h"
#include "core/runner.h"

namespace {

std::vector<uint8_t> pixels(size_t(W) * H);
std::vector<uint8_t> before;
int asked = -1;  // the last row that an effect which races the beam asked for
const char* running = "";

void fail(const std::string& what) {
  printf("%s: %s\n", running, what.c_str());
  check_failures++;
}

// Rows from this one on must be as they were: the display still needs them.
void wait_row(int y) {
  if (y < asked) fail("asks for row " + std::to_string(y) + " after " + std::to_string(asked));
  if (y >= H) return fail("asks for a row below the canvas");
  const size_t from = size_t(asked + 1) * W;
  if (y > asked && memcmp(&pixels[from], &before[from], pixels.size() - from)) fail("writes a row before asking for it");
  asked = y;
}

void run(Effect& effect) {
  running = effect.name();
  std::vector<uint64_t> memory(ARENA_BYTES / 8);
  Arena arena(memory.data(), ARENA_BYTES);
  Rng rng(1);
  Canvas canvas{pixels.data()};
  Palette pal;
  pal.reset();
  Palette fixed = pal;
  memset(pixels.data(), color::Pink, pixels.size());

  // Twice: an effect must start well after it has played before, too. The last frames are late.
  for (int round = 0; round < 2; round++) {
    arena.reset();
    FrameCtx start{0, 0, rng, arena};
    effect.start(start, canvas, pal);
    if (arena.overflowed) return fail("asks for more than the arena holds");
    uint32_t t = 0;
    for (int i = 0; i < 150; i++) {
      const uint32_t dt = i < 100 ? 40 : 400;
      t += dt;
      FrameCtx ctx{t, dt > 100 ? 100 : dt, rng, arena};
      if (effect.races_beam()) {
        before = pixels;
        asked = -1;
        canvas.wait_row = wait_row;
      }
      effect.frame(ctx, canvas, pal);
      if (effect.races_beam()) {
        const size_t from = size_t(asked + 1) * W;
        if (from < pixels.size() && memcmp(&pixels[from], &before[from], pixels.size() - from)) fail("writes a row before asking for it");
        canvas.wait_row = nullptr;
      }
      if (check_failures) return;
    }
    if (arena.overflowed) return fail("asks for more than the arena holds");
  }
  if (memcmp(pal.rgb565, fixed.rgb565, 32)) fail("changes the fixed colors, 0 to 15");
  arena.reset();
}

}  // namespace

int main() {
  CHECK(EFFECT_COUNT > 0);
  for (int i = 0; i < EFFECT_COUNT; i++) {
    run(*EFFECTS[i]);
    for (int k = 0; k < i; k++)
      if (!strcmp(EFFECTS[i]->name(), EFFECTS[k]->name())) fail("two effects have this name");
  }
  return check_result();
}
