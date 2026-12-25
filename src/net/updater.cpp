#include "net/updater.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "hal/clock.h"
#include "net/http.h"
#include "net/ntp.h"
#include "schedule/schedule_data.h"
#include "ui/talks.h"

namespace net {

const Network EVENT_NETWORK{"40C3-legacy", ""};

namespace {

// Each waits for one answer; together they keep an attempt under two and a half minutes, however
// strange the network is.
constexpr uint32_t JOIN_MS = 12000, ADDRESS_MS = 12000, ASK_MS = 3000, TIME_MS = 15000;
constexpr uint32_t DIAL_MS = 8000, ROOM_MS = 40000, STALE_MS = 3000, TLS_MS = 12000, DOWNLOAD_MS = 12000;

// Two of them have to agree. Nobody runs more than one.
constexpr const char* TIME_SERVERS[] = {"ptbtime1.ptb.de", "time.cloudflare.com", "de.pool.ntp.org", "time.google.com"};
constexpr int TIME_SERVER_COUNT = sizeof TIME_SERVERS / sizeof TIME_SERVERS[0];
constexpr int64_t AGREE_MS = 2000;
constexpr int64_t JUMP_MS = 60000;    // our own clock is never that wrong once it was right
constexpr int64_t DATE_S = 10 * 60;   // HTTPS dates may come from a cache that is some minutes old
constexpr int64_t AHEAD_S = 86400;    // a schedule from further in the future would never be replaced

// What a stage needs, before it begins: free memory and the largest block of it. Without it, a try ends there.
//
// The WiFi driver takes 28.2 KB to start and 3.4 KB more to scan; its largest block is a stack of 6.7 KB. If
// it runs out while it starts, it fails and loses 6.9 KB for good, so this must never let that happen.
constexpr uint32_t START_FREE = 36000, START_BLOCK = 8000;
// Joining and DHCP take 1 or 2 KB. Packets, of 1.6 KB each, get nothing below 4 KB: see may_allocate().
constexpr uint32_t JOIN_FREE = 8000, JOIN_BLOCK = 2500;
// TCP and what TLS keeps outside the canvas took 9.6 KB, mostly packets.
constexpr uint32_t DOWNLOAD_FREE = 14000, DOWNLOAD_BLOCK = 2500;

std::atomic<bool> is_looking{false}, wanted{false};

int64_t distance(int64_t a, int64_t b) { return a < b ? b - a : a - b; }

struct Text {
  char s[40];
};
Text ago(uint32_t ms) {
  Text t;
  const unsigned s = unsigned(ms / 1000);
  if (s < 120) snprintf(t.s, sizeof t.s, "%u s", s);
  else if (s < 7200) snprintf(t.s, sizeof t.s, "%u min", s / 60);
  else snprintf(t.s, sizeof t.s, "%u h", s / 3600);
  return t;
}
Text hamburg(int64_t unix_s) {
  const schedule::HamburgTime h = schedule::hamburg_time(uint32_t(unix_s));
  Text t;
  snprintf(t.s, sizeof t.s, "%02d-%02d %02d:%02d", h.month, h.day, h.hour, h.minute);
  return t;
}

// The next word of a command, or what is between quotes. False when it doesn't fit.
bool word(const char*& s, char* out, size_t size) {
  while (*s == ' ') s++;
  const char end = *s == '"' ? *s++ : ' ';
  size_t n = 0;
  while (*s && *s != end) {
    if (n + 1 >= size) return false;
    out[n++] = *s++;
  }
  out[n] = 0;
  if (*s) s++;
  else if (end == '"') return false;
  while (*s == ' ') s++;
  return true;
}

}  // namespace

bool looking() { return is_looking; }
void set_looking(bool on) { is_looking = on; }
void want_time() { wanted = true; }

Updater::Updater(Link& link, const Network& extra) : link_(link) { shown_.extra = extra; }

const char* Updater::stage_name(Stage stage) {
  switch (stage) {
    case Stage::Waiting: return "waiting";
    case Stage::Starting: return "starting";
    case Stage::Joining: return "joining";
    case Stage::Address: return "waiting for an address";
    case Stage::Time: return "asking for the time";
    case Stage::Room: return "waiting for memory";
    case Stage::Connecting: return "connecting";
    case Stage::Fetching: return "downloading";
    case Stage::Checking: return "checking";
  }
  return "";
}

// --- What the console shows ---------------------------------------------------------------------

void Updater::show(Stage stage) {
  const std::lock_guard<std::mutex> lock(mutex_);
  shown_.stage = stage;
}

// An attempt can fail in its time and in its schedule: this keeps both.
bool Updater::fail(const char* format, ...) {
  char text[TEXT];
  va_list args;
  va_start(args, format);
  vsnprintf(text, sizeof text, format, args);
  va_end(args);
  for (char* p = text; *p; p++)
    if (*p < ' ' || *p > '~') *p = '?';  // no control characters from the network to a terminal
  const std::lock_guard<std::mutex> lock(mutex_);
  const size_t n = strlen(shown_.now);
  snprintf(shown_.now + n, TEXT - n, "%s%s", n ? "; " : "", text);
  return false;
}

void Updater::result(const char* text) {
  const std::lock_guard<std::mutex> lock(mutex_);
  snprintf(shown_.result, sizeof shown_.result, "%s", text);
}

// --- When ----------------------------------------------------------------------------------------

void Updater::begin() {
  built_in_.open(schedule::kBuiltIn, schedule::kBuiltInSize);
  int active = BUILT_IN;
  const schedule::Schedule* best = &built_in_;
  for (int i = 0; i < SLOTS; i++) {
    const uint8_t* bytes = link_.slot(i);
    schedule::Header header;
    if (!bytes || schedule::read_header(bytes, header) != schedule::Error::None) continue;
    if (stored_[i].open(bytes, header.size) != schedule::Error::None || !stored_[i].count()) continue;
    if (stored_[i].updated() > best->updated()) best = &stored_[i], active = i;
  }
  talks_use_schedule(active == BUILT_IN ? nullptr : best);
  begun_ = link_.ms();
  crashes_ = link_.crashes();
  due_ = begun_ + (!crashes_ ? FIRST_MS : crashes_ == 1 ? CRASHED_MS : CRASHED_AGAIN_MS);
  const std::lock_guard<std::mutex> lock(mutex_);
  shown_.active = active;
  shown_.next_at = due_;
  shown_.crashes = crashes_;
  shown_.updated = best->updated();
  for (int r = 0; r < schedule::kRooms; r++) shown_.talks[r] = best->count(schedule::Room(r));
}

void Updater::step() {
  const uint32_t now = link_.ms();
  if (crashes_ && now - begun_ >= CALM_MS) link_.forget_crashes(), crashes_ = 0;
  const bool asked = try_now_.exchange(false);
  const bool held = !tried_ && crashes_ > 1;  // even if someone waits for the time
  const bool soon = wanted.exchange(false) && !held && (!tried_ || now - ended_ >= WANTED_MS);
  if (!asked && !soon && int32_t(now - due_) < 0) return;

  {
    const std::lock_guard<std::mutex> lock(mutex_);
    shown_.now[0] = shown_.result[0] = 0;
    shown_.stage = Stage::Starting;
    squeeze_ = shown_.squeeze, shown_.squeeze = {};
    shown_.memory_before = link_.free_memory(), shown_.memory_joined = 0;
  }
  attempt();
  link_.radio_off();
  link_.let_go();

  ended_ = link_.ms();
  tried_ = true;
  // That wasn't the network's fault, so it says nothing about when to try again.
  const bool soon_again = interrupted_ || squeeze_.bytes;
  interrupted_ = false;
  const std::lock_guard<std::mutex> lock(mutex_);
  shown_.stage = Stage::Waiting;
  shown_.tried = true, shown_.ended_at = ended_, shown_.took = ended_ - now;
  shown_.memory_least = link_.least_memory();
  shown_.failed = shown_.now[0];
  if (shown_.failed) {
    memcpy(shown_.error, shown_.now, TEXT);
    shown_.error_at = ended_;
    if (!soon_again) failures_++;
  } else {
    shown_.succeeded = true, shown_.success_at = ended_;
    failures_ = 0;
  }
  // 1, 2, 4, 8, 16, 30 minutes after a failure. Up to an eighth more, so that many CYDs that found
  // the network gone don't come back at the same moment.
  uint32_t pause = soon_again ? SOONEST_MS : !failures_ || failures_ > 5 ? EVERY_MS : SOONEST_MS << (failures_ - 1);
  pause += link_.random() % (pause / 8);
  shown_.next_at = due_ = ended_ + pause;
}

bool Updater::enough(Stage stage, const char* what, const Need& need) {
  if (squeeze_.bytes && squeeze_.from == stage) {
    link_.hold(squeeze_.bytes);
    if (squeeze_.unchecked) return true;
  }
  const uint32_t free = link_.free_memory(), block = link_.largest_block();
  if (free >= need.free && block >= need.block) return true;
  return fail("%s: too little memory, %u bytes free (needs %u), %u in one piece (needs %u)", what, unsigned(free), unsigned(need.free),
              unsigned(block), unsigned(need.block));
}

void Updater::attempt() {
  if (!enough(Stage::Starting, "WiFi", {START_FREE, START_BLOCK})) return;
  if (const char* why = link_.radio_on()) {
    fail("WiFi doesn't start: %s", why);
    return;
  }
  if (!enough(Stage::Joining, "joining", {JOIN_FREE, JOIN_BLOCK}) || !join()) return;
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    shown_.stage = Stage::Time;
    shown_.memory_joined = link_.free_memory();
  }
  sync_time();
  // Without the time, no certificate can be trusted. But a clock that was right before will do.
  const WallTime now = clock_now();
  if (now.trust != TimeTrust::Certain) return;
  if (!plausible(now.unix_s)) {
    fail("schedule: the clock isn't in December 2026");
    return;
  }
  fetch();
}

