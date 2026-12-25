#include "core/console.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/wire.h"

namespace {

constexpr size_t PALETTE_BYTES = sizeof(Palette::rgb565), PICTURE_BYTES = PALETTE_BYTES + size_t(W) * H;

const char HELP[] =
    "help                 this list\n"
    "info                 version, speed, memory, why it started\n"
    "effects              their names\n"
    "fx <name|next>       play that effect\n"
    "next [transition]    play the next effect: iris, blinds, wipe, tiles, dissolve, cube, flash\n"
    "flash [text]         show a text now\n"
    "alert [minutes]      announce the next talks now, as if they started in 10 minutes\n"
    "tap <x> <y>          as if someone tapped there\n"
    "time [unix seconds]  show or set the clock\n"
    "flip                 turn the picture upside down, or back\n"
    "bench [ms|last]      time each effect, or repeat the last result\n"
    "shot                 stop and offer a picture, for tools/cyd.py\n"
    "pull <n>             send the picture's packet n\n"
    "resume               go on after a shot\n"
    "reboot               start again\n";

bool number(const char*& s, long long lo, long long hi, long long& value) {
  char* end;
  value = strtoll(s, &end, 10);
  if (end == s || (*end && *end != ' ') || value < lo || value > hi) return false;
  while (*end == ' ') end++;
  s = end;
  return true;
}

void put(uint8_t*& p, uint32_t v, int bytes) {
  while (bytes--) *p++ = uint8_t(v), v >>= 8;
}

}  // namespace

void Console::feed(const uint8_t* data, size_t n, uint32_t now_ms) {
  now_ms_ = now_ms;
  while (n--) {
    const char c = char(*data++);
    if (c == '~') length_ = 0, overflow_ = false;  // a program's command: forget the noise before it
    if (c == '\n' || c == '\r') {
      input_[length_] = 0;
      if (length_ && !overflow_) run(input_);
      length_ = 0, overflow_ = false;
    } else if (length_ + 1 < sizeof input_) {
      input_[length_++] = c;
    } else {
      overflow_ = true;
    }
  }
}

void Console::tick(uint32_t now_ms) {
  now_ms_ = now_ms;
  if (frozen_ && now_ms - pulled_ms_ > PULL_TIMEOUT_MS) resume();
}

void Console::send(const char* text) {
  char body[200], out[220];
  if (seq_) {
    snprintf(body, sizeof body, "%u %s", unsigned(seq_), text);
    snprintf(out, sizeof out, "~%04x %s\n", crc16(body, strlen(body)), body);
  } else {
    snprintf(out, sizeof out, "%s\n", text);
  }
  device_.write(out, strlen(out));
}

void Console::line(const char* format, ...) {
  char text[180];
  va_list args;
  va_start(args, format);
  vsnprintf(text, sizeof text, format, args);
  va_end(args);
  send(text);
  lines_++;
}

void Console::finish(const char* error) {
  char text[100];
  if (error) snprintf(text, sizeof text, "err %s", error);
  else if (seq_) snprintf(text, sizeof text, "ok %d", lines_);
  else snprintf(text, sizeof text, "ok");
  send(text);
}

void Console::run(char* text) {
  seq_ = 0, lines_ = 0;
  if (*text != '~') return execute(text);
  // ~<crc> <seq> <command>. Say nothing to a damaged one: the program asks again.
  if (strlen(text) < 8 || text[5] != ' ') return;
  char* end;
  text[5] = 0;
  const unsigned long crc = strtoul(text + 1, &end, 16);
  char* body = text + 6;
  if (end != text + 5 || crc != crc16(body, strlen(body))) return;
  const unsigned long seq = strtoul(body, &end, 10);
  if (end == body || *end != ' ' || !seq || seq > 0xFFFFFFF) return;
  seq_ = uint32_t(seq);
  execute(end + 1);
}

