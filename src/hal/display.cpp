#include "hal/display.h"

#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>

#include <atomic>
#include <cstring>

#include "hal/pins.h"

namespace {

constexpr int STRIP_ROWS = 4, STRIP_BYTES = W * STRIP_ROWS * 2;
// The canvas is free for the next frame this many strips before the last one is sent. Each one
// more saves an effect that doesn't race the beam 0.5 ms, and costs 2.5 KB that WiFi needs too.
constexpr int STRIPS = 5;

const uint8_t* canvas = nullptr;
uint16_t colors[256];          // in the byte order of the display
Overlay over;
uint16_t over_colors[Overlay::COLORS];
std::atomic<int> beam{H};      // rows of the canvas that have been turned into strips
std::atomic<uint8_t> mode{0};  // see mode_bits
TaskHandle_t sender = nullptr, drawer = nullptr;
uint32_t waited_us = 0;
std::atomic<uint32_t> slowest_us{0};  // strip since someone asked
std::atomic<uint32_t> longest_gap_us{0}, gaps{0};

enum : uint8_t { FLIPPED = 1, INVERTED = 2, RGB = 4 };
uint8_t mode_bits(const PanelMode& m) { return uint8_t((m.flipped ? FLIPPED : 0) | (m.inverted ? INVERTED : 0) | (m.rgb ? RGB : 0)); }

// Two pixels at a time, as memory is 32 bits wide. In IRAM so that it doesn't push the effect that
// runs on the other core out of the flash cache.
IRAM_ATTR void convert(const uint8_t* src, uint32_t* dst) {
  for (int i = 0; i < W * STRIP_ROWS / 4; i++, src += 4) {
    const uint32_t four = *reinterpret_cast<const uint32_t*>(src);
    *dst++ = colors[four & 255] | uint32_t(colors[four >> 8 & 255]) << 16;
    *dst++ = colors[four >> 16 & 255] | uint32_t(colors[four >> 24]) << 16;
  }
}

// A strip as it goes to the display. The buffer is written 32 bits at a time and then in parts.
void fill_strip(int strip, uint32_t* out) {
  const uint32_t from = micros();
  convert(canvas + strip * STRIP_ROWS * W, out);
  if (over.kind != Overlay::None) {
    auto* pixels = reinterpret_cast<uint16_t*>(out);
    for (int i = 0; i < STRIP_ROWS; i++) over.paint(strip * STRIP_ROWS + i, pixels + i * W, over_colors);
  }
  const uint32_t us = micros() - from;
  if (us > slowest_us) slowest_us = us;
}

#ifndef NO_DISPLAY

spi_device_handle_t spi;
uint32_t* strips[STRIPS];
spi_transaction_t transfers[STRIPS];

// The display waits inside a frame when a strip isn't ready as the one before it has been sent.
std::atomic<uint32_t> sent{0}, sent_at{0};
void count_sent(spi_transaction_t*) { sent_at = micros(), sent++; }
void look_for_gap(uint32_t queued) {
  if (sent != queued) return;
  const uint32_t us = micros() - sent_at;
  gaps++;
  if (us > longest_gap_us) longest_gap_us = us;
}

void set_dc(spi_transaction_t* t) { gpio_set_level(gpio_num_t(pin::DISPLAY_DC), t->user != nullptr); }

// Only while no strip is on its way.
void command(uint8_t code, const uint8_t* data = nullptr, size_t n = 0) {
  spi_transaction_t t = {};
  t.flags = SPI_TRANS_USE_TXDATA;
  t.length = 8;
  t.tx_data[0] = code;
  spi_device_polling_transmit(spi, &t);
  if (!n) return;
  t = {};
  t.user = &t;  // anything but null: this is data
  t.length = n * 8;
  if (n <= 4) {
    t.flags = SPI_TRANS_USE_TXDATA;
    memcpy(t.tx_data, data, n);
  } else {
    t.tx_buffer = data;
  }
  spi_device_polling_transmit(spi, &t);
}

struct Init {
  uint8_t code, n, data[15];
};

// The usual start for this panel: power, timing and gamma.
DRAM_ATTR const Init INIT[] = {
    {0xEF, 3, {0x03, 0x80, 0x02}},
    {0xCF, 3, {0x00, 0xC1, 0x30}},
    {0xED, 4, {0x64, 0x03, 0x12, 0x81}},
    {0xE8, 3, {0x85, 0x00, 0x78}},
    {0xCB, 5, {0x39, 0x2C, 0x00, 0x34, 0x02}},
    {0xF7, 1, {0x20}},
    {0xEA, 2, {0x00, 0x00}},
    {0xC0, 1, {0x23}},
    {0xC1, 1, {0x10}},
    {0xC5, 2, {0x3E, 0x28}},
    {0xC7, 1, {0x86}},
    {0xB1, 2, {0x00, 0x18}},  // 79 Hz
    {0xB6, 3, {0x08, 0x82, 0x27}},
    {0xF2, 1, {0x00}},
    {0x26, 1, {0x01}},
    {0xE0, 15, {0x0F, 0x31, 0x2B, 0x0C, 0x0E, 0x08, 0x4E, 0xF1, 0x37, 0x07, 0x10, 0x03, 0x0E, 0x09, 0x00}},
    {0xE1, 15, {0x00, 0x0E, 0x14, 0x03, 0x11, 0x07, 0x31, 0xC1, 0x48, 0x08, 0x0F, 0x0C, 0x31, 0x36, 0x0F}},
};

// Sent before each frame, so that a glitch on the wires, which a bag has plenty of, lasts one frame.
void frame_header() {
  const uint8_t m = mode;
  const uint8_t madctl = uint8_t((m & FLIPPED ? 0xE0 : 0x20) | (m & RGB ? 0x00 : 0x08));
  const uint8_t format = 0x55;
  const uint8_t columns[] = {0, 0, uint8_t((W - 1) >> 8), uint8_t((W - 1) & 255)}, rows[] = {0, 0, 0, H - 1};
  command(m & INVERTED ? 0x21 : 0x20);
  command(0x36, &madctl, 1);
  command(0x3A, &format, 1);
  command(0x2A, columns, 4);
  command(0x2B, rows, 4);
  command(0x2C);
}

#endif

void row_done(int rows) {
  beam.store(rows, std::memory_order_release);
  if (drawer) xTaskNotifyGive(drawer);
}

void send_frames(void*) {
#ifdef NO_DISPLAY
  static uint32_t strip[STRIP_BYTES / 4];
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    for (int s = 0; s < H / STRIP_ROWS; s++) {
      fill_strip(s, strip);
      row_done((s + 1) * STRIP_ROWS);
      if (s % 20 == 19) delay(10);
    }
  }
#else
  for (uint32_t frame = 0;; frame++) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    frame_header();
    int flying = 0;
    sent = 0;
    spi_transaction_t* done;
    for (int s = 0; s < H / STRIP_ROWS; s++) {
      if (flying == STRIPS) spi_device_get_trans_result(spi, &done, portMAX_DELAY), flying--;
      fill_strip(s, strips[s % STRIPS]);
      row_done((s + 1) * STRIP_ROWS);
      if (s) look_for_gap(uint32_t(s));
      spi_device_queue_trans(spi, &transfers[s % STRIPS], portMAX_DELAY), flying++;
    }
    while (flying--) spi_device_get_trans_result(spi, &done, portMAX_DELAY);
    // Switch the panel on, now that the first frame is there. And again now and then, in case it
    // was reset by a glitch: a panel that is on already ignores it.
    if (frame % 64 == 0) command(0x11), command(0x29);
  }