// --- The network --------------------------------------------------------------------------------

bool Updater::join() {
  Network extra;
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    extra = shown_.extra;
  }
  // The event's first: asking for the other one tells everybody around its name.
  if (join(EVENT_NETWORK)) return true;
  if (!*extra.ssid || !join(extra)) return false;
  const std::lock_guard<std::mutex> lock(mutex_);
  shown_.now[0] = 0;  // that the event's network is missing doesn't matter then
  return true;
}

bool Updater::join(const Network& network) {
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    shown_.stage = Stage::Joining;
    memcpy(shown_.joining, network.ssid, sizeof shown_.joining);
  }
  if (const char* why = link_.join(network, JOIN_MS)) return fail("%s: %s", network.ssid, why);
  show(Stage::Address);
  if (const char* why = link_.address(ADDRESS_MS)) return fail("%s: %s", network.ssid, why);
  return true;
}

// --- The time -----------------------------------------------------------------------------------

void Updater::sync_time() {
  // What each server says, less the time that passed since `begin`: these can be compared.
  const uint32_t begin = link_.ms();
  int64_t said[TIME_SERVER_COUNT];
  int answers = 0, silent = 0;
  const char *why = "no answer", *who = TIME_SERVERS[0];

  for (int i = 0; i < TIME_SERVER_COUNT && link_.ms() - begin < TIME_MS; i++) {
    uint8_t request[NTP_BYTES], reply[NTP_BYTES];
    const uint64_t nonce = uint64_t(link_.random()) << 32 | link_.random();
    ntp_request(request, nonce);
    size_t size = sizeof reply;
    const uint32_t sent = link_.ms();
    const char* error = link_.ask(TIME_SERVERS[i], request, reply, size, ASK_MS);
    const uint32_t got = link_.ms();
    int64_t unix_ms = 0;
    if (!error) error = ntp_reply(reply, size, nonce, unix_ms);
    if (error) {
      why = error, who = TIME_SERVERS[i], silent++;
      continue;
    }
    const int64_t at_begin = unix_ms + (got - sent) / 2 - (got - begin);
    for (int j = 0; j < answers; j++) {
      if (distance(said[j], at_begin) <= AGREE_MS) return settle_time((said[j] + at_begin) / 2 + (link_.ms() - begin));
    }
    said[answers++] = at_begin;
  }

  if (answers > 1) fail("time: the servers disagree by %lld s", static_cast<long long>(distance(said[0], said[1]) / 1000));
  else if (answers) fail("time: only one server answered (%s: %s)", who, why);
  else fail("time: none of %d servers was any good (%s: %s)", silent, who, why);
}

