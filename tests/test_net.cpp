// The updater against a network that is slow, absent, strange or hostile, and the parsers against noise.
#include <algorithm>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "../sim/clock.h"
#include "check.h"
#include "core/console.h"
#include "core/rng.h"
#include "hal/clock.h"
#include "net/http.h"
#include "net/ntp.h"
#include "net/updater.h"
#include "schedule/schedule_data.h"
#include "schedule_file.h"
#include "ui/talks.h"

namespace {

using namespace net;

constexpr int64_t NOW_S = schedule::kEventBegin + 14 * 3600;  // December 27th, 14:00
constexpr uint32_t MINUTE = 60000;

uint32_t built_in_updated() {
  schedule::Header h;
  schedule::read_header(schedule::kBuiltIn, h);
  return h.updated;
}

// A schedule that changed so many seconds after the built-in one.
Bytes file(int newer, int talks = 3, const std::string& title = "Talk") {
  std::vector<TestTalk> list;
  for (int i = 0; i < talks; i++) {
    const uint32_t start = uint32_t(NOW_S + i % 60 * 1800);
    list.push_back({i / 60, start, start + 1500, title + std::to_string(i)});
  }
  Bytes b = schedule_file(list);
  const uint32_t updated = built_in_updated() + uint32_t(newer);
  for (int i = 0; i < 4; i++) b[12 + size_t(i)] = uint8_t(updated >> 8 * i);
  seal(b);
  return b;
}

std::string http(const Bytes& body, const std::string& head = "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\n") {
  return head + "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + std::string(body.begin(), body.end());
}

struct PowerCut {};

struct Fake final : Link {
  uint32_t now = 1000;
  int64_t true_ms = NOW_S * 1000 - 1000;  // the real time at now == 0
  Rng rng{7};

  const char* radio = nullptr;
  std::map<std::string, const char*> networks{{"40C3-legacy", nullptr}};  // in range, and why joining fails
  const char* dhcp = nullptr;
  std::vector<int64_t> server_off = {0, 0, 0, 0};  // how wrong each server is, in ms
  std::vector<const char*> server_error = {nullptr, nullptr, nullptr, nullptr};
  std::function<void(uint8_t*, size_t&)> forge;
  bool roomy = true, tapped = false;
  uint32_t room_ms = 1500;
  const char* phone = nullptr;  // why dial() fails
  const char* tls = nullptr;
  Validity valid{NOW_S - 86400 * 30, NOW_S + 86400 * 30};
  std::string answer;
  size_t chunk = 700;
  uint32_t chunk_ms = 5;
  bool hangs = false;  // rather than hangs up at the end
  int cut_after = -1;  // the power goes at that store()
  bool flash_works = true;

  std::vector<Bytes> flash = std::vector<Bytes>(2, Bytes(schedule::kMaxFileSize, 0xFF));
  bool on = false, room = false, connected = false;
  size_t at = 0;
  int asked = 0, attempts = 0, tries = 0, connects = 0, stores = 0, joins = 0, dials = 0;
  uint32_t dialed = 0;
  std::string sent, saved;

