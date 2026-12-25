// The effects, in the order they play. To add one, add a line to ALL_EFFECTS with the name that
// its file ends with: X(name) stands for `extern Effect& fx_name;` in src/effects/fx_name.cpp.
#include "core/effect.h"

#define ALL_EFFECTS(X) \
  X(logo) \
  X(solids) \
  X(scanner) \
  X(plasma) \
  X(tunnel) \
  X(blobs) \
  X(scroller) \
  X(rotozoom) \
  X(fire) \
  X(rings) \
  X(greetings) \
  X(voxel) \
  X(kefrens) \
  X(water)

#define DECLARE(name) extern Effect& fx_##name;
ALL_EFFECTS(DECLARE)

#define ENTRY(name) &fx_##name,
Effect* const EFFECTS[] = {ALL_EFFECTS(ENTRY)};
const int EFFECT_COUNT = sizeof(EFFECTS) / sizeof(EFFECTS[0]);