// Two servers agree on this time. But whoever owns the network could be both.
void Updater::settle_time(int64_t unix_ms) {
  if (known_) {
    const int64_t jump = unix_ms - (known_ms_ + (link_.ms() - known_at_));
    if (distance(jump, 0) > JUMP_MS && (!jump_ms_ || distance(jump, jump_ms_) > JUMP_MS)) {
      jump_ms_ = jump;  // the next attempt may confirm it, or the HTTPS date corrects ours now
      fail("time: it jumped by %lld s, so not yet believed", static_cast<long long>(jump / 1000));
      return;
    }
  }
  accept_time(unix_ms);
}

void Updater::accept_time(int64_t unix_ms) {
  known_ = true, known_ms_ = unix_ms, known_at_ = link_.ms(), jump_ms_ = 0;
  clock_set(unix_ms);
  const std::lock_guard<std::mutex> lock(mutex_);
  shown_.timed = true, shown_.time_at = known_at_;
}

// The date of an answer over HTTPS: nobody in between can have changed it.
void Updater::check_date(int64_t date) {
  if (!plausible(date) || distance(date, clock_now().unix_s) <= DATE_S) return;
  fail("time: it was wrong by %lld s, says HTTPS", static_cast<long long>(clock_now().unix_s - date));
  accept_time(date * 1000);
}

