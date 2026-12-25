// Walks through the talks screens at every time of the congress with the real schedule, and with
// texts that are hard to fit. Bench::draw() checks that nothing is cramped.
#include <sys/wait.h>
#include <unistd.h>

#include "talks_bench.h"

namespace {

void walk(Bench& b, uint32_t now, TimeTrust trust) {
  b.start(now, trust);
  for (int r = 0; r < kRooms; r++) {
    b.tap(row(r));
    if (b.talks.view() != View::Hall) continue;  // all over
    b.tap({160, 225});                           // perhaps a later talk
    b.tap(BACK);
    if (b.talks.view() == View::Hall) b.tap(BACK);
    CHECK(b.talks.view() == View::Halls);
  }
}

// The real schedule, from 6 in the morning until the next.
void one_day(Bench& b, int day) {
  for (uint32_t now = at(day, 6, 0); now < at(day + 1, 6, 0); now += 7 * 60)
    walk(b, now, now / 60 % 2 ? TimeTrust::Certain : TimeTrust::Uncertain);
}

void odd_texts(Bench& b) {
  // Texts as long as a file can hold, and with no place to break.
  for (const std::string& text : {std::string(255, 'W'), std::string(255, ' '), std::string(255, 'i'), std::string(127, 'W') + " " + std::string(127, 'g')}) {
    const Bytes wide = schedule_file({{0, at(27, 11, 0), at(27, 23, 0), text, text},
                                      {0, at(27, 23, 0), at(28, 11, 0), text, text},
                                      {1, at(27, 12, 0), at(27, 13, 0), text, text}});
    Schedule w;
    CHECK(w.open(wide.data(), wide.size()) == Error::None);
    talks_use_schedule(&w);
    for (const uint32_t now : {at(27, 6, 0), at(27, 11, 1), at(27, 21, 30), at(28, 10, 0)}) walk(b, now, TimeTrust::Certain), b.wait(24000);
    talks_use_schedule(nullptr);
    b.start(at(27, 12, 0));
  }

  // Without any talks.
  Schedule none;
  talks_use_schedule(&none);
  walk(b, at(27, 12, 0), TimeTrust::Certain);
  talks_use_schedule(nullptr);
}

}  // namespace

int main() {
  // Each part in a process of its own, as together they take a while.
  Bench b;
  for (int part = 26; part <= 31; part++) {
    const pid_t child = fork();
    CHECK(child >= 0);
    if (child) continue;
    if (part == 31) {
      odd_texts(b);
      for (uint32_t i = 0; i < 9; i++) b.start(at(29, 13, 20)), b.wait(24000 + i * 10);
    } else {
      one_day(b, part);
    }
    fflush(stdout);
    _exit(check_result());
  }
  for (int status; wait(&status) > 0;) CHECK(status == 0);
  return check_result();
}