  void pass(uint32_t t) { sim_clock(now += t); }
  uint32_t ms() override { return now; }
  void wait(uint32_t t) override { pass(t); }
  uint32_t random() override { return rng.next(); }
  const char* radio_on() override { return attempts++, on = !radio, radio; }
  const char* join(const Network& n, uint32_t timeout) override {
    CHECK(on);
    joins++;
    const auto found = networks.find(n.ssid);
    pass(found == networks.end() ? 4000 : 500);
    if (found == networks.end()) return "not in range";
    if (found->second) pass(timeout - 500);
    return found->second;
  }
  const char* address(uint32_t timeout) override { return pass(dhcp ? timeout : 300), dhcp; }
  void radio_off() override {
    CHECK(!room && !connected);
    on = false;
  }
  const char* ask(const char*, const uint8_t* request, uint8_t* reply, size_t& size, uint32_t timeout) override {
    CHECK(on && size == NTP_BYTES);
    const int i = asked++ % 4;
    if (server_error[size_t(i)]) return pass(timeout), server_error[size_t(i)];
    pass(20);
    const int64_t t = true_ms + now + server_off[size_t(i)];
    memset(reply, 0, NTP_BYTES);
    reply[0] = 4 << 3 | 4, reply[1] = 1;
    memcpy(reply + 24, request + 40, 8);
    const uint32_t s = uint32_t(t / 1000 + 2208988800), f = uint32_t((uint64_t(t % 1000) << 32) / 1000);
    for (int k = 0; k < 4; k++) reply[40 + k] = uint8_t(s >> (24 - 8 * k)), reply[44 + k] = uint8_t(f >> (24 - 8 * k));
    if (forge) forge(reply, size);
    pass(20);
    return nullptr;
  }
  const char* dial(const char* host, uint32_t timeout) override {
    CHECK(on && !connected && !strcmp(host, HOST));
    dials++, at = 0, sent.clear();
    if (phone) return pass(timeout), phone;
    pass(100);
    connected = true, dialed = now;
    return nullptr;
  }
  bool make_room(uint32_t timeout) override { return pass(roomy ? room_ms : timeout), room = roomy; }
  void give_back() override {
    CHECK(!connected);
    room = false;
  }
  bool interrupted() override { return tapped; }
  const char* secure(const char* host, Validity& v, uint32_t timeout) override {
    CHECK(on && room && connected && now - dialed <= 3000 && !strcmp(host, HOST) && clock_now().trust == TimeTrust::Certain);
    connects++, v = valid;
    pass(tls ? timeout : 900);
    return tls;
  }
  bool send(const void* data, size_t n, uint32_t) override { return sent.assign(static_cast<const char*>(data), n), true; }
  int receive(void* data, size_t n, uint32_t timeout) override {
    CHECK(connected && !sent.empty() && timeout > 0);
    if (at == answer.size() && hangs) return pass(timeout), -1;
    if (chunk_ms > timeout) return pass(timeout), -1;
    pass(chunk_ms);
    n = std::min({n, chunk, answer.size() - at});
    memcpy(data, answer.data() + at, n);
    at += n;
    return int(n);
  }
  void disconnect() override { connected = false; }
  const uint8_t* slot(int i) override { return flash[size_t(i)].data(); }
  bool store(int i, size_t to, const void* data, size_t n) override {
    CHECK(room && to + n <= schedule::kMaxFileSize);
    if (!flash_works) return false;
    Bytes& f = flash[size_t(i)];
    for (size_t s = (to + 4095) / 4096 * 4096; s < to + n; s += 4096) std::fill(f.begin() + long(s), f.begin() + long(std::min(s + 4096, f.size())), uint8_t(0xFF));
    if (stores++ == cut_after) {
      memcpy(f.data() + to, data, n / 2);
      throw PowerCut();
    }
    memcpy(f.data() + to, data, n);
    return true;
  }
  void save(const Network& n) override { saved = std::string(n.ssid) + "/" + n.password; }
  uint32_t memory = 50000, block = 20000, held = 0;
  uint32_t free_memory() override { return memory - (on ? 30000 : 0) - held; }
  uint32_t largest_block() override { return std::min(block, free_memory()); }
  void hold(uint32_t n) override { held = std::min(n, free_memory()); }
  void let_go() override { held = 0, tries++; }  // as a try ends
  int crashed = 0;
  int crashes() override { return crashed; }
  void forget_crashes() override { crashed = 0; }
  uint32_t least_memory() override { return 12345; }
};

struct Terminal final : ConsoleDevice {
  Updater* updater = nullptr;
  std::string out;
  void write(const void* p, size_t n) override { out.append(static_cast<const char*>(p), n); }
  void info(Console&) override {}
  void tap(int, int) override {}
  void next(int) override {}
  bool flash(const char*) override { return true; }
  void alert(int) override {}
  void play(const char*) override {}
  WallTime time() override { return {}; }
  void set_time(int64_t) override {}
  void flip() override {}
  void reboot() override {}
  bool freeze(const uint8_t*&, const Palette*&, const Overlay*&) override { return false; }
  void resume() override {}
  bool bench(int, uint32_t, BenchResult&) override { return false; }
  void end_bench() override {}
  bool tell(Console& c, const char* name, const char* args) override { return updater->tell(c, name, args); }
  bool command(Console&, const char* name, const char* args, const char*& error) override { return updater->command(name, args, error); }
  const char* help(int part) override { return part ? nullptr : Updater::help(); }
};

// A CYD: boots anew with the flash it has.
struct Cyd {
  Fake link;
  Network extra;
  Updater* updater = nullptr;
  Terminal terminal;
  Console console{terminal};

