#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "check.h"
#include "core/console.h"
#include "core/rng.h"
#include "core/wire.h"

namespace {

std::vector<uint8_t> unpack(const uint8_t* p, size_t n) {
  std::vector<uint8_t> out;
  while (n) {
    const size_t c = *p++;
    n--;
    if (c < 128) {
      CHECK(n >= c + 1);
      out.insert(out.end(), p, p + c + 1);
      p += c + 1, n -= c + 1;
    } else {
      CHECK(n >= 1);
      out.insert(out.end(), c - 125, *p++);
      n--;
    }
  }
  return out;
}

void rle() {
  Rng rng(3);
  for (int round = 0; round < 300; round++) {
    std::vector<uint8_t> in(rng.below(4000)), out;
    const uint32_t kinds = 1 + rng.below(4);
    for (uint8_t& v : in) v = uint8_t(rng.below(kinds) * 7);
    for (size_t at = 0; at < in.size();) {
      std::vector<uint8_t> packed(2 + rng.below(300));
      size_t taken = 0;
      const size_t n = rle_pack(in.data() + at, in.size() - at, packed.data(), packed.size(), taken);
      CHECK(n <= packed.size() && taken > 0);
      const auto part = unpack(packed.data(), n);
      CHECK(part.size() == taken);
      out.insert(out.end(), part.begin(), part.end());
      at += taken;
    }
    CHECK(in == out);
  }
}

struct Device final : ConsoleDevice {
  std::string out;
  std::vector<uint8_t> pixels = std::vector<uint8_t>(size_t(W) * H);
  Palette palette{};
  int taps = 0, resumed = 0, frozen = 0;
  int64_t set = 0;
  void write(const void* p, size_t n) override { out.append(static_cast<const char*>(p), n); }
  void info(Console& c) override { c.line("version test"), c.line("fps 1"); }
  void tap(int, int) override { taps++; }
  int kind = -1;
  std::string text;
  Overlay overlay;
  void next(int k) override { kind = k; }
  bool flash(const char* t) override { return text = t ? t : "any", text.size() < 30; }
  int minutes = 0;
  void alert(int m) override { minutes = m; }
  void play(const char*) override {}
  WallTime time() override { return {set, set ? TimeTrust::Certain : TimeTrust::None}; }
  void set_time(int64_t t) override { set = t; }
  void flip() override {}
  void reboot() override {}
  bool freeze(const uint8_t*& c, const Palette*& p, const Overlay*& o) override { return c = pixels.data(), p = &palette, o = &overlay, ++frozen; }
  void resume() override { resumed++; }
  bool bench(int, uint32_t, BenchResult& r) override { return r = {1500, 12345, 23456, 50, 2000000, 5008}, true; }
  void end_bench() override {}
};

}  // namespace