// --- The schedule --------------------------------------------------------------------------------

bool Updater::fetch() {
  int active;
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    active = shown_.active;
  }
  const int slot = active == 0 ? 1 : 0;
  size_t size = 0;
  if (!enough(Stage::Fetching, "schedule", {DOWNLOAD_FREE, DOWNLOAD_BLOCK})) return false;
  struct Connection {
    Link& link;
    ~Connection() { link.disconnect(), link.give_back(); }
  };
  {
    // First see whether the server is there at all, as the effects stop for what follows.
    const Connection connection{link_};
    if (!dial()) return false;
    show(Stage::Room);
    const uint32_t begin = link_.ms();
    if (!link_.make_room(ROOM_MS)) return fail("schedule: the display was busy, so there was no memory for TLS");
    if (link_.ms() - begin > STALE_MS) {  // the server won't have waited for so long
      link_.disconnect();
      if (!dial()) return false;
    }
    const bool fetched = download(slot, size);
    interrupted_ = !fetched && link_.interrupted();
    if (interrupted_) fail("someone tapped");
    if (!fetched || !size) return fetched;
  }
  return use(slot, size);
}

bool Updater::dial() {
  show(Stage::Connecting);
  const char* why = link_.dial(HOST, DIAL_MS);
  return !why || fail("schedule: %s", why);
}