  Cyd() { boot(); }
  ~Cyd() { delete updater; }
  void boot(TimeTrust trust = TimeTrust::None) {
    delete updater;
    sim_clock(link.now);
    sim_clock_set(trust == TimeTrust::None ? 0 : (NOW_S - 7200) * 1000, trust);
    updater = new Updater(link, extra);
    updater->begin();
    terminal.updater = updater;
  }
  std::string say(const std::string& command) {
    terminal.out.clear();
    const std::string line = command + "\n";
    console.feed(reinterpret_cast<const uint8_t*>(line.data()), line.size(), link.now);
    return terminal.out;
  }
  bool shows(const std::string& command, const std::string& text) {
    const std::string s = say(command);
    if (s.find(text) != std::string::npos) return true;
    printf("no \"%s\" in:\n%s", text.c_str(), s.c_str());
    return false;
  }
  // Runs until the next attempt is over, and returns how long that waited.
  uint32_t next() {
    const uint32_t from = link.now;
    const int before = link.tries;
    uint32_t began = from;
    while (link.tries == before) began = link.now, updater->step(), link.pass(200);
    CHECK(!link.on && !link.room && !link.connected);
    CHECK(link.now - began < 150000);  // no network, however strange, holds it for longer
    return began - from;
  }
  void failed(const std::string& why) {
    next();
    CHECK(shows("wifi", "error " + why) && shows("wifi", "ago, failed"));
  }
  void worked(const std::string& result) {
    next();
    CHECK(shows("wifi", "ago, worked") && shows("wifi", "schedule " + result));
  }
};

bool on_time(const Cyd& c, int64_t off_s = 0) {
  const int64_t is = c.link.true_ms + c.link.now + off_s * 1000;
  return clock_now().trust == TimeTrust::Certain && std::abs(clock_now().unix_s - is / 1000) <= 1;
}

void good() {
  Cyd c;
  CHECK(c.shows("schedule", "copy built into") && c.shows("wifi", "last_try none"));
  c.link.answer = http(file(100));
  CHECK(c.next() < 11000 + 200);
  CHECK(on_time(c) && c.link.asked == 2);
  CHECK(c.shows("wifi", "ago, worked") && c.shows("wifi", "schedule new talks") && c.shows("wifi", "last_error none"));
  CHECK(c.shows("wifi", "heap 50000 before the last try, 20000 once joined, 12345 at least"));
  CHECK(c.shows("schedule", "copy downloaded, in slot 0") && c.shows("schedule", "talks 3"));
  CHECK(c.link.sent.find("GET /kalaspuff/cyd-firmware/schedule-data/schedule.bin HTTP/1.1\r\nHost: raw.githubusercontent.com\r\n") == 0);

  // Every half an hour from then on, off in between. The same one again writes nothing.
  const int stores = c.link.stores;
  const uint32_t pause = c.next();
  CHECK(pause >= 30 * MINUTE - 400 && pause <= 34 * MINUTE);
  CHECK(c.shows("wifi", "schedule unchanged") && c.link.stores == stores);

  // The next ones take turns, and each survives a restart.
  c.link.answer = http(file(200, 5));
  c.worked("new talks");
  CHECK(c.shows("schedule", "slot 1") && c.shows("schedule", "talks 5"));
  c.boot();
  CHECK(c.shows("schedule", "slot 1") && c.shows("schedule", "talks 5"));
  c.link.answer = http(file(300, 6));
  c.worked("new talks");
  CHECK(c.shows("schedule", "slot 0") && c.shows("schedule", "talks 6"));

  // Never back to an older one, nor to one that is older than the firmware's.
  for (const int newer : {200, 299, -1000}) {
    c.link.answer = http(file(newer));
    c.worked("older than ours, not used");
  }
  CHECK(c.shows("schedule", "talks 6"));

  // The largest that a file may be, in chunks of every kind.
  for (const size_t chunk : {size_t(1), size_t(1023), size_t(5000)}) {
    static int newer = 1000;
    c.link.answer = http(file(newer++, 180, std::string(240, 'x')));
    c.link.chunk = chunk, c.link.chunk_ms = 0;
    c.worked("new talks");
    CHECK(c.shows("schedule", "talks 180"));
  }
}

void networks() {
  {
    Cyd c;
    c.link.networks.clear();
    c.failed("40C3-legacy: not in range");
    // Longer and longer pauses, up to the usual one, and back to it once it works.
    uint32_t want = MINUTE;
    for (int i = 0; i < 9; i++, want = std::min(want * 2, 30 * MINUTE)) {
      const uint32_t pause = c.next();
      CHECK(pause + 400 >= want && pause <= want + want / 8 + 400);
      if (want >= 16 * MINUTE && i < 5) want = 15 * MINUTE;
    }
    CHECK(clock_now().trust == TimeTrust::None && c.link.asked == 0 && c.link.connects == 0);
    c.link.networks = {{"40C3-legacy", nullptr}};
    c.link.answer = http(file(1));
    c.worked("new talks");
    CHECK(c.shows("wifi", "error 40C3-legacy: not in range"));  // the last one, some time ago
    CHECK(c.next() >= 30 * MINUTE - 400);
  }
  {
    Cyd c;
    c.link.radio = "ESP_ERR_NO_MEM";
    c.failed("WiFi doesn't start: ESP_ERR_NO_MEM");
    CHECK(c.link.joins == 0);
  }
  {
    Cyd c;
    c.link.dhcp = "no address from DHCP";
    c.failed("40C3-legacy: no address from DHCP");
    CHECK(c.link.asked == 0);
  }
  {
    // The second network comes second, and only if the first doesn't work.
    Cyd c;
    c.link.answer = http(file(1));
    CHECK(c.shows("wifi set \"my net\" secret123", "ok") && c.link.saved == "my net/secret123");
    CHECK(c.say("wifi").find("secret123") == std::string::npos && c.shows("wifi", "my net with a password"));
    CHECK(c.next() < 400 && c.link.joins == 1);
    c.link.networks = {{"my net", nullptr}};
    c.worked("unchanged");
    c.link.networks.clear();
    c.failed("40C3-legacy: not in range; my net: not in range");
    CHECK(c.shows("wifi clear", "ok") && c.link.saved == "/");
    c.failed("40C3-legacy: not in range\n");

    for (const char* bad : {"wifi set", "wifi set \"\"", "wifi set 123456789012345678901234567890123", "wifi set a short", "wifi set a \"12345678", "wifi set a 12345678 b", "wifi off", "wifi try now", "wifi clear all"})
      CHECK(c.shows(bad, "err "));
    CHECK(c.shows("wifi set 12345678901234567890123456789012 " + std::string(63, 'p'), "ok"));
    CHECK(c.shows("wifi set x " + std::string(64, 'p'), "err "));
    CHECK(c.shows("help", "wifi try"));
  }
}

void low_memory() {
  Cyd c;
  c.link.answer = http(file(1));
  const auto refused = [&](const std::string& why) {
    c.failed(why);
    CHECK(c.link.held == 0 && c.shows("schedule", "built into"));
  };
  // Each stage is refused on its own, for the sum or for the largest block, and nothing after it is tried.
  c.link.memory = 35999;
  refused("WiFi: too little memory, 35999 bytes free (needs 36000), 20000 in one piece (needs 8000)");
  c.link.memory = 50000, c.link.block = 7999;
  refused("WiFi: too little memory, 50000 bytes free (needs 36000), 7999 in one piece (needs 8000)");
  CHECK(c.link.attempts == 0 && c.link.joins == 0);
  c.link.block = 20000, c.link.memory = 37999;
  refused("joining: too little memory, 7999 bytes free (needs 8000), 7999 in one piece (needs 2500)");
  CHECK(c.link.attempts == 1 && c.link.joins == 0);
  c.link.memory = 43999;
  refused("schedule: too little memory, 13999 bytes free");
  CHECK(c.link.dials == 0 && on_time(c));  // but the time is right
  c.link.memory = 50000;

  // The same from the console, for one try each.
  const auto squeezed = [&](const std::string& how, const std::string& why) {
    CHECK(c.shows("wifi try " + how, "ok"));
    refused(why);
    CHECK(c.link.now < 40 * MINUTE);  // it starts at once
  };
  const int dials = c.link.dials, joins = c.link.joins;
  squeezed("14001", "WiFi: too little memory, 35999");
  squeezed("99999 start", "WiFi: too little memory, 0 ");
  squeezed("12001 join", "joining: too little memory, 7999");
  CHECK(c.link.joins == joins);
  squeezed("6001 download", "schedule: too little memory, 13999");
  CHECK(c.link.dials == dials);
  for (const char* bad : {"0", "-5", "x", "5x", "99999999", "5000 now", "5000 start unchecked", "5000 join blindly", "5000 join unchecked 5"})
    CHECK(c.shows("wifi try " + std::string(bad), "err wifi try"));
  // Unchecked, it goes on with what there is. And the next one is a normal one again, soon.
  CHECK(c.shows("wifi try 19000 download unchecked", "ok"));
  c.worked("new talks");
  CHECK(c.link.held == 0);
}

void times() {
  {
    // One server lies: two others agree.
    Cyd c;
    c.link.server_off = {5000000, 0, 300, 0};
    c.link.answer = http(file(1));
    c.worked("new talks");
    CHECK(on_time(c));
  }
  {
    Cyd c;
    c.link.server_off = {0, 10000, 20000, 30000};
    c.failed("time: the servers disagree by 10 s");
    CHECK(clock_now().trust == TimeTrust::None && c.link.connects == 0);  // no time, no certificates
  }
  {
    Cyd c;
    c.link.server_error = {"no answer", "no answer", nullptr, "no DNS answer"};
    c.failed("time: only one server answered (time.google.com: no DNS answer)");
  }
  {
    Cyd c;
    c.link.server_error = {"no answer", "no answer", "no answer", "no answer"};
    c.failed("time: none of 4 servers was any good (time.google.com: no answer)");
    // A clock that was right goes on, and the schedule comes all the same.
    clock_set(c.link.true_ms + c.link.now);
    c.link.answer = http(file(1));
    c.failed("time: none of 4");
    CHECK(c.shows("wifi", "schedule new talks"));
  }
  {
    // All agree on another year.
    Cyd c;
    for (const int64_t days : {-365, 30, 3650}) {
      c.link.server_off = std::vector<int64_t>(4, days * 86400000);
      c.failed("time: none of 4 servers was any good (time.google.com: its time isn't in December 2026)");
      CHECK(clock_now().trust == TimeTrust::None);
    }
  }
  {
    // Answers that aren't answers.
    Cyd c;
    const std::vector<std::pair<std::string, std::function<void(uint8_t*, size_t&)>>> forgeries = {
        {"a short answer", [](uint8_t*, size_t& n) { n = 47; }},
        {"a short answer", [](uint8_t*, size_t& n) { n = 0; }},
        {"an answer to another question", [](uint8_t* p, size_t&) { p[31] ^= 1; }},
        {"not an NTP answer", [](uint8_t* p, size_t&) { p[0] = 4 << 3 | 3; }},
        {"not an NTP answer", [](uint8_t* p, size_t&) { p[0] = 7 << 3 | 4; }},
        {"it refuses", [](uint8_t* p, size_t&) { p[1] = 0; }},
        {"its clock isn't set", [](uint8_t* p, size_t&) { p[1] = 16; }},
        {"its clock isn't set", [](uint8_t* p, size_t&) { p[0] |= 0xC0; }},
        {"an answer without a time", [](uint8_t* p, size_t&) { memset(p + 40, 0, 8); }}};
    for (const auto& f : forgeries) {
      c.link.forge = f.second;
      c.failed("time: none of 4 servers was any good (time.google.com: " + f.first + ")");
    }
    CHECK(clock_now().trust == TimeTrust::None);
  }
  {
    // The time jumps by five hours: not believed at once, but if it stays there.
    Cyd c;
    c.link.answer = http(file(1));
    c.worked("new talks");
    c.link.server_off = std::vector<int64_t>(4, 5 * 3600000);
    c.failed("time: it jumped by 18000 s");
    CHECK(on_time(c) && c.shows("wifi", "schedule unchanged"));
    c.link.server_off = std::vector<int64_t>(4, 0);  // it was a lie
    c.worked("unchanged");
    c.link.server_off = std::vector<int64_t>(4, -3 * 3600000);
    c.failed("time: it jumped by -10800 s");
    CHECK(on_time(c));
    c.worked("unchanged");
    CHECK(on_time(c, -3 * 3600));
  }
  {
    // Every NTP server lies from the start. The date that comes over HTTPS can't.
    Cyd c;
    c.link.server_off = std::vector<int64_t>(4, 5 * 3600000);
    c.link.answer = http(file(1), "HTTP/1.1 200 OK\r\nDate: Sun, 27 Dec 2026 13:00:12 GMT\r\n");
    c.failed("time: it was wrong by 1");
    CHECK(std::abs(clock_now().unix_s - NOW_S) < 30);
    CHECK(c.shows("wifi", "schedule new talks"));
  }
  {
    // Someone set the clock wrong by hand: the next attempt puts it right.
    Cyd c;
    clock_set((NOW_S + 7200) * 1000);
    c.link.answer = http(file(1));
    c.worked("new talks");
    CHECK(on_time(c));
    clock_set((NOW_S + 9999) * 1000);
    c.worked("unchanged");
    CHECK(on_time(c));
  }
  {
    // Someone looks at a clock that nobody set: it tries sooner, but not all the time.
    Cyd c;
    c.link.networks.clear();
    c.next(), c.next(), c.next(), c.next(), c.next();
    const uint32_t from = c.link.now;
    const int before = c.link.attempts;
    while (c.link.now - from < 5 * MINUTE) want_time(), c.updater->step(), c.link.pass(200);
    CHECK(c.link.attempts - before >= 7 && c.link.attempts - before <= 9);
    CHECK(c.shows("wifi try", "ok") && c.next() < 400);
  }
}

void downloads() {
  const Bytes fine = file(50);
  Cyd c;
  c.link.answer = http(file(1, 4));
  c.worked("new talks");
  const auto kept = [&] { return c.shows("schedule", "copy downloaded, in slot 0") && c.shows("schedule", "talks 4"); };
  const auto refused = [&](const std::string& answer, const std::string& why) {
    c.link.answer = answer;
    c.failed("schedule: " + why);
    CHECK(kept() && on_time(c));
    c.boot();  // whatever is in the other slot now
    CHECK(kept());
    clock_set(c.link.true_ms + c.link.now);
  };

  // The captive portal. Without its own certificate it can't even answer.
  const std::string html = "<html><script>location='http://portal.example/login'</script>" + std::string(3000, ' ') + "</html>";
  refused(http(Bytes(html.begin(), html.end())), "not a schedule");
  refused("HTTP/1.1 302 Found\r\nLocation: http://portal.example/\r\nContent-Length: 0\r\n\r\n", "HTTP 302");
  refused("HTTP/1.1 511 Network Authentication Required\r\n\r\n" + html, "HTTP 511");
  refused(html + "\n", "not an HTTP answer");
  refused("SSH-2.0-OpenSSH\r\n", "not an HTTP answer");
  refused("", "no HTTP answer");
  refused("HTTP/1.1 200 OK\r\nContent-Le", "no HTTP answer");
  refused("HTTP/1.1 200 OK\r\n\r\n" + html, "HTTP without a length");
  refused("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nContent-Length: 500\r\n\r\n", "a strange HTTP encoding");
  for (const char* length : {"-1", "99999999999999999999", "0x100", "", "12, 13"}) refused("HTTP/1.1 200 OK\r\nContent-Length: " + std::string(length) + "\r\n\r\n" + html, "a strange HTTP length");
  refused("HTTP/1.1 200 OK\r\nContent-Length: 500\r\ncontent-length: 600\r\n\r\n" + html, "a strange HTTP length");
  refused("HTTP/1.1 200 OK\r\nContent-Length: 61441\r\n\r\n" + std::string(61441, '4'), "61441 bytes can't be one");
  refused("HTTP/1.1 200 OK\r\nContent-Length: 19\r\n\r\n" + std::string(19, '4'), "19 bytes can't be one");
  refused("HTTP/1.1 200 OK\r\n" + std::string(100000, 'x'), "an endless HTTP head");
  {
    std::string endless = "HTTP/1.1 200 OK\r\n";
    while (endless.size() < 100000) endless += "X: y\r\n";
    refused(endless, "an endless HTTP head");
  }

  // Truncated, and hanging rather than closing.
  const std::string whole = http(file(60, 100, "A long title that fills some blocks "));
  refused(whole.substr(0, whole.size() - 1), "only ");
  refused(whole.substr(0, 3000), "only ");
  c.link.hangs = true;
  refused(whole.substr(0, 3000), "only ");
  CHECK(c.next() > 0 && c.shows("wifi", "bytes came in time"));
  c.link.hangs = false;
  // A byte a second.
  c.link.chunk = 1, c.link.chunk_ms = 1000;
  refused(whole, "no HTTP answer");
  c.link.chunk = 700, c.link.chunk_ms = 5;

  // Corrupt: any bit of it.
  Rng rng(5);
  for (int i = 0; i < 60; i++) {
    Bytes b = fine;
    b[rng.below(uint32_t(b.size()))] ^= uint8_t(1 << rng.below(8));
    c.link.answer = http(b);
    c.next();
    CHECK(c.say("wifi").find("ago, failed") != std::string::npos || c.shows("wifi", "older than ours"));
    CHECK(kept());
  }
  // With a right checksum but wrong inside, without talks, or from the future.
  Bytes b = fine;
  b[20 + 3 + 14] = 9;
  seal(b);
  refused(http(b), "invalid talk");
  refused(http(file(70, 0)), "it has no talks");
  refused(http(file(86400 * 9)), "it comes from the future");
  b = fine;
  b.push_back(0);
  refused(http(b), "wrong size");
  b = fine;
  b[4] = 2;
  refused(http(b), "unknown version");

  // TLS and the certificate's dates.
  for (const char* why : {"the certificate isn't trusted: a captive portal?", "TLS failed (-0x7780)"}) {
    c.link.tls = why;
    refused(http(fine), why);
    CHECK(c.link.sent.empty());
  }
  c.link.tls = nullptr;
  const Link::Validity valid = c.link.valid;
  c.link.valid.to = NOW_S - 1;
  refused(http(fine), "the certificate has expired");
  c.link.valid = {NOW_S + 30 * 86400, NOW_S + 60 * 86400};
  refused(http(fine), "the certificate isn't valid yet");
  CHECK(c.link.sent.empty());
  c.link.valid = valid;

  // The effects go on when there's nobody to talk to.
  const int before = c.link.connects;
  c.link.phone = "no DNS answer for the server";
  refused(http(fine), "no DNS answer for the server");
  c.link.phone = nullptr;
  c.link.roomy = false;
  refused(http(fine), "the display was busy");
  CHECK(c.link.connects == before);
  c.link.roomy = true;
  // Someone reads the talks for a while: the connection is made anew after that.
  c.link.room_ms = 30000, c.link.dials = 0;
  refused(http(b), "unknown version");
  CHECK(c.link.dials == 2);
  c.link.room_ms = 1500;
  // Someone taps during the download: it gives up, and tries again a minute later, however often.
  c.link.tapped = true;
  for (int i = 0; i < 4; i++) {
    c.link.answer = whole.substr(0, 3000);
    c.failed("schedule: only ");
    CHECK(c.shows("wifi", "; someone tapped"));
  }
  CHECK(c.next() <= MINUTE + MINUTE / 8 + 400);
  c.link.tapped = false;
  c.link.flash_works = false;
  refused(http(fine), "the flash can't be written");
  c.link.flash_works = true;

  // And after all of that it still takes a good one.
  c.link.answer = http(fine);
  c.worked("new talks");
  CHECK(c.shows("schedule", "copy downloaded, in slot 1"));
}

void power_cuts() {
  // At any point of the third download: the second one is there afterwards, and the third comes later.
  const std::string first = http(file(1, 4)), second = http(file(2, 5)), third = http(file(3, 150, "A title of some length to fill blocks"));
  int cuts = 0;
  for (int after = 0;; after++) {
    Cyd c;
    c.link.answer = first;
    c.worked("new talks");
    c.link.answer = second;
    c.worked("new talks");
    c.link.answer = third;
    c.link.stores = 0, c.link.cut_after = after;
    bool cut = false;
    try {
      c.next();
    } catch (const PowerCut&) {
      cut = true, cuts++;
    }
    c.link.cut_after = -1;
    c.link.on = c.link.room = c.link.connected = false;
    c.boot(TimeTrust::Uncertain);
    CHECK(c.shows("schedule", cut ? "talks 5" : "talks 150"));
    c.worked(cut ? "new talks" : "unchanged");
    CHECK(c.shows("schedule", "talks 150"));
    if (!cut) break;
  }
  CHECK(cuts >= 8);
}

// The talks screen shows what came.
void on_screen() {
  Cyd c;
  c.link.answer = http(file(100, 1, "Fresh"));
  c.worked("new talks");
  std::vector<uint8_t> pixels(size_t(W) * H);
  std::vector<uint64_t> memory(ARENA_BYTES / 8);
  Canvas canvas{pixels.data()};
  Arena arena(memory.data(), ARENA_BYTES);
  Palette pal{};
  Rng rng(1);
  TalksScreen screen;
  FrameCtx ctx{0, 0, rng, arena};
  screen.open(ctx, canvas, pal, clock_now());
  screen.frame(ctx, canvas, pal, clock_now());
  screen.tap(200, 50);
  screen.frame(ctx, canvas, pal, clock_now());
  CHECK(screen.view() == TalksScreen::View::Hall && screen.shown_talk() == 0);
  talks_use_schedule(nullptr);
}

void noise() {
  CHECK(http_date("Fri, 25 Dec 2026 21:52:19 GMT") == 1798235539);
  CHECK(http_date("Thu, 01 Jan 1970 00:00:00 GMT") == 0 && http_date("Tue, 29 Feb 2028 12:00:00 GMT") == 1835438400);
  for (const char* bad : {"", "Fri", "Fri, 25 Dec 2026 21:52:19", "Fri, 25 Foo 2026 21:52:19 GMT", "Fri, 25 anF 2026 21:52:19 GMT", "Fri, 99 Dec 2026 21:52:19 GMT", "Fri, 25 Dec 2026 99:52:19 GMT", "%s%s%s%n"})
    CHECK(http_date(bad) == 0);
  Rng rng(9);
  const std::string seed = "HTTP/1.1 200 OK\r\nDate: Fri, 25 Dec 2026 21:52:19 GMT\r\nContent-Length: 13166\r\nX: y\r\n\r\n";
  for (int round = 0; round < 30000; round++) {
    std::string s = seed;
    for (uint32_t n = 1 + rng.below(6); n--;) {
      const size_t at = rng.below(uint32_t(s.size()));
      if (rng.below(3)) s[at] = char(rng.below(256));
      else if (rng.below(2)) s.erase(at, rng.below(20));
      else s.insert(at, std::string(rng.below(200), char(rng.below(256))));
      if (s.empty()) s = "\n";
    }
    HttpHead head;
    for (const char ch : s)
      if (head.feed(ch)) break;
    CHECK(head.length() >= -1 && head.length() <= 1000000000 && head.status() >= 0 && head.status() <= 999);
    uint8_t reply[NTP_BYTES];
    for (uint8_t& b : reply) b = uint8_t(rng.below(256));
    int64_t t = 0;
    CHECK(ntp_reply(reply, rng.below(NTP_BYTES + 1), 1, t) != nullptr);
  }
}

}  // namespace