void Console::execute(char* text) {
  char* args = strchr(text, ' ');
  if (args) {
    *args++ = 0;
    while (*args == ' ') args++;
    for (size_t n = strlen(args); n && args[n - 1] == ' ';) args[--n] = 0;
  } else {
    args = text + strlen(text);
  }
  const char* rest = args;
  auto is = [&](const char* name) { return !strcmp(text, name); };
  long long a = 0, b = 0;

  // Asking for a packet says nothing but the packet, unless there is none.
  if (is("pull")) {
    if (!number(rest, 0, 0xFFFF, a) || !pull(long(a))) finish("no such packet");
    return;
  }

  // These only tell something, so a repeated one can run again.
  if (is("help") || is("effects") || is("info") || (is("time") && !*args) || (is("bench") && !strcmp(args, "last"))) {
    if (is("help")) {
      const char* list = HELP;
      for (int part = 0; list; list = device_.help(part++)) {
        while (list && *list) {
          const char* end = strchr(list, '\n');
          line("%.*s", int(end ? end - list : long(strlen(list))), list);
          list = end ? end + 1 : nullptr;
        }
      }
    } else if (is("effects")) {
      for (int i = 0; i < EFFECT_COUNT; i++) line("%s", EFFECTS[i]->name());
    } else if (is("info")) {
      device_.info(*this);
    } else if (is("time")) {
      const WallTime t = device_.time();
      line("%lld %s", static_cast<long long>(t.unix_s),
           t.trust == TimeTrust::Certain ? "certain" : t.trust == TimeTrust::Uncertain ? "uncertain" : "none");
    } else {
      for (int i = 0; i < benched_; i++) bench_line(i);
    }
    return finish(nullptr);
  }

  if (device_.tell(*this, text, args)) return finish(nullptr);

  // Already done, but the answer got lost. A shot that ended since then is taken anew.
  if (seq_ && seq_ == last_seq_ && (!is("shot") || frozen_ || last_error_)) {
    if (is("shot") && frozen_) shot();
    return finish(last_error_);
  }

  // Anything else ends a shot.
  if (frozen_ && !is("shot")) resume();

  const char* error = nullptr;
  if (is("tap")) {
    if (number(rest, 0, W - 1, a) && number(rest, 0, H - 1, b) && !*rest) device_.tap(int(a), int(b));
    else error = "tap <x 0-319> <y 0-239>";
  } else if (is("fx")) {
    int found = -1;
    for (int i = 0; i < EFFECT_COUNT; i++)
      if (!strcmp(EFFECTS[i]->name(), args)) found = i;
    if (!strcmp(args, "next")) device_.next(Overlay::None);
    else if (found >= 0) device_.play(EFFECTS[found]->name());
    else error = "no such effect, see: effects";
  } else if (is("next")) {
    int kind = Overlay::None;
    for (int i = 1; overlay_name(i); i++)
      if (!strcmp(overlay_name(i), args)) kind = i;
    if (kind || !*args) device_.next(kind);
    else error = "next [iris|blinds|wipe|tiles|dissolve|cube|flash]";
  } else if (is("flash")) {
    if (!device_.flash(*args ? args : nullptr)) error = "that text is too long";
  } else if (is("alert")) {
    long long minutes = 10;
    if (!*args || (number(rest, 1, 99, minutes) && !*rest)) device_.alert(int(minutes));
    else error = "alert [1-99 minutes]";
  } else if (is("time")) {
    // Times before 2026 or after 2099 are mistakes, such as milliseconds.
    if (number(rest, 1767225600, 4102444800, a) && !*rest) device_.set_time(a);
    else error = "time <unix seconds>";
  } else if (is("flip")) {
    device_.flip();
  } else if (is("shot")) {
    if (!frozen_ && !device_.freeze(canvas_, palette_, overlay_)) {
      error = "can't stop the drawing";
    } else {
      frozen_ = true;
      shot();
    }
  } else if (is("resume")) {
    // Done above.
  } else if (is("bench")) {
    long long ms = 2000;
    if (*args && (!number(rest, 100, 60000, ms) || *rest)) {
      error = "bench [100-60000 ms|last]";
    } else {
      benched_ = 0;
      for (int i = 0; i < EFFECT_COUNT && i < MAX_BENCH && !error; i++) {
        if (device_.bench(i, uint32_t(ms), results_[i])) benched_++, bench_line(i);
        else error = "an effect didn't finish";
      }
      device_.end_bench();
    }
  } else if (is("reboot")) {
    finish(nullptr);
    return device_.reboot();
  } else if (!device_.command(*this, text, args, error)) {
    error = "unknown command, see: help";
  }
  if (seq_) last_seq_ = seq_, last_error_ = error;
  finish(error);
}

