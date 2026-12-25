#include "core/screen.h"
#include "ui/talks.h"

Screen* tap_screen() {
  static TalksScreen talks;
  return &talks;
}
