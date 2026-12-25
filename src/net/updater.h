// Gets the time and the changes of the schedule: joins a WiFi for a few seconds now and then, asks
// NTP servers, and downloads schedule.bin. This is the portable part, which decides and distrusts;
// a Link does what needs the hardware. On the device, src/hal/net.cpp runs it in a task of its own.
//
// An attempt goes: radio on, join, address, time, connect, room in memory, TLS, download into the flash
// slot that isn't in use, check the whole file, use it, radio off. Every wait has an end. A failure says
// why in the console's `wifi`.
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>

#include "core/console.h"
#include "net/net.h"
#include "schedule/schedule.h"

namespace net {

struct Network {
  char ssid[33] = "";
  char password[64] = "";  // empty: an open network
};
extern const Network EVENT_NETWORK;

constexpr const char* HOST = "raw.githubusercontent.com";
constexpr const char* PATH = "/kalaspuff/cyd-firmware/schedule-data/schedule.bin";

// What the updater does its work with. Whatever returns a text returns nullptr when it worked, and
// otherwise why it didn't; the text stays valid until the next call. No call takes much longer
// than its timeout. All calls come from one task, but for save(), which the console calls.
struct Link {
  virtual uint32_t ms() = 0;
  virtual void wait(uint32_t ms) = 0;
  virtual uint32_t random() = 0;

  virtual const char* radio_on() = 0;
  virtual const char* join(const Network& network, uint32_t timeout_ms) = 0;
  virtual const char* address(uint32_t timeout_ms) = 0;  // from DHCP
  virtual void radio_off() = 0;                          // also after radio_on() failed

  // Sends NTP_BYTES to the server's NTP port, and waits for an answer of up to `size` bytes.
  virtual const char* ask(const char* server, const uint8_t* request, uint8_t* reply, size_t& size, uint32_t timeout_ms) = 0;

  // Finds the server and connects to it, without TLS yet.
  virtual const char* dial(const char* host, uint32_t timeout_ms) = 0;

  // TLS needs more memory than is free: make_room() has the display give some, and give_back()
  // returns it, after disconnect(). Once room is made, no screen that opened before is still open. If
  // someone wants the display meanwhile, interrupted() is true and every wait ends early.
  virtual bool make_room(uint32_t timeout_ms) = 0;
  virtual void give_back() = 0;
  virtual bool interrupted() = 0;

  struct Validity {
    int64_t from, to;  // when every certificate that the server sent is valid
  };
  // Checks the server's certificate and name, but not the dates: the caller must.
  virtual const char* secure(const char* host, Validity& validity, uint32_t timeout_ms) = 0;
  virtual bool send(const void* data, size_t n, uint32_t timeout_ms) = 0;
  virtual int receive(void* data, size_t n, uint32_t timeout_ms) = 0;  // bytes, 0 at the end, -1 for an error
  virtual void disconnect() = 0;  // whether or not it's connected

  // Two places in flash for a downloaded schedule. The memory shows what is stored.
  virtual const uint8_t* slot(int i) = 0;  // kMaxFileSize bytes, or nullptr without flash
  virtual bool store(int slot, size_t at, const void* data, size_t n) = 0;  // from the start on, in order

  // How often in a row we restarted because of a crash, a watchdog or a brownout. It survives those.
  virtual int crashes() = 0;
  virtual void forget_crashes() = 0;

  virtual void save(const Network& network) = 0;  // the network from the console; without a name: none
  virtual uint32_t free_memory() = 0;
  virtual uint32_t largest_block() = 0;
  virtual void hold(uint32_t bytes) = 0;  // takes that much memory, or what there is, until let_go(): for tests
  virtual void let_go() = 0;
  virtual uint32_t least_memory() = 0;  // the least that was free between the last radio_on() and radio_off()

 protected:
  ~Link() = default;
};

class Updater {
 public:
  static constexpr uint32_t FIRST_MS = 10000, EVERY_MS = 30 * 60000, SOONEST_MS = 60000;
  // Something in the air may have crashed us, so after that the first try waits: longer once it has
  // happened twice without CALM_MS of running in between, which is longer than any wait.
  static constexpr uint32_t CRASHED_MS = 5 * 60000, CRASHED_AGAIN_MS = 30 * 60000, CALM_MS = 60 * 60000;
  static constexpr uint32_t WANTED_MS = 30000;  // the pause between tries while someone waits for the time

  Updater(Link& link, const Network& extra);

  // Finds the newest schedule in flash and in the firmware, and gives it to the talks screens. Call it before they open.
  void begin();
  // Call it all the time: makes an attempt when one is due, and returns when that is over.
  void step();

  // The console's commands, from another task than step(). They return false when they don't know the command.
  bool tell(Console& out, const char* name, const char* args);  // those that change nothing
  bool command(const char* name, const char* args, const char*& error);
  static const char* help();

 private:
  static constexpr int SLOTS = 2, BUILT_IN = -1;
  static constexpr size_t TEXT = 150;
  enum class Stage : uint8_t { Waiting, Starting, Joining, Address, Time, Room, Connecting, Fetching, Checking };
  static const char* stage_name(Stage stage);

  struct Need {
    uint32_t free, block;
  };
  // A test from the console, for one try: takes memory away as a stage begins.
  struct Squeeze {
    uint32_t bytes = 0;
    Stage from = Stage::Starting;
    bool unchecked = false;
  };

  void attempt();
  static bool squeeze_from(const char* args, Squeeze& squeeze);
  bool enough(Stage stage, const char* what, const Need& need);
  bool join();
  bool join(const Network& network);
  void sync_time();
  void settle_time(int64_t unix_ms);
  void accept_time(int64_t unix_ms);
  bool fetch();
  bool dial();
  bool download(int slot, size_t& size);
  void check_date(int64_t date);
  bool use(int slot, size_t size);
  void show(Stage stage);
  bool fail(const char* format, ...) __attribute__((format(printf, 2, 3)));  // returns false
  void result(const char* text);

  Link& link_;
  schedule::Schedule built_in_, stored_[SLOTS];

  // Only for step().
  uint32_t begun_ = 0, due_ = 0, ended_ = 0;
  int crashes_ = 0;  // before this start
  int failures_ = 0;
  bool tried_ = false, interrupted_ = false;
  Squeeze squeeze_;
  bool known_ = false;  // that it was known_ms_ at known_at_, by NTP or HTTPS
  int64_t known_ms_ = 0, jump_ms_ = 0;
  uint32_t known_at_ = 0;

  std::atomic<bool> try_now_{false};

  // What the console shows, and the network that it sets.
  std::mutex mutex_;
  struct {
    Network extra;
    Squeeze squeeze;
    Stage stage = Stage::Waiting;
    char joining[33] = "";
    char error[TEXT] = "", now[TEXT] = "", result[40] = "";
    uint32_t error_at = 0, ended_at = 0, took = 0, success_at = 0, time_at = 0, next_at = 0;
    uint32_t memory_before = 0, memory_joined = 0, memory_least = 0;
    int crashes = 0;
    bool tried = false, failed = false, succeeded = false, timed = false;
    int active = BUILT_IN;
    uint32_t updated = 0;
    int talks[schedule::kRooms] = {};
  } shown_;
};

}  // namespace net