int main() {
  CHECK(crc16("123456789", 9) == 0x29B1 && crc32("123456789", 9) == 0xCBF43926);
  CHECK(crc32("6789", 4, crc32("12345", 5)) == 0xCBF43926);
  rle();

  Device d;
  for (size_t i = 0; i < d.pixels.size(); i++) d.pixels[i] = uint8_t(i * i >> 9);
  Console console(d);
  uint32_t now = 0;
  auto say = [&](const std::string& text) {
    d.out.clear();
    console.feed(reinterpret_cast<const uint8_t*>(text.data()), text.size(), now);
    return d.out;
  };
  auto frame = [&](const std::string& body) {
    char crc[8];
    snprintf(crc, sizeof crc, "~%04x ", crc16(body.data(), body.size()));
    return crc + body + "\n";
  };

  CHECK(say("info\r\n") == "version test\nfps 1\nok\n");
  CHECK(say("tap 10 20\n") == "ok\n" && d.taps == 1);
  for (const char* bad : {"tap 10\n", "tap 320 0\n", "tap 1 2 3\n", "tap -1 2\n", "tap 99999999999999999999 1\n", "fx nothing\n",
                          "time 5\n", "next nothing\n", "alert 0\n", "alert 100\n", "alert soon\n", "flash A TEXT THAT IS LONGER THAN THE SCREEN\n", "nonsense\n", "pull 0\n", "bench 5\n"})
    CHECK(say(bad).rfind("err ", 0) == 0);
  CHECK(say(std::string(500, 'x') + "\n").empty() && say("\n").empty());
  CHECK(say("time 1798379600\n") == "ok\n" && say("time\n") == "1798379600 certain\nok\n");
  CHECK(say("bench\n").find("avg 12.3 ms  worst 23.4 ms  25.0 fps  arena 5008") != std::string::npos);

  CHECK(say("next\n") == "ok\n" && d.kind == 0 && say("next cube\n") == "ok\n" && d.kind == Overlay::Cube);
  CHECK(say("next flash\n") == "ok\n" && d.kind == Overlay::Text);
  CHECK(say("flash\n") == "ok\n" && d.text == "any" && say("flash  Hello you \n") == "ok\n" && d.text == "Hello you");

  CHECK(say("alert\n") == "ok\n" && d.minutes == 10 && say("alert 5\n") == "ok\n" && d.minutes == 5);

  // With a checksum. The second time only the answer is repeated.
  CHECK(say("garbage" + frame("7 tap 1 2")) == frame("7 ok 0") && d.taps == 2);
  CHECK(say(frame("7 tap 1 2")) == frame("7 ok 0") && d.taps == 2);
  CHECK(say(frame("8 tap 1 2")) == frame("8 ok 0") && d.taps == 3);
  CHECK(say(frame("9 tap x")) == say(frame("9 tap x")) && d.out.find("err") != std::string::npos);
  CHECK(say("~0000 10 tap 1 2\n").empty() && say("~\n").empty() && say("~zzzz 1 tap 1 2\n").empty() && d.taps == 3);
  CHECK(say(frame("11 info")) == frame("11 version test") + frame("11 fps 1") + frame("11 ok 2"));

  // A picture: bare, with a mask, with a text over a canvas with a free color, and over one without.
  for (int with = 0; with < 4; with++) {
    d.overlay = {};
    if (with == 1) d.overlay.kind = Overlay::Iris, d.overlay.amount = 100, d.overlay.color = color::Teal;
    if (with >= 2) d.overlay.kind = Overlay::Text, d.overlay.top = 30, d.overlay.text.set("CYBER");
    if (with == 2)
      for (uint8_t& p : d.pixels) p = p == 200 ? 201 : p;
    if (with == 3)
      for (size_t i = 0; i < 256; i++) d.pixels[i] = uint8_t(i);
    const int yellow = with == 2 ? 200 : color::Yellow;
    Palette palette = d.palette;
    if (with >= 2) palette.set(yellow, 0xF3, 0xEC, 0x19);
    uint8_t colors[Overlay::COLORS];
    for (int i = 0; i < 16; i++) colors[i] = uint8_t(i);
    colors[Overlay::LOGO_YELLOW] = uint8_t(yellow);

    const auto* p = reinterpret_cast<const uint8_t*>(palette.rgb565);
    std::vector<uint8_t> want(p, p + 512), got;
    want.insert(want.end(), d.pixels.begin(), d.pixels.end());
    for (int y = 0; y < H; y++) d.overlay.paint(y, &want[512 + size_t(y) * W], colors);
    char header[32];
    snprintf(header, sizeof header, "%u %08x", unsigned(want.size()), unsigned(crc32(want.data(), want.size())));
    CHECK(say("shot\n") == std::string(header) + "\nok\n");
    for (int n = 0; got.size() < want.size() && !check_failures; n++) {
      const std::string pull = "pull " + std::to_string(n) + "\n";
      const std::string packet = say(pull);
      CHECK(packet.size() > 16 && packet.size() <= 1024);
      CHECK(say(pull) == packet);
      CHECK(say("pull " + std::to_string(n + 2) + "\n").rfind("err", 0) == 0);
      const auto part = unpack(reinterpret_cast<const uint8_t*>(packet.data()) + 16, packet.size() - 16);
      got.insert(got.end(), part.begin(), part.end());
    }
    CHECK(got == want);
  }
  CHECK(d.resumed == 0 && say("resume\n") == "ok\n" && d.resumed == 1);
  say("shot\n");
  now += 5000;
  say("pull 0\n");
  now += 5000;
  console.tick(now);
  CHECK(d.resumed == 1);
  now += 5000;
  console.tick(now);
  CHECK(d.resumed == 2);

  // Anything at all may come in.
  Rng rng(9);
  for (int i = 0; i < 200000; i++) {
    const uint8_t byte = rng.below(20) ? uint8_t(rng.next()) : '\n';
    console.feed(&byte, 1, now);
  }
  return check_result();
}
