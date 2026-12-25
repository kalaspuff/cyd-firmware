// The desktop simulator: runs the same portable code as the device, and writes what it shows.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "clock.h"
#include "core/runner.h"
#include "net/net.h"
#include "png.h"
#include "schedule/schedule.h"
#include "ui/talks.h"

namespace {

const char USAGE[] = R"(build/sim [options]: runs the firmware's loop and writes what it shows.
Times are milliseconds since the start. Folders are created as needed.

  --list            print the effects' names and exit
  --effect NAME     play only this effect, rather than the whole loop, and without texts
  --from MS         the first frame to write (0); what comes before is still simulated
  --to MS           the last frame to write (10000)
  --fps N           frames per second (25)
  --shot FILE.png   write the last frame
  --sheet FILE.png  write a contact sheet of 16 frames, spread evenly over the time range
  --count N         that many frames on the contact sheet
  --frames DIR      write every frame as DIR/0001200.png, named for its time
  --gif FILE.gif    write an animation, with ffmpeg
  --mp4 FILE.mp4    the same as a video
  --scale N         enlarge --shot and --frames N times
  --tap MS:X,Y      tap the screen; may be given several times
  --next MS[:NAME]  play the next effect, with that transition: iris, blinds, wipe, tiles, dissolve, cube, flash
  --flash MS[:TEXT] show a text
  --alert MS[:MINUTES]  announce the next talks, as if they started in 10 minutes
  --now TIME        the wall clock at 0 ms (2026-12-27T14:20:00+01:00)
  --trust TRUST     how far the clock can be trusted: certain (default), uncertain or none
  --wifi            as if the CYD were looking for the WiFi
  --schedule FILE   the talks, instead of the built-in ones (see tools/schedule/build.py)
  --seed N          the random seed (1)
)";

[[noreturn]] void die(const std::string& message) {
  fprintf(stderr, "sim: %s\n", message.c_str());
  exit(2);
}

long number(const std::string& option, const char* text, long lo, long hi) {
  char* end;
  const long v = strtol(text, &end, 10);
  if (end == text || *end || v < lo || v > hi) die(option + " needs a number from " + std::to_string(lo) + " to " + std::to_string(hi));
  return v;
}

