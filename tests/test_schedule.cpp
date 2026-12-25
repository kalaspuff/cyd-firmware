// The schedule's reader and its now and next queries. With --at "28 14:20" it prints what all
// five halls show at that time in December instead (--at "28 14:20" FILE: from another file).
#include <cstring>
#include <fstream>
#include <iterator>

#include "../src/schedule/schedule_data.h"
#include "schedule_file.h"

using namespace schedule;

namespace {

// A time in Hamburg on a day of December 2026.
constexpr uint32_t at(int day, int hour, int minute) {
  return uint32_t(int64_t(kEventBegin) + (day - 27) * 86400 + hour * 3600 + minute * 60);
}

Bytes read_file(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

std::string repository() {
  const std::string file = __FILE__;
  const size_t slash = file.find_last_of('/');
  return (slash == std::string::npos ? "." : file.substr(0, slash)) + "/../";
}

Error open_error(const Bytes& b) {
  Schedule s;
  const Error error = s.open(b.data(), b.size());
  CHECK((error == Error::None) == (s.count() > 0));
  return error;
}

bool is(const NowNext& a, Phase phase, int now, int next) { return a.phase == phase && a.now == now && a.next == next; }

void test_queries() {
  const Room room = Room::Fork;
  const Bytes file = schedule_file({
      {0, at(27, 11, 0), at(27, 11, 30), "Elsewhere"},
      {2, at(27, 12, 0), at(27, 12, 40), "First"},
      {2, at(27, 12, 40), at(27, 13, 0), "Back to back"},
      {2, at(27, 14, 0), at(27, 16, 0), "Long"},
      {2, at(27, 14, 30), at(27, 15, 0), "Inside the long one"},
      {2, at(27, 23, 30), at(28, 0, 30), "Past midnight"},
      {2, at(28, 11, 0), at(28, 12, 0), "Last"},
  });
  Schedule s;
  CHECK(s.open(file.data(), file.size()) == Error::None);
  CHECK(s.count() == 7 && s.count(room) == 6 && s.count(Room::Access) == 1 && s.count(Room::Modify) == 0);
  CHECK(s.updated() == 1234567890);

  // Before the first talk, also long before the event and with a clock that isn't set.
  CHECK(is(s.at(room, 0), Phase::Before, -1, 0));
  CHECK(is(s.at(room, at(27, 12, 0) - 1), Phase::Before, -1, 0));
  // A talk runs from its first second up to, but not including, its end.
  CHECK(is(s.at(room, at(27, 12, 0)), Phase::Running, 0, 1));
  CHECK(is(s.at(room, at(27, 12, 40) - 1), Phase::Running, 0, 1));
  CHECK(is(s.at(room, at(27, 12, 40)), Phase::Running, 1, 2));
  // A gap.
  CHECK(is(s.at(room, at(27, 13, 0)), Phase::Gap, -1, 2));
  CHECK(is(s.at(room, at(27, 14, 0) - 1), Phase::Gap, -1, 2));
  // Overlaps: the talk that started last, and the longer one again once that has ended.
  CHECK(is(s.at(room, at(27, 14, 0)), Phase::Running, 2, 3));
  CHECK(is(s.at(room, at(27, 14, 30)), Phase::Running, 3, 4));
  CHECK(is(s.at(room, at(27, 15, 0)), Phase::Running, 2, 4));
  // Past midnight, and the night after it.
  CHECK(is(s.at(room, at(27, 23, 59)), Phase::Running, 4, 5));
  CHECK(is(s.at(room, at(28, 0, 29)), Phase::Running, 4, 5));
  CHECK(is(s.at(room, at(28, 0, 30)), Phase::Gap, -1, 5));
  // The last talk, and after it.
  CHECK(is(s.at(room, at(28, 11, 59)), Phase::Running, 5, -1));
  CHECK(!s.over(at(28, 12, 0) - 1));
  CHECK(is(s.at(room, at(28, 12, 0)), Phase::Over, -1, -1));
  CHECK(is(s.at(room, 0xFFFFFFFF), Phase::Over, -1, -1));
  CHECK(s.over(at(28, 12, 0)));
  // One room is over before the others are.
  CHECK(is(s.at(Room::Access, at(27, 12, 0)), Phase::Over, -1, -1) && !s.over(at(27, 12, 0)));
  // A room without talks, and one that doesn't exist.
  CHECK(is(s.at(Room::Modify, at(27, 12, 0)), Phase::Before, -1, -1));
  CHECK(is(s.at(Room(9), at(27, 12, 0)), Phase::Before, -1, -1) && s.count(Room(9)) == 0 && room_name(Room(9))[0] == 0);

  const Talk t = s.talk(room, 1);
  CHECK(t.title == "Back to back" && t.speakers == "Ada, Grace" && t.language == "en" && t.track == "Science");
  CHECK(t.room == room && t.start == at(27, 12, 40) && t.end == at(27, 13, 0));
  CHECK(s.talk(room, -1).title.empty() && s.talk(room, 6).title.empty());

  // A failed open() leaves an empty schedule, not the one from before.
  CHECK(s.open(file.data(), file.size() - 1) == Error::Size);
  CHECK(s.count() == 0 && s.talk(room, 0).title.empty() && !s.over(0xFFFFFFFF));
  CHECK(is(s.at(room, at(27, 12, 0)), Phase::Before, -1, -1));
}

void test_open() {
  const uint32_t a = at(27, 12, 0), b = at(27, 13, 0);
  const TestTalk good = {1, a, b, "Grüße – „fünf“ €"};
  const Bytes file = schedule_file({good});
  CHECK(open_error(file) == Error::None);
  CHECK(open_error(schedule_file({{1, a, b, "No more", "", "", 255}})) == Error::None);
  CHECK(open_error(schedule_file({good}, std::string(255, 'x'))) == Error::None);

  Schedule s;
  CHECK(s.open(nullptr, 100) == Error::Size && s.open(file.data(), 0) == Error::Size);
  CHECK(open_error(Bytes(kMaxFileSize + 1)) == Error::Size);
  Bytes c = file;
  c[0] = 'X';
  CHECK(open_error(c) == Error::Magic);
  c = file, c[4] = 2;
  CHECK(open_error(c) == Error::Version);
  c = file, c[8]++;
  CHECK(open_error(c) == Error::Size);
  c = file, c[30] ^= 1;
  CHECK(open_error(c) == Error::Checksum);
  c = file, c.push_back(0), seal(c);
  CHECK(open_error(c) == Error::Layout);
  c = file, c[6]++, seal(c);
  CHECK(open_error(c) == Error::Layout);
  c = file, c[21] = 0xFF, seal(c);  // the track's name far outside
  CHECK(open_error(c) == Error::Text);
  c = file, c[23 + 12]++, seal(c);  // a longer title is fine while it stays inside
  CHECK(open_error(c) == Error::None);
  c = file, c[23 + 13]++, seal(c);  // the speakers end where the strings do
  CHECK(open_error(c) == Error::Text);

  CHECK(open_error(schedule_file({{5, a, b, "No such room"}})) == Error::Talk);
  CHECK(open_error(schedule_file({{1, a, b, "No such track", "", "en", 1}})) == Error::Talk);
  CHECK(open_error(schedule_file({{1, a, b, "Language", "", "E!"}})) == Error::Talk);
  CHECK(open_error(schedule_file({{1, a, a, "No duration"}})) == Error::Talk);
  CHECK(open_error(schedule_file({{1, b, a, "Backwards"}})) == Error::Talk);
  CHECK(open_error(schedule_file({{1, a, a + kMaxDuration + 1, "Too long"}})) == Error::Talk);
  CHECK(open_error(schedule_file({{1, kEventBegin - 1, a, "Too early"}})) == Error::Talk);
  CHECK(open_error(schedule_file({{1, kEventEnd - 1, kEventEnd + 1, "Too late"}})) == Error::Talk);
  CHECK(open_error(schedule_file({{1, a, b, "x"}, {0, a, b, "Rooms"}})) == Error::Order);
  CHECK(open_error(schedule_file({{1, b, b + 1, "x"}, {1, a, b, "Starts"}})) == Error::Order);
  CHECK(open_error(schedule_file({{1, a, b, "x"}, {1, a, b - 1, "Ends"}})) == Error::Order);

  for (const char* bad : {"", "line\nbreak", "\x7F", "\xC2\x85", "\x80", "\xC3", "\xC1\x81", "\xE2\x82", "\xE0\x80\x80",
                          "\xED\xA0\x80", "\xF0\x80\x80\x80", "\xF4\x90\x80\x80", "\xF5\x80\x80\x80", "\xFF", "\xC3("}) {
    CHECK(open_error(schedule_file({{1, a, b, bad, ""}})) == Error::Text);
  }
  for (const char* ok : {"\xC2\xA0", "\xDF\xBF", "\xE0\xA0\x80", "\xEF\xBF\xBD", "\xF0\x90\x80\x80", "\xF4\x8F\xBF\xBF"}) {
    CHECK(open_error(schedule_file({{1, a, b, ok, ""}})) == Error::None);
  }
}

void test_hamburg_time() {
  const auto is_time = [](uint32_t t, int month, int day, int hour, int minute, int congress_day) {
    const HamburgTime h = hamburg_time(t);
    return h.month == month && h.day == day && h.hour == hour && h.minute == minute && h.congress_day == congress_day;
  };
  CHECK(is_time(0, 1, 1, 1, 0, 0));
  CHECK(is_time(at(25, 22, 5), 12, 25, 22, 5, 0));
  CHECK(is_time(at(27, 5, 59), 12, 27, 5, 59, 0));
  CHECK(is_time(at(27, 6, 0), 12, 27, 6, 0, 1));
  CHECK(is_time(at(28, 0, 30), 12, 28, 0, 30, 1));
  CHECK(is_time(at(28, 14, 20), 12, 28, 14, 20, 2));
  CHECK(is_time(at(31, 5, 59), 12, 31, 5, 59, 4));
  CHECK(is_time(at(31, 6, 0), 12, 31, 6, 0, 0));
  CHECK(is_time(at(32, 0, 0), 1, 1, 0, 0, 0));
}

// The schedule the firmware ships with. It changes, so this checks only what always holds.
void test_built_in() {
  const Bytes file = read_file(repository() + "data/schedule.bin");
  CHECK(file.size() == kBuiltInSize && std::memcmp(file.data(), kBuiltIn, kBuiltInSize) == 0);
  Schedule s;
  CHECK(s.open(kBuiltIn, kBuiltInSize) == Error::None);
  CHECK(s.count() >= 150);
  for (int r = 0; r < kRooms; r++) {
    const Room room = Room(r);
    CHECK(s.count(room) >= 20);
    CHECK(s.at(room, at(26, 12, 0)).phase == Phase::Before && s.at(room, at(26, 12, 0)).next == 0);
    CHECK(s.at(room, at(31, 6, 0)).phase == Phase::Over);
    for (int i = 0; i < s.count(room); i++) {
      const Talk t = s.talk(room, i);
      const NowNext now = s.at(room, t.start);
      CHECK(now.phase == Phase::Running && s.talk(room, now.now).start == t.start);
      CHECK(!t.title.empty() && hamburg_time(t.start).congress_day >= 1);
    }
  }
  CHECK(!s.over(at(30, 11, 0)) && s.over(kEventEnd));
}

void print_talk(const char* label, const Talk& t) {
  const HamburgTime a = hamburg_time(t.start), b = hamburg_time(t.end);
  std::printf("  %s Dec %d %02d:%02d-%02d:%02d  %.*s | %.*s | %.*s | %.*s\n", label, a.day, a.hour, a.minute, b.hour, b.minute,
              int(t.title.size()), t.title.data(), int(t.speakers.size()), t.speakers.data(), int(t.language.size()),
              t.language.data(), int(t.track.size()), t.track.data());
}

int print_at(const char* when, const char* path) {
  int day, hour, minute;
  if (std::sscanf(when, "%d %d:%d", &day, &hour, &minute) != 3) return 2;
  const Bytes file = path ? read_file(path) : Bytes(kBuiltIn, kBuiltIn + kBuiltInSize);
  Schedule s;
  const Error error = s.open(file.data(), file.size());
  std::printf("%zu bytes, %d talks, error: %s; December %d, %02d:%02d in Hamburg:\n", file.size(), s.count(), error_name(error), day, hour, minute);
  if (error != Error::None) return 1;
  for (int r = 0; r < kRooms; r++) {
    const NowNext a = s.at(Room(r), at(day, hour, minute));
    static const char* const phases[] = {"not started yet", "running", "nothing right now", "over, see you next year"};
    std::printf("%s: %s\n", room_name(Room(r)), phases[int(a.phase)]);
    if (a.now >= 0) print_talk("now ", s.talk(Room(r), a.now));
    if (a.next >= 0) print_talk("next", s.talk(Room(r), a.next));
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc >= 3 && std::strcmp(argv[1], "--at") == 0) return print_at(argv[2], argc > 3 ? argv[3] : nullptr);
  CHECK(crc32("123456789", 9) == 0xCBF43926);
  test_queries();
  test_open();
  test_hamburg_time();
  test_built_in();
  std::printf(failures ? "schedule: %d checks failed\n" : "schedule: ok\n", failures);
  return failures ? 1 : 0;
}
