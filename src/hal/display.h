// The ILI9341: a task on core 0 turns the canvas into RGB565 a strip at a time, and DMA sends it.
#pragma once
#include <cstdint>

#include "core/canvas.h"
#include "core/palette.h"

// How the panel is mounted and wired. Any task may change it; the next frame follows.
struct PanelMode {
  bool flipped, inverted, rgb;
};

bool display_begin(const PanelMode& mode);  // false when there is no memory for the strips
void display_set_mode(const PanelMode& mode);
void display_set_light(int percent);

// Starts to send the canvas with this palette, which it copies. Waits until the previous frame no
// longer needs the canvas. Call it and display_wait_row() from one task only.
void display_send(const uint8_t* canvas, const Palette& palette);

// Returns once row y of the canvas is no longer needed for the frame on its way to the display.
void display_wait_row(int y);
uint32_t display_waited_us();  // how long the two above waited, in all
