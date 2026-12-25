// The effects. The first one plays when the device starts, and the runner shuffles the others
// (see Group in core/effect.h). To add one, add a line to ALL_EFFECTS with the name that its file
// ends with: X(name) stands for `extern Effect& fx_name;` in src/effects/fx_name.cpp.
#include "core/effect.h"

#define ALL_EFFECTS(X) \
  X(logo) \
  X(scanner) \
  X(tunnel) \
  X(rocket) \
  X(plasma) \
  X(crowd) \
  X(solids) \
  X(blinkenlights) \
  X(scroller) \
  X(lines) \
  X(blobs) \
  X(rotozoom) \
  X(fire) \
  X(rings) \
  X(greetings) \
  X(voxel) \
  X(kefrens) \
  X(water) \
  X(warp) \
  X(citizen3d) \
  X(btx) \
  X(julia) \
  X(corner) \
  X(balls) \
  X(blocks) \
  X(knot) \
  X(twister) \
  X(life) \
  X(sand) \
  X(maze) \
  X(city)

#define DECLARE(name) extern Effect& fx_##name;
ALL_EFFECTS(DECLARE)

#define ENTRY(name) &fx_##name,
Effect* const EFFECTS[] = {ALL_EFFECTS(ENTRY)};
const int EFFECT_COUNT = sizeof(EFFECTS) / sizeof(EFFECTS[0]);
