// Truncated, corrupted and random schedule files: the reader must refuse them or answer sensibly,
// and never read outside of them. Build it with -fsanitize=address,undefined, which sees that.
#include <cstdlib>
#include <cstring>
#include <memory>

#include "../src/schedule/schedule_data.h"
#include "schedule_file.h"

using namespace schedule;

namespace {

uint32_t state = 40;
uint32_t rnd(uint32_t below) {
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return state % below;
}

volatile uint32_t sink;
int opened = 0, refused = 0;

void touch(std::string_view text) {
  CHECK(text.size() <= kMaxText);
  uint32_t sum = 0;
  for (char c : text) sum += uint8_t(c);
  sink = sink + sum;
}

// Opens the bytes in a block of exactly their size, so that the sanitizer sees any step outside,
// and at an odd address every other time. What opens must then answer everything.
void check(const Bytes& b) {
  static bool odd = false;
  odd = !odd;
  std::unique_ptr<uint8_t[]> block(new uint8_t[b.size() + odd]);
  uint8_t* const data = block.get() + odd;
  if (!b.empty()) std::memcpy(data, b.data(), b.size());
  Schedule s;
  if (s.open(data, b.size()) != Error::None) {
    refused++;
    CHECK(s.count() == 0 && s.at(Room::Access, kEventBegin).next == -1);
    return;
  }
  opened++;
  int talks = 0;
  for (int r = 0; r < kRooms; r++) {
    const Room room = Room(r);
    const int n = s.count(room);
    talks += n;
    for (int i = -1; i <= n; i++) {
      const Talk t = s.talk(room, i);
      touch(t.title), touch(t.speakers), touch(t.language), touch(t.track);
      if (i >= 0 && i < n) CHECK(!t.title.empty() && t.start < t.end && t.start >= kEventBegin && t.end <= kEventEnd);
    }
    for (int i = 0; i < 20; i++) {
      const uint32_t now = i == 0 ? 0 : i == 1 ? 0xFFFFFFFF : kEventBegin + rnd(kEventEnd - kEventBegin);
      const NowNext a = s.at(room, now);
      CHECK(a.now >= -1 && a.now < n && a.next >= -1 && a.next < n);
      CHECK((a.phase == Phase::Running) == (a.now >= 0));
      if (a.now >= 0) CHECK(s.talk(room, a.now).start <= now && now < s.talk(room, a.now).end);
      if (a.next >= 0) CHECK(s.talk(room, a.next).start > now);
      if (a.next > 0) CHECK(s.talk(room, a.next - 1).start <= now);
    }
  }
  CHECK(talks == s.count());
}

void fuzz(const Bytes& file, int rounds, size_t truncate_step) {
  check(file);
  for (size_t size = 0; size < file.size(); size += truncate_step) {
    Bytes b(file.begin(), file.begin() + long(size));
    check(b);
    seal(b);  // and with a size and a checksum that claim it is whole
    check(b);
  }
  for (int i = 0; i < rounds; i++) {
    Bytes b = file;
    for (uint32_t n = 1 + rnd(4); n > 0; n--) {
      // Half of the changes go to the header, the tracks and the first talks.
      const size_t at = rnd(2) ? rnd(uint32_t(b.size())) : rnd(uint32_t(b.size() < 100 ? b.size() : 100));
      static const uint8_t extremes[] = {0, 1, 0x7F, 0x80, 0xFF};
      switch (rnd(5)) {
        case 0: b[at] ^= uint8_t(1u << rnd(8)); break;
        case 1: b[at] = extremes[rnd(5)]; break;
        case 2: b[at] = uint8_t(b[at] + rnd(5) - 2); break;
        case 3: b.erase(b.begin() + long(at), b.begin() + long(at + rnd(uint32_t(b.size() - at < 40 ? b.size() - at : 40)))); break;
        case 4: b.insert(b.begin() + long(at), rnd(40), uint8_t(rnd(256))); break;
      }
    }
    if (rnd(8)) seal(b);  // mostly get past the checksum, to the checks behind it
    check(b);
  }
}

}  // namespace

int main() {
  const Bytes built_in(kBuiltIn, kBuiltIn + kBuiltInSize);
  const uint32_t t = kEventBegin + 12 * 3600;
  const Bytes small = schedule_file({{0, t, t + 1800, "Eins"}, {0, t + 1800, t + 3600, "Zwei – ä"}, {4, t, t + 60, "Drei", "", "", 255}});
  fuzz(small, 200000, 1);
  fuzz(built_in, 3000, 37);
  fuzz(schedule_file({}), 20000, 1);

  // A header that is right, and noise behind it.
  for (int i = 0; i < 20000; i++) {
    Bytes b(24 + rnd(300));
    for (uint8_t& x : b) x = uint8_t(rnd(256));
    const uint32_t talks = rnd(8), tracks = rnd(4);
    const uint32_t rest = uint32_t(b.size()) - 24, fixed = tracks * 3 + talks * 18;
    const uint8_t header[] = {'4', '0', 'C', '3', 1, 0, uint8_t(talks), 0, 0, 0, 0, 0, 0, 0, 0, 0, uint8_t(tracks), 0};
    std::memcpy(b.data(), header, sizeof header);
    const uint32_t strings = rest > fixed ? rest - fixed : 0;
    b[18] = uint8_t(strings), b[19] = uint8_t(strings >> 8);
    seal(b);
    check(b);
  }

  // Without files that open, the queries would go untested, and without refused ones, the checks.
  CHECK(opened > 1000 && refused > 1000);
  std::printf("schedule fuzz: %d files opened, %d refused, %d checks failed\n", opened, refused, failures);
  return failures ? 1 : 0;
}