#endif
}

}  // namespace

bool display_begin(const PanelMode& m) {
  display_set_mode(m);
#ifndef NO_DISPLAY
  for (int i = 0; i < STRIPS; i++) {
    strips[i] = static_cast<uint32_t*>(heap_caps_malloc(STRIP_BYTES, MALLOC_CAP_DMA));
    if (!strips[i]) return false;
    transfers[i] = {};
    transfers[i].length = STRIP_BYTES * 8;
    transfers[i].tx_buffer = strips[i];
    transfers[i].user = strips[i];  // data
  }
  pinMode(pin::DISPLAY_DC, OUTPUT);

  spi_bus_config_t bus = {};
  bus.mosi_io_num = pin::DISPLAY_MOSI;
  bus.miso_io_num = -1;
  bus.sclk_io_num = pin::DISPLAY_SCK;
  bus.quadwp_io_num = bus.quadhd_io_num = -1;
  bus.max_transfer_sz = STRIP_BYTES;
  bus.flags = SPICOMMON_BUSFLAG_MASTER;
  bus.isr_cpu_id = ESP_INTR_CPU_AFFINITY_0;
  if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return false;
  spi_device_interface_config_t device = {};
  device.clock_speed_hz = SPI_MASTER_FREQ_40M;
  device.spics_io_num = pin::DISPLAY_CS;
  device.queue_size = STRIPS;
  device.flags = SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_NO_DUMMY;
  device.pre_cb = set_dc;
  device.post_cb = count_sent;
  if (spi_bus_add_device(SPI2_HOST, &device, &spi) != ESP_OK) return false;

  // The board ties the panel's reset to the ESP32's, so this restarts it when only we restarted.
  command(0x01);
  delay(150);
  for (const Init& i : INIT) command(i.code, i.data, i.n);
  command(0x11);  // wake up
  delay(120);
#endif
  for (int i = 0; i < Overlay::COLORS; i++) over_colors[i] = __builtin_bswap16(Overlay::rgb565(i));
  drawer = xTaskGetCurrentTaskHandle();
  // Before lwIP, the events and the timers, which all share core 0: it takes a tenth of the time, but on time.
  return xTaskCreatePinnedToCore(send_frames, "display", 3072, nullptr, 23, &sender, 0) == pdPASS;
}

void display_set_mode(const PanelMode& m) { mode = mode_bits(m); }

void display_set_light(int percent) {
  static bool attached = false;
  if (!attached) attached = ledcAttach(pin::BACKLIGHT, 5000, 10);
  ledcWrite(pin::BACKLIGHT, uint32_t(percent * percent * 1023 / 10000));  // closer to what the eye sees
}

void display_wait_row(int y) {
  if (beam.load(std::memory_order_acquire) > y) return;
  const uint32_t from = micros();
  while (beam.load(std::memory_order_acquire) <= y) ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20));
  waited_us += micros() - from;
}

uint32_t display_waited_us() { return waited_us; }
uint32_t display_slowest_strip_us() { return slowest_us.exchange(0); }
uint32_t display_gaps(uint32_t& longest_us) { return longest_us = longest_gap_us.exchange(0), gaps.exchange(0); }

void display_send(const uint8_t* pixels, const Palette& palette, const Overlay& overlay) {
  display_wait_row(H - 1);
  for (int i = 0; i < 256; i++) colors[i] = __builtin_bswap16(palette.rgb565[i]);
  canvas = pixels;
  over = overlay;
  beam.store(0, std::memory_order_release);
  xTaskNotifyGive(sender);
}