// Whatever crashes us may still be in the air when we are back.
void crashes() {
  const auto about = [](uint32_t is, uint32_t want) { return is + 400 >= want && is <= want + 400; };
  Cyd c;
  c.link.networks.clear();
  CHECK(c.say("wifi").find("waiting") == std::string::npos);
  // Each try crashes: 10 s, 5 minutes, then 30 again and again.
  for (const uint32_t want : {Updater::FIRST_MS, 5 * MINUTE, 30 * MINUTE, 30 * MINUTE, 30 * MINUTE}) {
    c.boot();
    if (c.link.crashed == 1) CHECK(c.shows("wifi", "on again in 5 min") && c.shows("wifi", "waiting longer, after 1 restart by a crash"));
    if (c.link.crashed == 2) CHECK(c.shows("wifi", "on again in 30 min") && c.shows("wifi", "waiting longer, after 2 restarts in a row by a crash"));
    CHECK(about(c.next(), want));
    CHECK(c.say("wifi").find("waiting") == std::string::npos);  // it has tried
    c.link.crashed++;
  }

  // Who looks at a clock that isn't certain gets a try at once after one crash, but not after two.
  for (const int before : {1, 2}) {
    c.link.crashed = before;
    c.boot();
    const uint32_t from = c.link.now;
    const int tries = c.link.tries;
    while (c.link.tries == tries && c.link.now - from < 40 * MINUTE) want_time(), c.updater->step(), c.link.pass(200);
    CHECK(before == 1 ? c.link.now - from < MINUTE : c.link.now - from >= 30 * MINUTE);
  }
  // The console does.
  c.boot();
  c.say("wifi try");
  CHECK(c.next() < 400);

  // Another crash within the hour counts on, one after it starts anew.
  c.link.crashed = 2;
  c.boot();
  const uint32_t from = c.link.now;
  while (c.link.now - from < 59 * MINUTE) c.updater->step(), c.link.pass(200);
  CHECK(c.link.crashed == 2);
  while (c.link.now - from < 75 * MINUTE) c.updater->step(), c.link.pass(200);
  CHECK(c.link.crashed == 0);
}

int main() {
  good();
  crashes();
  networks();
  low_memory();
  times();
  downloads();
  power_cuts();
  on_screen();
  noise();
  return check_result();
}
