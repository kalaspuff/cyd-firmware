// The talks of the five halls, read straight from a schedule file in memory or flash.
//
//   schedule::Schedule s;
//   if (s.open(schedule::kBuiltIn, schedule::kBuiltInSize) == schedule::Error::None) {
//     auto a = s.at(schedule::Room::Fork, now);          // now: Unix time
//     if (a.now >= 0) show(s.talk(schedule::Room::Fork, a.now));
//     for (int i = a.next; i >= 0 && i < s.count(schedule::Room::Fork); i++) list(s.talk(...));
//   }
//
// The file holds the talks in English and a few chosen others (LANGUAGE and ALSO in
// tools/schedule/build.py). So a hall without a talk here isn't necessarily empty.
//
// Nothing is copied or allocated: the bytes must stay in place and unchanged for as long as the
// Schedule and the texts it returned are used. open() treats them as hostile, and checks
// everything, so the queries can't fail afterwards. They may lie at any alignment.
//
// The file (version 1, little-endian, written by tools/schedule/build.py):
//
//   header   20 bytes: "40C3", u16 version, u16 talks, u32 file size, u32 updated (Unix time
//            at which the talks last changed), u16 tracks, u16 string bytes
//   tracks    3 bytes each: u16 name offset, u8 name bytes
//   talks    18 bytes each, sorted by room, start and end: u32 start, u32 end (Unix time),
//            u16 title offset, u16 speakers offset, u8 title bytes, u8 speakers bytes, u8 room,
//            u8 track (255: none), 2 letters of language ("en"; two zero bytes: none)
//   strings  UTF-8 without terminators; the offsets above count from here
//   u32      CRC-32 (zlib's) of everything before it
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace schedule {

constexpr uint16_t kVersion = 1;
constexpr size_t kMaxFileSize = 60 * 1024;  // larger files are refused: a buffer of this fits them all
constexpr int kMaxTalks = 1000;
constexpr int kMaxTracks = 32;
constexpr size_t kMaxText = 255;                // bytes of a title, a track or all speakers of a talk
constexpr uint32_t kEventBegin = 1798326000;    // 2026-12-27 00:00 in Hamburg: no talk starts before
constexpr uint32_t kEventEnd = 1798693200;      // 2026-12-31 06:00 in Hamburg: no talk ends after
constexpr uint32_t kMaxDuration = 12 * 3600;

enum class Room : uint8_t { Access, Distribute, Fork, Inspect, Modify };
constexpr int kRooms = 5;
const char* room_name(Room room);  // "access"

enum class Error : uint8_t { None, Size, Magic, Version, Checksum, Layout, Text, Talk, Order };
const char* error_name(Error error);

struct Talk {
  uint32_t start = 0, end = 0;  // Unix time; it runs from start up to, but not including, end
  std::string_view title;       // never empty; valid UTF-8 without control characters, like all texts
  std::string_view speakers;    // "Ada, Grace"; may be empty
  std::string_view language;    // "de", "en"; may be empty
  std::string_view track;       // "Science"; may be empty
  Room room = Room::Access;
};

enum class Phase : uint8_t {
  Before,   // the room's first talk is yet to start (also when it has no talks at all: next is -1)
  Running,  // a talk is running
  Gap,      // none of the file's talks is running, but there is a next one
  Over,     // the last talk has ended: "that's it, see you next year"
};

// What a room shows at some time, as indices for talk(room, index).
struct NowNext {
  Phase phase = Phase::Before;
  int now = -1;   // the running talk, or -1; if talks overlap, the one that started last
  int next = -1;  // the first talk that starts later, or -1; the ones after follow it, up to count(room)
};

class Schedule {
 public:
  // Checks the whole file. On an error the schedule is empty: no room has talks.
  Error open(const void* data, size_t size);

  int count() const { return first_[kRooms]; }
  int count(Room room) const;
  Talk talk(Room room, int index) const;  // sorted by start; an index out of range gives an empty Talk
  NowNext at(Room room, uint32_t now) const;

  bool over(uint32_t now) const;  // every talk in every room has ended, and there were some

  // When the talks last changed: of two files, the one with the later time is the newer.
  uint32_t updated() const { return updated_; }

 private:
  const uint8_t* talks_ = nullptr;
  const uint8_t* tracks_ = nullptr;
  const uint8_t* strings_ = nullptr;
  uint32_t updated_ = 0;
  uint16_t first_[kRooms + 1] = {};  // first_[r] to first_[r + 1]: the talks of room r
};

// A time as the clocks in Hamburg show it during the event (UTC+1, there's no change to summer time).
struct HamburgTime {
  int month, day, hour, minute, second;
  int congress_day;  // 1 to 4; like in the Fahrplan, a day lasts until 6:00. 0 before and after
};
HamburgTime hamburg_time(uint32_t unix_time);

// What the first kHeaderSize bytes of a file say, before the rest is there: only open() checks that it's true.
constexpr size_t kHeaderSize = 20;
struct Header {
  uint32_t size = 0, updated = 0;
};
Error read_header(const void* data, Header& header);

uint32_t crc32(const void* data, size_t size);

}  // namespace schedule