// 2026-12-27T14:20:00+01:00, or with Z.
int64_t parse_iso(const std::string& s) {
  int y, mo, d, h, mi, sec, used = 0, offset = 0;
  if (sscanf(s.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d%n", &y, &mo, &d, &h, &mi, &sec, &used) != 6) die("--now needs a time like 2026-12-27T14:20:00+01:00");
  const std::string zone = s.substr(size_t(used));
  if (zone != "Z") {
    int zh, zm;
    char sign;
    if (zone.size() != 6 || sscanf(zone.c_str(), "%c%2d:%2d", &sign, &zh, &zm) != 3 || (sign != '+' && sign != '-')) die("--now needs a time zone, like +01:00 or Z");
    offset = (sign == '-' ? -1 : 1) * (zh * 3600 + zm * 60);
  }
  // Days since 1970, counting years from March.
  const int64_t yy = mo <= 2 ? y - 1 : y, doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int64_t days = yy * 365 + yy / 4 - yy / 100 + yy / 400 + doy - 719468;
  return days * 86400 + h * 3600 + mi * 60 + sec - offset;
}

// What the display shows.
Image picture(const Canvas& canvas, const Palette& pal, const Overlay& overlay, int scale) {
  uint16_t colors[Overlay::COLORS], shown[W];
  for (int i = 0; i < Overlay::COLORS; i++) colors[i] = Overlay::rgb565(i);
  Image image(W * scale, H * scale);
  uint8_t* out = image.rgb.data();
  for (int y = 0; y < H * scale; y++) {
    if (y % scale == 0) {
      for (int x = 0; x < W; x++) shown[x] = pal.rgb565[canvas.px[y / scale * W + x]];
      overlay.paint(y / scale, shown, colors);
    }
    for (int x = 0; x < W * scale; x++) {
      const int c = shown[x / scale];
      const int r = c >> 11, g = c >> 5 & 63, b = c & 31;
      *out++ = uint8_t(r << 3 | r >> 2);
      *out++ = uint8_t(g << 2 | g >> 4);
      *out++ = uint8_t(b << 3 | b >> 2);
    }
  }
  return image;
}

// Frames at half size, side by side.
struct Sheet {
  static constexpr int GAP = 4, CW = W / 2, CH = H / 2;
  int columns, count, placed = 0;
  Image image;
  explicit Sheet(int n)
      : columns(std::min(n, 4)), count(n),
        image(GAP + columns * (CW + GAP), GAP + (n + columns - 1) / columns * (CH + GAP)) {
    std::fill(image.rgb.begin(), image.rgb.end(), uint8_t(128));
  }
  void add(const Image& frame) {
    const int x0 = GAP + placed % columns * (CW + GAP), y0 = GAP + placed / columns * (CH + GAP);
    placed++;
    for (int y = 0; y < CH; y++)
      for (int x = 0; x < CW; x++)
        for (int c = 0; c < 3; c++) {
          auto at = [&](int i, int j) { return int(frame.rgb[size_t(((y * 2 + j) * W + x * 2 + i) * 3 + c)]); };
          image.rgb[size_t(((y0 + y) * image.w + x0 + x) * 3 + c)] = uint8_t((at(0, 0) + at(1, 0) + at(0, 1) + at(1, 1) + 2) / 4);
        }
  }
};

void make_parent(const std::string& path) {
  const auto parent = std::filesystem::path(path).parent_path();
  if (!parent.empty()) std::filesystem::create_directories(parent);
}

FILE* ffmpeg(const std::string& path, long fps, const char* options) {
  make_parent(path);
  if (path.find('\'') != std::string::npos) die("no quotes in file names, please");
  const std::string cmd = "ffmpeg -v error -y -f rawvideo -pix_fmt rgb24 -s 320x240 -r " + std::to_string(fps) + " -i - " + options + " '" + path + "'";
  FILE* f = popen(cmd.c_str(), "w");
  if (!f) die("can't run ffmpeg");
  return f;
}

struct Event {
  uint32_t t_ms;
  enum { Tap, Next, Flash, Alert } what;
  int x, y;
  std::string text;
};

}  // namespace

int main(int argc, char** argv) {
  std::string effect, shot, sheet_path, frames, gif, mp4;
  long from = 0, to = 10000, fps = 25, count = 16, scale = 1, seed = 1;
  int64_t now = parse_iso("2026-12-27T14:20:00+01:00");
  TimeTrust trust = TimeTrust::Certain;
  std::vector<Event> events;

  for (int i = 1; i < argc; i++) {
    const std::string a = argv[i];
    if (a == "--help" || a == "-h") return fputs(USAGE, stdout), 0;
    if (a == "--wifi") {
      net::set_looking(true);
      continue;
    }
    if (a == "--list") {
      for (int k = 0; k < EFFECT_COUNT; k++) printf("%s\n", EFFECTS[k]->name());
      return 0;
    }
    if (i + 1 >= argc) die("unknown option or missing value: " + a + " (see --help)");
    const char* v = argv[++i];
    if (a == "--effect") effect = v;
    else if (a == "--from") from = number(a, v, 0, 86400000);
    else if (a == "--to") to = number(a, v, 0, 86400000);
    else if (a == "--fps") fps = number(a, v, 1, 1000);
    else if (a == "--count") count = number(a, v, 1, 400);
    else if (a == "--scale") scale = number(a, v, 1, 8);
    else if (a == "--seed") seed = number(a, v, 0, 0x7FFFFFFF);
    else if (a == "--shot") shot = v;
    else if (a == "--sheet") sheet_path = v;
    else if (a == "--frames") frames = v;
    else if (a == "--gif") gif = v;
    else if (a == "--mp4") mp4 = v;
    else if (a == "--now") now = parse_iso(v);
    else if (a == "--schedule") {
      static std::vector<char> bytes;
      static schedule::Schedule talks;
      std::ifstream in(v, std::ios::binary);
      bytes.assign(std::istreambuf_iterator<char>(in), {});
      const schedule::Error error = talks.open(bytes.data(), bytes.size());
      if (error != schedule::Error::None) die(std::string(v) + ": " + schedule::error_name(error));
      talks_use_schedule(&talks);
    } else if (a == "--trust") {
      const std::string t = v;
      if (t == "certain") trust = TimeTrust::Certain;
      else if (t == "uncertain") trust = TimeTrust::Uncertain;
      else if (t == "none") trust = TimeTrust::None;
      else die("--trust is certain, uncertain or none");
    } else if (a == "--tap") {
      Event tap{};
      int used = 0;
      if (sscanf(v, "%u:%d,%d%n", &tap.t_ms, &tap.x, &tap.y, &used) != 3 || v[used]) die("--tap needs MS:X,Y");
      events.push_back(tap);
    } else if (a == "--alert") {
      const std::string s = v, at = s.substr(0, s.find(':'));
      events.push_back({uint32_t(number(a, at.c_str(), 0, 86400000)), Event::Alert, at == s ? 10 : int(number(a, v + at.size() + 1, 1, 99)), 0, ""});
    } else if (a == "--next" || a == "--flash") {
      const std::string s = v, at = s.substr(0, s.find(':'));
      Event e{uint32_t(number(a, at.c_str(), 0, 86400000)), a == "--next" ? Event::Next : Event::Flash, 0, 0, s.substr(std::min(s.size(), at.size() + 1))};
      if (e.what == Event::Next && !e.text.empty()) {
        for (int k = 1; overlay_name(k); k++)
          if (e.text == overlay_name(k)) e.x = k;
        if (!e.x) die("no transition is called " + e.text + " (see --help)");
      }
      events.push_back(e);
    } else {
      die("unknown option: " + a + " (see --help)");
    }
  }
  if (to < from) die("--to is before --from");

  std::vector<Effect*> effects;
  for (int k = 0; k < EFFECT_COUNT; k++)
    if (effect.empty() || effect == EFFECTS[k]->name()) effects.push_back(EFFECTS[k]);
  if (effects.empty()) die("no effect is called " + effect + " (see --list)");
  std::stable_sort(events.begin(), events.end(), [](const Event& a, const Event& b) { return a.t_ms < b.t_ms; });

  static uint8_t pixels[W * H];
  alignas(8) static uint8_t scratch[ARENA_BYTES];
  Arena arena(scratch, sizeof scratch);
  Runner runner(Canvas{pixels}, arena, uint32_t(seed), effects.data(), int(effects.size()));

  runner.hold(!effect.empty());

  if (!frames.empty()) std::filesystem::create_directories(frames);
  FILE* gif_pipe = gif.empty() ? nullptr : ffmpeg(gif, fps, "-vf 'split[a][b];[a]palettegen[p];[b][p]paletteuse=dither=none'");
  FILE* mp4_pipe = mp4.empty() ? nullptr : ffmpeg(mp4, fps, "-vf scale=iw*2:ih*2:flags=neighbor -pix_fmt yuv420p -crf 16");

  // Frame n is shown at n * 1000 / fps. The sheet's frames are spread over the range.
  const long first = (from * fps + 999) / 1000, last = std::max(first, to * fps / 1000);
  count = std::min(count, last - first + 1);
  Sheet sheet(int(std::max(1L, count)));
  auto on_sheet = [&](long n) {
    return sheet.placed < count && n - first >= (count > 1 ? (last - first) * sheet.placed / (count - 1) : 0);
  };

  sim_clock_set(now * 1000, trust);
  size_t next_event = 0;
  double busy_us = 0, worst_us = 0;
  long drawn = 0, written = 0;
  const char* playing = "";
  int over = 0;
  for (long n = 0; n <= last; n++) {
    const uint32_t t = uint32_t(n * 1000 / fps);
    sim_clock(t);
    for (; next_event < events.size() && events[next_event].t_ms <= t; next_event++) {
      const Event& e = events[next_event];
      if (e.what == Event::Tap) runner.tap(e.x, e.y);
      else if (e.what == Event::Next) runner.next(e.x);
      else if (e.what == Event::Alert) runner.announce(e.x);
      else if (!runner.flash(e.text.empty() ? nullptr : e.text.c_str())) die("too long for the screen: " + e.text);
    }
    const auto before = std::chrono::steady_clock::now();
    const Palette& pal = runner.frame(t, clock_now());
    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - before).count();
    busy_us += us, worst_us = std::max(worst_us, us), drawn++;
    if (arena.overflowed) die(std::string(runner.playing()) + " asked for more than the arena's 40 KB");
    if (strcmp(playing, runner.playing())) printf("%7u ms  %s\n", t, playing = runner.playing());
    if (over != runner.overlay().kind && (over = runner.overlay().kind)) printf("%7u ms  %s\n", t, overlay_name(over));

    if (n < first) continue;
    if (!frames.empty()) {
      char name[24];
      snprintf(name, sizeof name, "/%07u.png", t);
      if (!write_png(frames + name, picture(runner.canvas(), pal, runner.overlay(), int(scale)))) die("can't write to " + frames);
      written++;
    }
    if (!shot.empty() && n == last) {
      make_parent(shot);
      if (!write_png(shot, picture(runner.canvas(), pal, runner.overlay(), int(scale)))) die("can't write " + shot);
    }
    const bool sheeted = !sheet_path.empty() && on_sheet(n);
    if (!sheeted && !gif_pipe && !mp4_pipe) continue;
    const Image image = picture(runner.canvas(), pal, runner.overlay(), 1);
    if (sheeted) sheet.add(image);
    for (FILE* pipe : {gif_pipe, mp4_pipe})
      if (pipe && fwrite(image.rgb.data(), 1, image.rgb.size(), pipe) != image.rgb.size()) die("ffmpeg stopped");
  }

  if (!sheet_path.empty()) {
    make_parent(sheet_path);
    if (!write_png(sheet_path, sheet.image)) die("can't write " + sheet_path);
  }
  for (FILE* pipe : {gif_pipe, mp4_pipe})
    if (pipe && pclose(pipe)) die("ffmpeg failed");
  printf("%ld frames, %.0f us each on this computer, %.0f us at worst\n", drawn, busy_us / double(drawn), worst_us);
  if (written) printf("%ld pictures in %s\n", written, frames.c_str());
  return 0;
}
