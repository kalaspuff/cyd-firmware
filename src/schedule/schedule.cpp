#include "schedule.h"

namespace schedule {
namespace {

constexpr size_t kTrackSize = 3, kTalkSize = 18, kChecksumSize = 4;
constexpr uint8_t kNoTrack = 255;

uint16_t u16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
uint32_t u32(const uint8_t* p) { return u16(p) | uint32_t(u16(p + 2)) << 16; }

std::string_view text(const uint8_t* strings, uint16_t offset, uint8_t size) {
  return {reinterpret_cast<const char*>(strings) + offset, size};
}

// Well-formed UTF-8 (no overlong forms, no surrogates) without control characters.
bool valid_text(const uint8_t* p, size_t size) {
  size_t i = 0;
  while (i < size) {
    uint32_t c = p[i++];
    if (c < 0x80) {
      if (c < 0x20 || c == 0x7F) return false;
      continue;
    }
    int more = c >= 0xC2 && c <= 0xDF ? 1 : (c & 0xF0) == 0xE0 ? 2 : c >= 0xF0 && c <= 0xF4 ? 3 : 0;
    if (more == 0 || size - i < size_t(more)) return false;
    const uint32_t least = more == 1 ? 0xA0 : more == 2 ? 0x800 : 0x10000;  // 0x80 to 0x9F are controls
    c &= 0x3F >> more;
    for (; more > 0; more--, i++) {
      if ((p[i] & 0xC0) != 0x80) return false;
      c = c << 6 | (p[i] & 0x3F);
    }
    if (c < least || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) return false;
  }
  return true;
}

bool valid_language(const uint8_t* p) {
  const auto letter = [](uint8_t c) { return c >= 'a' && c <= 'z'; };
  return (p[0] == 0 && p[1] == 0) || (letter(p[0]) && letter(p[1]));
}

}  // namespace

const char* room_name(Room room) {
  static const char* const names[kRooms] = {"access", "distribute", "fork", "inspect", "modify"};
  return int(room) < kRooms ? names[int(room)] : "";
}

const char* error_name(Error error) {
  switch (error) {
    case Error::None: return "none";
    case Error::Size: return "wrong size";
    case Error::Magic: return "not a schedule";
    case Error::Version: return "unknown version";
    case Error::Checksum: return "wrong checksum";
    case Error::Layout: return "wrong layout";
    case Error::Text: return "invalid text";
    case Error::Talk: return "invalid talk";
    case Error::Order: return "talks out of order";
  }
  return "";
}

uint32_t crc32(const void* data, size_t size) {
  // Four bits at a time: 64 bytes of table, and quick enough for a file this small.
  static const uint32_t table[16] = {
      0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
      0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
  const uint8_t* p = static_cast<const uint8_t*>(data);
  uint32_t crc = 0xFFFFFFFF;
  for (size_t i = 0; i < size; i++) {
    crc ^= p[i];
    crc = crc >> 4 ^ table[crc & 15];
    crc = crc >> 4 ^ table[crc & 15];
  }
  return ~crc;
}

Error read_header(const void* data, Header& header) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  header = {};
  if (p[0] != '4' || p[1] != '0' || p[2] != 'C' || p[3] != '3') return Error::Magic;
  if (u16(p + 4) != kVersion) return Error::Version;
  const uint32_t size = u32(p + 8);
  if (size < kHeaderSize + kChecksumSize || size > kMaxFileSize) return Error::Size;
  header = {size, u32(p + 12)};
  return Error::None;
}

Error Schedule::open(const void* data, size_t size) {
  *this = Schedule();
  const uint8_t* p = static_cast<const uint8_t*>(data);
  if (p == nullptr || size < kHeaderSize + kChecksumSize || size > kMaxFileSize) return Error::Size;
  Header header;
  if (const Error e = read_header(data, header); e != Error::None) return e;
  if (header.size != size) return Error::Size;
  if (u32(p + size - kChecksumSize) != crc32(p, size - kChecksumSize)) return Error::Checksum;

  // The sections must fill the file exactly. The counts have 16 bits, so the sum can't overflow.
  const size_t talk_count = u16(p + 6), track_count = u16(p + 16), string_size = u16(p + 18);
  if (talk_count > size_t(kMaxTalks) || track_count > size_t(kMaxTracks)) return Error::Layout;
  const size_t strings_at = kHeaderSize + track_count * kTrackSize + talk_count * kTalkSize;
  if (strings_at + string_size + kChecksumSize != size) return Error::Layout;
  const uint8_t* const tracks = p + kHeaderSize;
  const uint8_t* const talks = tracks + track_count * kTrackSize;
  const uint8_t* const strings = p + strings_at;

  const auto valid = [&](size_t offset, size_t length) {
    return offset + length <= string_size && valid_text(strings + offset, length);
  };
  for (size_t i = 0; i < track_count; i++) {
    const uint8_t* t = tracks + i * kTrackSize;
    if (t[2] == 0 || !valid(u16(t), t[2])) return Error::Text;
  }

  uint16_t in_room[kRooms] = {};
  for (size_t i = 0; i < talk_count; i++) {
    const uint8_t* t = talks + i * kTalkSize;
    const uint32_t start = u32(t), end = u32(t + 4);
    if (start < kEventBegin || end > kEventEnd || start >= end || end - start > kMaxDuration) return Error::Talk;
    if (t[12] == 0 || !valid(u16(t + 8), t[12]) || !valid(u16(t + 10), t[13])) return Error::Text;
    if (t[14] >= kRooms || (t[15] != kNoTrack && t[15] >= track_count) || !valid_language(t + 16)) return Error::Talk;
    if (i > 0) {
      const uint8_t* before = t - kTalkSize;
      if (t[14] < before[14]) return Error::Order;
      if (t[14] == before[14] && (start < u32(before) || (start == u32(before) && end < u32(before + 4)))) return Error::Order;
    }
    in_room[t[14]]++;
  }

  for (int r = 0; r < kRooms; r++) first_[r + 1] = uint16_t(first_[r] + in_room[r]);
  talks_ = talks;
  tracks_ = tracks;
  strings_ = strings;
  updated_ = header.updated;
  return Error::None;
}

int Schedule::count(Room room) const {
  return int(room) < kRooms ? first_[int(room) + 1] - first_[int(room)] : 0;
}

Talk Schedule::talk(Room room, int index) const {
  Talk talk;
  if (index < 0 || index >= count(room)) return talk;
  const uint8_t* t = talks_ + size_t(first_[int(room)] + index) * kTalkSize;
  talk.start = u32(t);
  talk.end = u32(t + 4);
  talk.title = text(strings_, u16(t + 8), t[12]);
  talk.speakers = text(strings_, u16(t + 10), t[13]);
  if (t[16] != 0) talk.language = {reinterpret_cast<const char*>(t + 16), 2};
  if (t[15] != kNoTrack) {
    const uint8_t* track = tracks_ + t[15] * kTrackSize;
    talk.track = text(strings_, u16(track), track[2]);
  }
  talk.room = room;
  return talk;
}

NowNext Schedule::at(Room room, uint32_t now) const {
  NowNext result;
  const int talks = count(room);
  if (talks == 0) return result;
  const uint8_t* t = talks_ + size_t(first_[int(room)]) * kTalkSize;
  int started = 0;
  for (; started < talks && u32(t) <= now; started++, t += kTalkSize) {
    if (now < u32(t + 4)) result.now = started;
  }
  if (started < talks) result.next = started;
  result.phase = result.now >= 0 ? Phase::Running
                 : started == 0  ? Phase::Before
                 : result.next >= 0 ? Phase::Gap
                                    : Phase::Over;
  return result;
}

bool Schedule::over(uint32_t now) const {
  for (int i = 0; i < count(); i++) {
    if (now < u32(talks_ + size_t(i) * kTalkSize + 4)) return false;
  }
  return count() > 0;
}

HamburgTime hamburg_time(uint32_t unix_time) {
  const uint32_t local = unix_time + 3600;
  HamburgTime t;
  t.hour = int(local / 3600 % 24);
  t.minute = int(local / 60 % 60);
  t.second = int(local % 60);
  // Days since 1970 to month and day (Howard Hinnant's civil_from_days, for years starting in March).
  const uint32_t z = local / 86400 + 719468, day_of_era = z % 146097;
  const uint32_t year = (day_of_era - day_of_era / 1460 + day_of_era / 36524 - day_of_era / 146096) / 365;
  const uint32_t day_of_year = day_of_era - (365 * year + year / 4 - year / 100);
  const uint32_t m = (5 * day_of_year + 2) / 153;
  t.day = int(day_of_year - (153 * m + 2) / 5 + 1);
  t.month = int(m < 10 ? m + 3 : m - 9);
  constexpr uint32_t kDayOne = kEventBegin + 6 * 3600;
  t.congress_day = unix_time < kDayOne || unix_time >= kEventEnd ? 0 : int((unix_time - kDayOne) / 86400) + 1;
  return t;
}

}  // namespace schedule
