#pragma once
#include <cstdint>
#include <string>
#include <vector>

// An RGB picture, 3 bytes per pixel.
struct Image {
  int w, h;
  std::vector<uint8_t> rgb;
  Image(int width, int height) : w(width), h(height), rgb(size_t(width) * size_t(height) * 3) {}
};

bool write_png(const std::string& path, const Image& image);