void Console::bench_line(int i) {
  const BenchResult& r = results_[i];
  const uint32_t fps10 = r.elapsed_us ? uint32_t(uint64_t(r.frames) * 10000000 / r.elapsed_us) : 0;
  auto ms = [](uint32_t us) { return unsigned(us / 1000); };
  auto tenths = [](uint32_t us) { return unsigned(us / 100 % 10); };
  line("%-12s avg %u.%u ms  worst %u.%u ms  %u.%u fps  arena %u  start %u.%u ms%s", EFFECTS[i]->name(), ms(r.average_us),
       tenths(r.average_us), ms(r.worst_us), tenths(r.worst_us), unsigned(fps10 / 10), unsigned(fps10 % 10),
       unsigned(r.arena_used), ms(r.start_us), tenths(r.start_us), EFFECTS[i]->races_beam() ? "  races" : "");
}

void Console::shot() {
  number_ = -1, at_ = 0, packet_n_ = 0;
  pulled_ms_ = now_ms_;
  // The texts' yellow isn't in the palette, so the picture gets it in place of a color it doesn't use.
  free_ = color::Yellow;
  if (overlay_->kind == Overlay::Text) {
    bool used[256] = {};
    for (size_t i = 0; i < size_t(W) * H; i++) used[canvas_[i]] = true;
    for (int i = color::FirstFree; i < 256; i++)
      if (!used[i]) free_ = i;
  }
  uint32_t crc = 0;
  const uint8_t* bytes;
  for (size_t at = 0, n; (n = picture(at, bytes)); at += n) crc = crc32(bytes, n, crc);
  line("%u %08x", unsigned(PICTURE_BYTES), unsigned(crc));
}

// The rest of the row, or of half the palette, that byte `at` of the picture is in: 0 at the end.
size_t Console::picture(size_t at, const uint8_t*& bytes) {
  if (at >= PICTURE_BYTES) return 0;
  if (at < PALETTE_BYTES) {
    const size_t half = at / 256 * 256;
    memcpy(row_, reinterpret_cast<const uint8_t*>(palette_->rgb565) + half, 256);
    if (overlay_->kind == Overlay::Text && size_t(free_) / 128 == half / 256) {
      const uint16_t yellow = Overlay::rgb565(Overlay::LOGO_YELLOW);
      memcpy(row_ + free_ % 128 * 2, &yellow, 2);
    }
    bytes = row_ + (at - half);
    return 256 - (at - half);
  }
  const size_t y = (at - PALETTE_BYTES) / W, x = (at - PALETTE_BYTES) % W;
  memcpy(row_, canvas_ + y * W, W);
  uint8_t colors[Overlay::COLORS];
  for (int i = 0; i < 16; i++) colors[i] = uint8_t(i);
  colors[Overlay::LOGO_YELLOW] = uint8_t(free_);
  overlay_->paint(int(y), row_, colors);
  bytes = row_ + x;
  return W - x;
}

bool Console::pull(long wanted) {
  if (!frozen_) return false;
  if (wanted == number_ + 1 && at_ < PICTURE_BYTES) number_++, pack();
  if (wanted != number_) return false;
  pulled_ms_ = now_ms_;
  device_.write(packet_, packet_n_);
  return true;
}

void Console::pack() {
  size_t n = 0, from = at_;
  const uint8_t* bytes;
  while (const size_t left = picture(at_, bytes)) {
    size_t taken = 0;
    n += rle_pack(bytes, left, packet_ + HEADER + n, PAYLOAD - n, taken);
    if (!taken) break;
    at_ += taken;
  }
  uint8_t* p = packet_;
  put(p, 0x3CC35AA5, 4);
  put(p, uint32_t(number_), 2);
  put(p, uint32_t(n), 2);
  put(p, uint32_t(from), 4);
  put(p, crc32(packet_ + HEADER, n, crc32(packet_ + 4, 8)), 4);
  packet_n_ = HEADER + n;
}

void Console::resume() {
  frozen_ = false;
  device_.resume();
}