// Returns true with size 0 when there is nothing new.
bool Updater::download(int slot, size_t& size) {
  show(Stage::Connecting);
  Link::Validity valid{};
  if (const char* why = link_.secure(HOST, valid, TLS_MS)) return fail("schedule: %s", why);
  const int64_t now = clock_now().unix_s;
  if (now < valid.from) return fail("schedule: the certificate isn't valid yet");
  if (now > valid.to) return fail("schedule: the certificate has expired");

  show(Stage::Fetching);
  const uint32_t begin = link_.ms();
  const auto left = [&] {
    const uint32_t passed = link_.ms() - begin;
    return passed < DOWNLOAD_MS ? DOWNLOAD_MS - passed : 0;
  };
  char request[256];
  const int n = snprintf(request, sizeof request, "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: cyd-firmware\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n", PATH, HOST);
  if (!link_.send(request, size_t(n), left())) return fail("schedule: the connection broke");

  HttpHead head;
  bool in_body = false;
  uint8_t block[1024];
  size_t length = 0, stored = 0, filled = 0;
  while (!in_body || stored < length) {
    // First the head, then whole blocks of the body.
    const uint32_t wait = left();
    const int got = wait ? link_.receive(block + filled, sizeof block - filled, wait) : -1;
    if (got <= 0) {
      if (!in_body) return fail("schedule: no HTTP answer");
      return fail("schedule: only %u of %u bytes came%s", unsigned(stored + filled), unsigned(length), left() ? "" : " in time");
    }
    filled += size_t(got);
    if (!in_body) {
      size_t used = 0;
      while (used < filled && !in_body) in_body = head.feed(char(block[used++]));
      if (head.error()) return fail("schedule: %s", head.error());
      memmove(block, block + used, filled -= used);
      if (!in_body) continue;
      if (head.status() != 200) return fail("schedule: HTTP %d", head.status());
      length = size_t(head.length());
      if (length < schedule::kHeaderSize || length > schedule::kMaxFileSize) return fail("schedule: %u bytes can't be one", unsigned(length));
      check_date(head.date());
    }
    if (filled > length - stored) filled = length - stored;
    if (filled < sizeof block && stored + filled < length) continue;

    if (!stored) {
      schedule::Header header;
      const schedule::Error error = schedule::read_header(block, header);
      if (error != schedule::Error::None) return fail("schedule: %s", schedule::error_name(error));
      if (header.size != length) return fail("schedule: %s", schedule::error_name(schedule::Error::Size));
      if (header.updated > clock_now().unix_s + AHEAD_S) return fail("schedule: it comes from the future");
      const std::lock_guard<std::mutex> lock(mutex_);
      if (header.updated <= shown_.updated) {
        snprintf(shown_.result, sizeof shown_.result, "%s", header.updated == shown_.updated ? "unchanged" : "older than ours, not used");
        return true;
      }
    }
    if (!link_.store(slot, stored, block, filled)) return fail("schedule: the flash can't be written");
    stored += filled, filled = 0;
  }
  size = length;
  return true;
}

bool Updater::use(int slot, size_t size) {
  show(Stage::Checking);
  schedule::Schedule& s = stored_[slot];
  const uint8_t* bytes = link_.slot(slot);
  const schedule::Error error = s.open(bytes, size);
  if (error != schedule::Error::None) return fail("schedule: %s", schedule::error_name(error));
  if (!s.count()) return fail("schedule: it has no talks");
  talks_use_schedule(&s);
  result("new talks");
  const std::lock_guard<std::mutex> lock(mutex_);
  shown_.active = slot;
  shown_.updated = s.updated();
  for (int r = 0; r < schedule::kRooms; r++) shown_.talks[r] = s.count(schedule::Room(r));
  return true;
}

// --- The console ---------------------------------------------------------------------------------

const char* Updater::help() {
  return "wifi                 what it does, and how the last try went\n"
         "wifi try             try now\n"
         "wifi try <bytes> [start|join|download [unchecked]]   hold back memory from there on, for a test\n"
         "wifi set <ssid> [password]   a second network, for tests; quote names with spaces\n"
         "wifi clear           forget that one\n"
         "schedule             which talks are in use\n";
}

