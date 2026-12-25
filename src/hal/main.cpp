// The device: core 1 draws, core 0 sends to the display, reads touch and button, and answers the
// serial console.
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_task_wdt.h>

#include <atomic>

#include "core/console.h"
#include "core/runner.h"
#include "hal/clock.h"
#include "hal/display.h"
#include "hal/net.h"
#include "hal/pins.h"
#include "hal/settings.h"
#include "hal/touch.h"
#include "version.h"

namespace {

constexpr uint32_t BAUD = 460800;

Settings settings;
Arena* arena = nullptr;
Runner* runner = nullptr;
std::atomic<uint32_t> boot_ms{0};

// --- What other tasks ask of the one that draws -------------------------------------------------

struct Event {
  enum Kind : uint8_t { Tap, Next, Play, Flash, Alert, Freeze, Bench, EndBench, Panic, Hang } kind;
  int x, y;          // Tap; Next: which transition; Alert: minutes; Bench: which effect, how long
  const char* name;  // Play; Flash: nullptr for any text
};
QueueHandle_t events;
SemaphoreHandle_t answered;            // the drawer has done what Freeze and Bench ask
std::atomic<bool> frozen{false};       // the console sets it before it asks, and clears it to go on
TaskHandle_t drawing_task;
const Palette* shown = nullptr;
BenchResult bench_result;

void post(const Event& e) { xQueueSend(events, &e, pdMS_TO_TICKS(200)); }
void post_tap(int x, int y) { post({Event::Tap, x, y, nullptr}); }

// --- Speed --------------------------------------------------------------------------------------

struct Speed {
  std::atomic<uint32_t> fps10{0}, draw_us{0}, worst_us{0};  // over the last second or so
  uint32_t since = 0, frames = 0, total = 0, worst = 0;
  void count(uint32_t us) {
    frames++, total += us;
    if (us > worst) worst = us;
    const uint32_t now = micros(), elapsed = now - since;
    if (elapsed < 1000000) return;
    fps10 = uint32_t(uint64_t(frames) * 10000000 / elapsed), draw_us = total / frames, worst_us = worst;
    start(now);
  }
  void start(uint32_t now) { since = now, frames = total = worst = 0; }
} speed;

// Runs `draw` and returns how long it took, without its waits for the display. Unless it races the
// beam it starts once the whole canvas is free.
template <typename Draw>
uint32_t timed(Canvas& canvas, bool races, Draw draw) {
  if (!races) display_wait_row(H - 1);
  canvas.wait_row = races ? display_wait_row : nullptr;
  const uint32_t waited = display_waited_us(), from = micros();
  draw();
  const uint32_t us = micros() - from - (display_waited_us() - waited);
  canvas.wait_row = nullptr;
  return us;
}

void bench(int index, uint32_t ms) {
  bench_result = {};
  if (runner->lent()) return;  // the canvas isn't ours
  runner->restart();           // whatever plays loses its memory
  Effect& effect = *EFFECTS[index];
  Canvas& canvas = runner->canvas();
  static Palette pal;
  static Rng rng(1);
  BenchResult r = {};
  pal.reset();
  arena->reset();
  FrameCtx begin{0, 0, rng, *arena};
  r.start_us = timed(canvas, false, [&] { effect.start(begin, canvas, pal); });
  const uint32_t from = micros(), from_ms = millis();
  uint64_t total = 0;
  for (uint32_t t = 0, last = 0; t < ms; t = millis() - from_ms) {
    FrameCtx ctx{t, min<uint32_t>(t - last, 100), rng, *arena};
    last = t;
    const uint32_t us = timed(canvas, effect.races_beam(), [&] { effect.frame(ctx, canvas, pal); });
    display_send(canvas.px, pal);
    feedLoopWDT();
    total += us, r.frames++;
    if (us > r.worst_us) r.worst_us = us;
  }
  r.elapsed_us = micros() - from;
  r.average_us = uint32_t(total / r.frames);
  r.arena_used = uint32_t(arena->used);
  bench_result = r;
}

// The time that the effects see: it stands still during a shot or a bench.
uint32_t paused_ms = 0;
uint32_t loop_ms() { return millis() - paused_ms; }

void handle(const Event& e) {
  const uint32_t from = millis();
  switch (e.kind) {
    case Event::Tap: runner->tap(e.x, e.y); return;
    case Event::Next: runner->next(e.x); return;
    case Event::Play: runner->play(e.name); return;
    case Event::Flash:
      runner->flash(e.name);
      xSemaphoreGive(answered);
      return;
    case Event::Alert: runner->announce(e.x); return;
    case Event::Freeze:
      xSemaphoreGive(answered);
      while (frozen) feedLoopWDT(), delay(2);
      break;
    case Event::Bench:
      bench(e.x, uint32_t(e.y));
      xSemaphoreGive(answered);
      break;
    case Event::EndBench: runner->restart(); break;
    case Event::Panic:
      delay(100);  // until the console has answered: cyd.py repeats a command without an answer
      abort();
    case Event::Hang:
      for (;;) delay(1000);
  }
  paused_ms += millis() - from;
  speed.start(micros());
}

// --- Touch and button ----------------------------------------------------------------------------

QueueHandle_t contacts;  // the last few, for the console's touch command

void apply(const Settings& s) { display_set_mode({s.flipped, s.inverted, s.rgb}); }

std::atomic<bool> flip_now{false};

void watch_input(void*) {
  TapDetector taps;
  ButtonDetector button;
  for (TickType_t next = xTaskGetTickCount();; xTaskDelayUntil(&next, pdMS_TO_TICKS(5))) {
    if (taps.sample(touch_read(), millis())) {
      int x, y;
      settings.touch.to_screen(taps.contact.x, taps.contact.y, settings.flipped, x, y);
      post_tap(x, y);
    }
    if (taps.ended && xQueueSend(contacts, &taps.contact, 0) != pdTRUE) {
      TapDetector::Contact oldest;
      xQueueReceive(contacts, &oldest, 0);
      xQueueSend(contacts, &taps.contact, 0);
    }
    const Press press = button.sample(digitalRead(pin::BOOT) == LOW, millis());
    if (press == Press::Short) post({Event::Next, 0, 0, nullptr});
    if (press == Press::Long) flip_now = true;
    if (flip_now.exchange(false)) {
      settings.flipped = !settings.flipped;
      apply(settings);
      settings_save(settings);
    }
    clock_tick();
  }
}

// --- The console ---------------------------------------------------------------------------------

const char* reset_reason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on or reset pin";
    case ESP_RST_SW: return "restarted by the firmware";
    case ESP_RST_PANIC: return "crash";
    case ESP_RST_INT_WDT: return "interrupt watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog";
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_BROWNOUT: return "brownout";
    default: return "other";
  }
}

