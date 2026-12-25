// The serial console, without the serial port: src/hal/ and sim/fake_device.cpp each give it one.
//
// A person types `info` and reads lines that end with `ok` or `err <why>`. A program can't trust
// the line, so tools/cyd.py sends `~<crc> <seq> info` instead, where crc is the CRC-16 of
// "<seq> info" as four hex digits. Every line of the answer then has the same form and the same
// seq, and the last one is `ok <number of lines before it>`. Asking again with the same seq
// repeats an answer that got lost, but not the tap or whatever it did.
//
// Pictures go in packets of at most 1 KB, one at a time: `shot` stops the drawing, `pull 0` sends
// the first packet, `pull 1` says that it arrived and sends the next, `pull 1` again repeats it, and
// `resume` ends it. A packet is, all little endian: the bytes A5 5A C3 3C, its number (16 bits), the
// payload's length (16), where the payload starts in the unpacked picture (32), the CRC-32 of the
// header up to here without the first four bytes, and of the payload (32), and the payload, packed
// by rle_pack. The unpacked picture is the 256 RGB565 colors and then the canvas, with the transition
// or text that covers it.
#pragma once
#include <cstddef>
#include <cstdint>

#include "core/overlay.h"
#include "core/palette.h"
#include "core/screen.h"

struct BenchResult {
  uint32_t start_us, average_us, worst_us;  // drawing only, without waiting for the display
  uint32_t frames, elapsed_us;
  uint32_t arena_used;
};

struct Console;

// What the console does its work with.
struct ConsoleDevice {
  virtual void write(const void* data, size_t n) = 0;
  virtual void info(Console& out) = 0;  // one out.line() for each fact, "<key> <value>"
  virtual void tap(int x, int y) = 0;
  virtual void next(int kind) = 0;  // an Overlay::Kind, or 0 for any transition
  virtual bool flash(const char* text) = 0;  // nullptr for any text; false when it's too long
  virtual void alert(int minutes) = 0;  // announces the next talks, whatever the time
  virtual void play(const char* name) = 0;  // the name exists
  virtual WallTime time() = 0;
  virtual void set_time(int64_t unix_s) = 0;
  virtual void flip() = 0;
  virtual void reboot() = 0;
  // Stops drawing between two frames until resume(), and gives the canvas and what it was
  // shown with.
  virtual bool freeze(const uint8_t*& canvas, const Palette*& palette, const Overlay*& overlay) = 0;
  virtual void resume() = 0;
  // Runs one effect for about `ms`. The loop starts anew after end_bench().
  virtual bool bench(int effect, uint32_t ms, BenchResult& result) = 0;
  virtual void end_bench() = 0;
  // Commands that only the real device has. Returns false when it doesn't know this one, and
  // otherwise sets `error` if it failed.
  virtual bool command(Console&, const char* /*name*/, const char* /*args*/, const char*& /*error*/) { return false; }
  // The same for those that only tell something and never fail, so that a repeated one can run again.
  virtual bool tell(Console&, const char* /*name*/, const char* /*args*/) { return false; }
  virtual const char* help(int /*part*/) { return nullptr; }  // about those, one line each; parts from 0 on

 protected:
  ~ConsoleDevice() = default;
};

struct Console {
  explicit Console(ConsoleDevice& device) : device_(device) {}

  void feed(const uint8_t* data, size_t n, uint32_t now_ms);
  void tick(uint32_t now_ms);  // call it now and then: a picture that nobody pulls any more ends

  // One line of the answer to the command that runs.
  void line(const char* format, ...) __attribute__((format(printf, 2, 3)));

 private:
  static constexpr size_t PAYLOAD = 1000, HEADER = 16;
  static constexpr uint32_t PULL_TIMEOUT_MS = 8000;
  static constexpr int MAX_BENCH = 40;

  void run(char* text);
  void execute(char* text);
  void finish(const char* error);
  void send(const char* text);
  void shot();
  bool pull(long number);
  size_t picture(size_t at, const uint8_t*& bytes);
  void pack();
  void resume();
  void bench_line(int effect);

  ConsoleDevice& device_;
  char input_[160];
  size_t length_ = 0;
  bool overflow_ = false;

  uint32_t seq_ = 0;       // of the command that runs, or 0 when a person typed it
  uint32_t last_seq_ = 0;  // of the last command that did something, and how that ended
  const char* last_error_ = nullptr;
  int lines_ = 0;
  uint32_t now_ms_ = 0;

  bool frozen_ = false;
  uint32_t pulled_ms_ = 0;
  const uint8_t* canvas_ = nullptr;
  const Palette* palette_ = nullptr;
  const Overlay* overlay_ = nullptr;
  int free_ = color::Yellow;  // the picture's index for the color that the palette lacks
  uint8_t row_[W];            // the part of the picture that is being packed
  long number_ = -1;    // of the packet in packet_
  size_t at_ = 0;       // where the next packet starts in the picture
  size_t packet_n_ = 0;
  uint8_t packet_[HEADER + PAYLOAD];

  BenchResult results_[MAX_BENCH];
  int benched_ = 0;
};