bool Updater::tell(Console& out, const char* name, const char* args) {
  if (*args) return false;
  const bool wifi = !strcmp(name, "wifi");
  if (!wifi && strcmp(name, "schedule")) return false;
  auto s = [&] {
    const std::lock_guard<std::mutex> lock(mutex_);
    return shown_;
  }();
  const uint32_t now = link_.ms();
  if (!wifi) {
    int talks = 0;
    for (const int n : s.talks) talks += n;
    if (s.active == BUILT_IN) out.line("copy built into the firmware");
    else out.line("copy downloaded, in slot %d", s.active);
    out.line("changed %s in Hamburg (%u)", hamburg(s.updated).s, unsigned(s.updated));
    out.line("talks %d", talks);
    for (int r = 0; r < schedule::kRooms; r++) out.line("%s %d", schedule::room_name(schedule::Room(r)), s.talks[r]);
    return true;
  }

  if (s.stage == Stage::Joining || s.stage == Stage::Address) out.line("state %s, %s", stage_name(s.stage), s.joining);
  else if (s.stage != Stage::Waiting) out.line("state %s", stage_name(s.stage));
  else if (int32_t(s.next_at - now) > 0) out.line("state off, on again in %s", ago(s.next_at - now).s);
  else out.line("state off, about to start");
  if (s.crashes && !s.tried)
    out.line("waiting longer, after %d restart%s by a crash, a watchdog or a brownout", s.crashes, s.crashes == 1 ? "" : "s in a row");
  out.line("networks %s%s%s%s", EVENT_NETWORK.ssid, *s.extra.ssid ? ", then " : "", s.extra.ssid, *s.extra.password ? " with a password" : "");
  if (s.tried) out.line("last_try %s ago, %s, took %s", ago(now - s.ended_at).s, s.failed ? "failed" : "worked", ago(s.took).s);
  else out.line("last_try none");
  if (*s.error) out.line("last_error %s ago", ago(now - s.error_at).s), out.line("error %s", s.error);
  else out.line("last_error none");
  if (s.succeeded) out.line("last_success %s ago", ago(now - s.success_at).s);
  else out.line("last_success none");
  if (s.timed) out.line("time set %s ago", ago(now - s.time_at).s);
  else out.line("time not from here yet");
  if (*s.result) out.line("schedule %s", s.result);
  if (s.tried) out.line("heap %u before the last try, %u once joined, %u at least", unsigned(s.memory_before), unsigned(s.memory_joined), unsigned(s.memory_least));
  return true;
}

// "20000 download unchecked"
bool Updater::squeeze_from(const char* args, Squeeze& squeeze) {
  char bytes[8], stage[10] = "start", unchecked[10] = "";
  if (!word(args, bytes, sizeof bytes) || (*args && !word(args, stage, sizeof stage)) || (*args && !word(args, unchecked, sizeof unchecked)) || *args) return false;
  char* end;
  squeeze.bytes = uint32_t(strtoul(bytes, &end, 10));
  if (*bytes < '0' || *bytes > '9' || *end || !squeeze.bytes) return false;
  if (!strcmp(stage, "join")) squeeze.from = Stage::Joining;
  else if (!strcmp(stage, "download")) squeeze.from = Stage::Fetching;
  else if (strcmp(stage, "start")) return false;
  squeeze.unchecked = *unchecked;
  // The driver is known to lose memory when it can't start, so that check always counts.
  return !*unchecked || (!strcmp(unchecked, "unchecked") && squeeze.from != Stage::Starting);
}

bool Updater::command(const char* name, const char* args, const char*& error) {
  if (strcmp(name, "wifi")) return false;
  char what[8];
  Network network;
  if (!word(args, what, sizeof what)) {
    error = "wifi [try|set <ssid> [password]|clear]";
  } else if (!strcmp(what, "try")) {
    Squeeze squeeze;
    if (*args && !squeeze_from(args, squeeze)) {
      error = "wifi try [bytes to hold back [start|join|download [unchecked]]]";
      return true;
    }
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      shown_.squeeze = squeeze;
    }
    try_now_ = true;
  } else if ((!strcmp(what, "clear") && !*args) || !strcmp(what, "set")) {
    if (*what == 's') {
      if (!word(args, network.ssid, sizeof network.ssid) || !*network.ssid) error = "a name has 1 to 32 bytes";
      else if (!word(args, network.password, sizeof network.password) || *args) error = "a password has 8 to 63 characters";
      else if (*network.password && strlen(network.password) < 8) error = "a password has 8 to 63 characters";
      if (error) return true;
    }
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      shown_.extra = network;
    }
    link_.save(network);
    if (*what == 's') try_now_ = true;
  } else {
    error = "wifi [try|set <ssid> [password]|clear]";
  }
  return true;
}

}  // namespace net