struct Device final : ConsoleDevice {
  void write(const void* data, size_t n) override { Serial.write(static_cast<const uint8_t*>(data), n); }

  void info(Console& out) override {
    out.line("version %s", FIRMWARE_VERSION);
    out.line("playing %s", runner->playing());
    out.line("over %s", overlay_name(runner->overlay().kind));
    out.line("fps %u.%u", unsigned(speed.fps10 / 10), unsigned(speed.fps10 % 10));
    out.line("draw_ms %u.%u worst %u.%u", unsigned(speed.draw_us / 1000), unsigned(speed.draw_us / 100 % 10),
             unsigned(speed.worst_us / 1000), unsigned(speed.worst_us / 100 % 10));
    out.line("strip_us worst %u of 512", unsigned(display_slowest_strip_us()));
    uint32_t gap_us = 0;
    const uint32_t gaps = display_gaps(gap_us);
    out.line("gap_us worst %u, %u times", unsigned(gap_us), unsigned(gaps));
    out.line("heap_free %u", unsigned(esp_get_free_heap_size()));
    out.line("heap_block %u", unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)));
    out.line("heap_least %u", unsigned(esp_get_minimum_free_heap_size()));
    out.line("stack_free %u", unsigned(uxTaskGetStackHighWaterMark(drawing_task)));
    out.line("net_stack_free %u", net_stack_free());
    char line[160];
    int n = 0;
    for (const char* task : {"console", "input", "display", "esp_timer", "sys_evt", "tiT", "ipc0", "ipc1", "wifi"})
      if (TaskHandle_t t = xTaskGetHandle(task)) n += snprintf(line + n, sizeof line - size_t(n), " %s %u", task, unsigned(uxTaskGetStackHighWaterMark(t)));
    out.line("stacks_free%s", line);
    out.line("reset %s", reset_reason());
    out.line("uptime_s %u", unsigned(millis() / 1000));
    out.line("boot_ms %u", unsigned(boot_ms));
    out.line("flipped %s", settings.flipped ? "yes" : "no");
  }

  void tap(int x, int y) override { post_tap(x, y); }
  void next(int kind) override { post({Event::Next, kind, 0, nullptr}); }
  void play(const char* name) override { post({Event::Play, 0, 0, name}); }
  void alert(int minutes) override { post({Event::Alert, minutes, 0, nullptr}); }
  bool flash(const char* text) override {
    // The text is the console's, so this waits until the runner has read it.
    return (!text || BigText().set(text)) && ask({Event::Flash, 0, 0, text}, 1000);
  }
  WallTime time() override { return clock_now(); }
  void set_time(int64_t unix_s) override { clock_set(unix_s * 1000); }
  void flip() override { flip_now = true; }
  void reboot() override {
    Serial.flush();
    esp_restart();
  }
  bool freeze(const uint8_t*& canvas, const Palette*& palette, const Overlay*& overlay) override {
    frozen = true;
    if (!ask({Event::Freeze, 0, 0, nullptr}, 1000) || !shown) return frozen = false;
    canvas = runner->canvas().px, palette = shown, overlay = &runner->overlay();
    return true;
  }
  void resume() override { frozen = false; }
  bool bench(int effect, uint32_t ms, BenchResult& result) override {
    if (!ask({Event::Bench, effect, int(ms), nullptr}, ms + 10000)) return false;
    result = bench_result;
    return result.frames > 0;
  }
  void end_bench() override { post({Event::EndBench, 0, 0, nullptr}); }

  bool tell(Console& out, const char* name, const char* args) override { return net_tell(out, name, args); }
  bool command(Console& out, const char* name, const char* args, const char*& error) override {
    if (!strcmp(name, "light")) {
      int percent, used = 0;
      if (sscanf(args, "%d%n", &percent, &used) != 1 || args[used] || percent < 0 || percent > 100) {
        error = "light <0-100>";
        return true;
      }
      settings.light = uint8_t(percent);
      display_set_light(percent);
    } else if (!strcmp(name, "panel")) {
      if (!strcmp(args, "invert")) settings.inverted = !settings.inverted;
      else if (!strcmp(args, "rgb")) settings.rgb = !settings.rgb;
      else error = "panel <invert|rgb>";
      if (error) return true;
      apply(settings);
    } else if (!strcmp(name, "touch")) {
      if (*args && !strchr(args, ' ')) {
        const int seconds = atoi(args);
        if (seconds < 1 || seconds > 120) error = "touch <1-120 seconds>";
        else watch_touch(out, uint32_t(seconds) * 1000);
        return true;
      }
      if (*args) {
        int l, r, t, b, used = 0;
        if (sscanf(args, "%d %d %d %d%n", &l, &r, &t, &b, &used) != 4 || args[used] ||
            max(max(abs(l), abs(r)), max(abs(t), abs(b))) > 4095 ||
            !TouchCalibration{int16_t(l), int16_t(r), int16_t(t), int16_t(b)}.valid()) {
          error = "touch [seconds | left right top bottom], edges from 0 to 4095";
          return true;
        }
        settings.touch = {int16_t(l), int16_t(r), int16_t(t), int16_t(b)};
      }
      out.line("edges %d %d %d %d", settings.touch.left, settings.touch.right, settings.touch.top, settings.touch.bottom);
      if (!*args) return true;
    } else if (!strcmp(name, "crash")) {
      if (!strcmp(args, "panic")) post({Event::Panic, 0, 0, nullptr});
      else if (!strcmp(args, "hang")) post({Event::Hang, 0, 0, nullptr});
      else error = "crash <panic|hang>";
      return true;
    } else {
      return net_command(name, args, error);
    }
    settings_save(settings);
    return true;
  }
  const char* help(int part) override {
    if (part) return part == 1 ? net_help() : nullptr;
    return "light <0-100>        the backlight\n"
           "panel <invert|rgb>   if the colors are wrong\n"
           "touch [seconds]      what the panel reads at the edges; show each tap for that long\n"
           "touch <l r t b>      set what it reads at the edges\n"
           "crash panic          crash, to test that it recovers: it restarts at once\n"
           "crash hang           stop drawing, to test the watchdog: it restarts after 10 s\n";
  }

 private:
  static void watch_touch(Console& out, uint32_t ms) {
    xQueueReset(contacts);
    out.line("touching for %u s", unsigned(ms / 1000));
    TapDetector::Contact c;
    for (const uint32_t from = millis(); millis() - from < ms;) {
      if (xQueueReceive(contacts, &c, pdMS_TO_TICKS(100)) != pdTRUE) continue;
      int x, y;
      settings.touch.to_screen(c.x, c.y, settings.flipped, x, y);
      out.line("%s at %3d %3d  raw %4d %4d  pressure %4d  samples %3d  ms %4u", c.counted ? "tap   " : "missed", x, y, c.x, c.y,
               c.pressure, c.samples, unsigned(c.ms));
    }
  }
  static bool ask(const Event& e, uint32_t timeout_ms) {
    xSemaphoreTake(answered, 0);  // a late answer from before
    post(e);
    return xSemaphoreTake(answered, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
  }
} device;

