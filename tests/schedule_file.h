// Writes schedule files for the tests: valid ones, unless a test puts something wrong into them.
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "../src/schedule/schedule.h"

inline int failures = 0;

#define CHECK(condition)                                                  \
  do {                                                                    \
    if (!(condition)) {                                                   \
      std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); \
      failures++;                                                         \
    }                                                                     \
  } while (0)

using Bytes = std::vector<uint8_t>;

inline void put16(Bytes& b, uint32_t v) {
  b.push_back(uint8_t(v));
  b.push_back(uint8_t(v >> 8));
}
inline void put32(Bytes& b, uint32_t v) {
  put16(b, v & 0xFFFF);
  put16(b, v >> 16);
}

// Makes the size and the checksum right again, so that a change gets past them.
inline void seal(Bytes& b) {
  if (b.size() < 24) return;
  for (int i = 0; i < 4; i++) b[8 + i] = uint8_t(b.size() >> 8 * i);
  const uint32_t crc = schedule::crc32(b.data(), b.size() - 4);
  for (int i = 0; i < 4; i++) b[b.size() - 4 + i] = uint8_t(crc >> 8 * i);
}

struct TestTalk {
  int room;
  uint32_t start, end;
  std::string title, speakers = "Ada, Grace", language = "en";
  int track = 0;
};

inline Bytes schedule_file(const std::vector<TestTalk>& talks, const std::string& track = "Science") {
  std::string strings = track;
  Bytes b = {'4', '0', 'C', '3', 1, 0};
  put16(b, uint32_t(talks.size()));
  put32(b, 0);
  put32(b, 1234567890);
  put16(b, 1);
  const size_t string_size_at = b.size();
  put16(b, 0);
  put16(b, 0);
  b.push_back(uint8_t(track.size()));
  for (const TestTalk& t : talks) {
    put32(b, t.start);
    put32(b, t.end);
    put16(b, uint32_t(strings.size()));
    put16(b, uint32_t(strings.size() + t.title.size()));
    strings += t.title + t.speakers;
    b.push_back(uint8_t(t.title.size()));
    b.push_back(uint8_t(t.speakers.size()));
    b.push_back(uint8_t(t.room));
    b.push_back(uint8_t(t.track));
    b.push_back(t.language.empty() ? 0 : uint8_t(t.language[0]));
    b.push_back(t.language.empty() ? 0 : uint8_t(t.language[1]));
  }
  b[string_size_at] = uint8_t(strings.size());
  b[string_size_at + 1] = uint8_t(strings.size() >> 8);
  b.insert(b.end(), strings.begin(), strings.end());
  put32(b, 0);
  seal(b);
  return b;
}