Console console(device);

void answer_console(void*) {
  uint8_t buffer[128];
  for (;;) {
    const int n = Serial.available();
    if (n > 0) console.feed(buffer, Serial.read(buffer, min<size_t>(size_t(n), sizeof buffer)), millis());
    else delay(2);
    console.tick(millis());
  }
}

[[noreturn]] void give_up(const char* what) {
  for (;;) {
    Serial.printf("can't start: %s\n", what);
    delay(2000);
  }
}

}  // namespace

// Drawing takes less than 3 KB of the usual 8, and the WiFi needs every byte: see stack_free in `info`.
SET_LOOP_TASK_STACK_SIZE(6 * 1024);

// Arduino's build gives the timers' task 8.5 KB for callbacks of its users. We have none, and the
// WiFi's get along with ESP-IDF's usual 3.5 KB. The linker sends the framework's calls here: see
// build_flags in platformio.ini, and `stacks_free` in `info`.
extern "C" BaseType_t __real_xTaskCreatePinnedToCore(TaskFunction_t, const char*, uint32_t, void*, UBaseType_t, TaskHandle_t*, BaseType_t);
extern "C" BaseType_t __wrap_xTaskCreatePinnedToCore(TaskFunction_t run, const char* name, uint32_t stack, void* argument, UBaseType_t priority,
                                                     TaskHandle_t* task, BaseType_t core) {
  if (!strcmp(name, "esp_timer")) stack = 4096;
  return __real_xTaskCreatePinnedToCore(run, name, stack, argument, priority, task, core);
}

void setup() {
  // The two large blocks first, while memory is in one piece.
  auto* pixels = static_cast<uint8_t*>(heap_caps_calloc(1, size_t(W) * H, MALLOC_CAP_8BIT));
  auto* scratch = heap_caps_aligned_alloc(8, ARENA_BYTES, MALLOC_CAP_8BIT);
  Serial.setRxBufferSize(1024);
  Serial.setTxBufferSize(1280);
  Serial.begin(BAUD);
  if (!pixels || !scratch) give_up("no memory for the canvas");

  for (int led : {pin::LED_RED, pin::LED_GREEN, pin::LED_BLUE}) {
    pinMode(led, OUTPUT);
    digitalWrite(led, HIGH);
  }
  pinMode(pin::BOOT, INPUT_PULLUP);
  drawing_task = xTaskGetCurrentTaskHandle();
  events = xQueueCreate(8, sizeof(Event));
  answered = xSemaphoreCreateBinary();
  contacts = xQueueCreate(8, sizeof(TapDetector::Contact));

  settings = settings_load();
  clock_begin();
  touch_begin();
  if (!display_begin({settings.flipped, settings.inverted, settings.rgb})) give_up("no memory for the display");

  static Arena the_arena(scratch, ARENA_BYTES);
  static Runner the_runner(Canvas{pixels}, the_arena, esp_random());
  arena = &the_arena, runner = &the_runner;

  net_begin();
  xTaskCreatePinnedToCore(watch_input, "input", 3072, nullptr, 3, nullptr, 0);
  xTaskCreatePinnedToCore(answer_console, "console", 5120, nullptr, 2, nullptr, 0);

  // Restarts when loop() doesn't come round, rather than show a still picture until someone cuts
  // the power. Nothing it does takes a second, and long waits feed the watchdog.
  esp_task_wdt_config_t watchdog = {};
  watchdog.timeout_ms = 10000;
  watchdog.idle_core_mask = 1 << 0;  // as before
  watchdog.trigger_panic = true;
  esp_task_wdt_reconfigure(&watchdog);
  enableLoopWDT();
}

void loop() {
  Event e;
  while (xQueueReceive(events, &e, 0) == pdTRUE) handle(e);

  // Lend the canvas to TLS while it runs. A new request starts anew, so that a screen from before
  // the last one can't stay open through both.
  static uint32_t lent_to = 0;
  const uint32_t request = net_wants_room();
  if (request != lent_to) runner->lend(false), lent_to = request;
  if (request) runner->lend(true);
  if (request && runner->impatient()) net_hurry();

  const bool races = runner->races_beam();
  const uint32_t us = timed(runner->canvas(), races, [&] { shown = &runner->frame(loop_ms(), clock_now()); });
  display_send(runner->canvas().px, *shown, runner->overlay());
  // By now the display is done with the picture from before the text that covers this one.
  if (request && runner->lent()) net_has_room(request, runner->canvas().px, size_t(W) * H);
  speed.count(us);
  if (!boot_ms) {
    display_wait_row(H - 1);
    delay(10);  // the last strips
    display_set_light(settings.light);
    boot_ms = millis();
  }
}
