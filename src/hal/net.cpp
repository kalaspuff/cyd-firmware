// Sockets, TLS and flash for net/updater.h. Everything here is a client: nothing listens.
#include "hal/net.h"

#include <Arduino.h>
#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <esp_partition.h>
#include <esp_random.h>
#include <lwip/dns.h>
#include <lwip/sockets.h>
#include <lwip/tcpip.h>
#include <mbedtls/error.h>
#include <mbedtls/platform.h>
#include <mbedtls/ssl.h>

#include <atomic>
#include <new>

#include "hal/radio.h"
#include "hal/settings.h"
#include "net/http.h"
#include "net/ntp.h"
#include "net/updater.h"

namespace {

struct Deadline {
  uint32_t begin = millis(), ms;
  explicit Deadline(uint32_t timeout_ms) : ms(timeout_ms) {}
  uint32_t left() const {
    const uint32_t passed = millis() - begin;
    return passed < ms ? ms - passed : 0;
  }
};

// --- The arena's memory for TLS ------------------------------------------------------------------

// The library takes a buffer for what comes and one for what goes, 16717 bytes each, whatever the
// connection needs: they're the arena's as long as it's lent, and everything else is the heap's.
constexpr size_t LARGE = NET_ROOM / 2;
std::atomic<uint32_t> wanted{0}, granted{0};
std::atomic<uint8_t*> room{nullptr};
void* taken[2] = {};

void* tls_calloc(size_t n, size_t size) {
  size_t bytes;
  if (__builtin_mul_overflow(n, size, &bytes)) return nullptr;
  const uint32_t request = wanted;
  if (bytes > LARGE / 2 && bytes <= LARGE && request && granted == request) {
    for (int i = 0; i < 2; i++)
      if (!taken[i]) return taken[i] = memset(room + size_t(i) * LARGE, 0, bytes);
  }
  return heap_caps_calloc(n, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}
void tls_free(void* p) {
  for (void*& t : taken)
    if (p && p == t) return void(t = nullptr);
  heap_caps_free(p);
}

// --- Names ----------------------------------------------------------------------------------------

// lwIP asks by itself for much longer than anybody wants to wait, so an answer may come after the
// next question: the ticket tells them apart.
struct {
  SemaphoreHandle_t done;
  uint32_t ticket;
  bool found;
  ip4_addr_t address;
} lookup;

void on_name(const char*, const ip_addr_t* address, void* ticket) {
  if (uint32_t(uintptr_t(ticket)) != lookup.ticket) return;
  lookup.found = address && IP_IS_V4(address);
  if (lookup.found) lookup.address = *ip_2_ip4(address);
  xSemaphoreGive(lookup.done);
}

bool resolve(const char* host, const Deadline& deadline, uint16_t port, sockaddr_in& to) {
  ip_addr_t known;
  LOCK_TCPIP_CORE();
  lookup.ticket++, lookup.found = false;
  xSemaphoreTake(lookup.done, 0);
  const err_t e = dns_gethostbyname_addrtype(host, &known, on_name, reinterpret_cast<void*>(uintptr_t(lookup.ticket)), LWIP_DNS_ADDRTYPE_IPV4);
  UNLOCK_TCPIP_CORE();
  if (e == ERR_INPROGRESS) {
    const bool answered = xSemaphoreTake(lookup.done, pdMS_TO_TICKS(deadline.left()));
    LOCK_TCPIP_CORE();
    lookup.ticket++;
    const bool found = answered && lookup.found;
    const ip4_addr_t address = lookup.address;
    UNLOCK_TCPIP_CORE();
    if (!found) return false;
    ip_addr_copy_from_ip4(known, address);
  } else if (e != ERR_OK || !IP_IS_V4(&known)) {
    return false;
  }
  to = {};
  to.sin_family = AF_INET;
  to.sin_port = htons(port);
  to.sin_addr.s_addr = ip_2_ip4(&known)->addr;
  return true;
}

// Waits until the socket can be read or written, and returns whether that came in time.
bool ready(int socket, bool to_write, uint32_t ms) {
  fd_set set;
  FD_ZERO(&set);
  FD_SET(socket, &set);
  timeval wait;
  wait.tv_sec = time_t(ms / 1000), wait.tv_usec = suseconds_t(ms % 1000 * 1000);
  return select(socket + 1, to_write ? nullptr : &set, to_write ? &set : nullptr, nullptr, &wait) > 0;
}

// --- TLS ------------------------------------------------------------------------------------------

struct Tls {
  int socket = -1;
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config config;

  Tls() { mbedtls_ssl_init(&ssl), mbedtls_ssl_config_init(&config); }
  ~Tls() {
    mbedtls_ssl_free(&ssl), mbedtls_ssl_config_free(&config);
    if (socket >= 0) close(socket);
  }

  static int random(void*, unsigned char* out, size_t n) { return esp_fill_random(out, n), 0; }
  static int send(void* me, const unsigned char* data, size_t n) {
    const int sent = ::send(static_cast<Tls*>(me)->socket, data, n, MSG_DONTWAIT);
    return sent >= 0 ? sent : errno == EAGAIN || errno == EWOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
  }
  static int receive(void* me, unsigned char* data, size_t n) {
    const int got = ::recv(static_cast<Tls*>(me)->socket, data, n, MSG_DONTWAIT);
    return got >= 0 ? got : errno == EAGAIN || errno == EWOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
  }

  // Whether to try again after this result: waits for the socket if that's what is missing.
  bool again(int result, const Deadline& deadline) const {
    if (result != MBEDTLS_ERR_SSL_WANT_READ && result != MBEDTLS_ERR_SSL_WANT_WRITE) return false;
    const uint32_t left = deadline.left();
    return left && ready(socket, result == MBEDTLS_ERR_SSL_WANT_WRITE, left);
  }
};

int64_t unix_time_of(const mbedtls_x509_time& t) { return net::unix_time(t.year, t.mon, t.day, t.hour, t.min, t.sec); }

// ---------------------------------------------------------------------------------------------------

struct Device final : net::Link {
  static constexpr size_t SLOT_BYTES = 256 * 1024, SECTOR = 4096;
  static_assert(schedule::kMaxFileSize <= SLOT_BYTES);

  const esp_partition_t* partition = nullptr;
  const uint8_t* stored = nullptr;
  Tls* tls = nullptr;
  uint32_t requests = 0;
  bool monitored = false;
  uint32_t least = 0;
  char text[80];

  void begin() {
    lookup.done = xSemaphoreCreateBinary();
    mbedtls_platform_set_calloc_free(tls_calloc, tls_free);
    partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, esp_partition_subtype_t(0x40), "schedule");
    esp_partition_mmap_handle_t handle;
    const void* memory = nullptr;
    if (partition && partition->size >= 2 * SLOT_BYTES &&
        !esp_partition_mmap(partition, 0, 2 * SLOT_BYTES, ESP_PARTITION_MMAP_DATA, &memory, &handle))
      stored = static_cast<const uint8_t*>(memory);
  }

  uint32_t ms() override { return millis(); }
  void wait(uint32_t ms) override { delay(ms); }
  uint32_t random() override { return esp_random(); }

  const char* radio_on() override {
    monitored = !heap_caps_monitor_local_minimum_free_size_start();
    return ::radio_on();
  }
  const char* join(const net::Network& network, uint32_t timeout_ms) override { return radio_join(network, timeout_ms); }
  const char* address(uint32_t timeout_ms) override { return radio_address(timeout_ms); }
  void radio_off() override {
    ::radio_off();
    least = heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT);
    if (monitored) heap_caps_monitor_local_minimum_free_size_stop();
    monitored = false;
  }
  uint32_t free_memory() override { return heap_caps_get_free_size(MALLOC_CAP_8BIT); }
  uint32_t least_memory() override { return least; }

  const char* ask(const char* server, const uint8_t* request, uint8_t* reply, size_t& size, uint32_t timeout_ms) override {
    const Deadline deadline(timeout_ms);
    sockaddr_in to;
    if (!resolve(server, deadline, 123, to)) return "no DNS answer";
    const int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) return "no socket";
    // Connected, so that it takes packets from that server only.
    const char* why = "no answer";
    if (!::connect(s, reinterpret_cast<const sockaddr*>(&to), sizeof to) && ::send(s, request, net::NTP_BYTES, 0) == int(net::NTP_BYTES)) {
      if (ready(s, false, deadline.left())) {
        const int got = recv(s, reply, size, MSG_DONTWAIT);
        if (got >= 0) size = size_t(got), why = nullptr;
      }
    } else {
      why = "can't be reached";
    }
    close(s);
    return why;
  }

  bool make_room(uint32_t timeout_ms) override {
    const uint32_t request = ++requests ? requests : ++requests;
    wanted = request;
    for (const Deadline deadline(timeout_ms); granted != request; delay(10))
      if (!deadline.left()) return false;
    return true;
  }
  void give_back() override { wanted = 0; }

  const char* connect_to(const char* host, Validity& validity, const Deadline& deadline) {
    sockaddr_in to;
    if (!resolve(host, deadline, 443, to)) return "no DNS answer for the server";
    tls = new (std::nothrow) Tls;
    if (!tls) return "no memory for TLS";
    tls->socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (tls->socket < 0) return "no socket";
    fcntl(tls->socket, F_SETFL, fcntl(tls->socket, F_GETFL, 0) | O_NONBLOCK);
    if (::connect(tls->socket, reinterpret_cast<const sockaddr*>(&to), sizeof to) && errno != EINPROGRESS) return "the server can't be reached";
    int error = 0;
    socklen_t size = sizeof error;
    if (!ready(tls->socket, true, deadline.left())) return "the server doesn't answer";
    if (getsockopt(tls->socket, SOL_SOCKET, SO_ERROR, &error, &size) || error) return "the server can't be reached";

    int e = mbedtls_ssl_config_defaults(&tls->config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    mbedtls_ssl_conf_authmode(&tls->config, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_min_tls_version(&tls->config, MBEDTLS_SSL_VERSION_TLS1_2);
    mbedtls_ssl_conf_rng(&tls->config, Tls::random, nullptr);
    if (!e) e = esp_crt_bundle_attach(&tls->config);
    if (!e) e = mbedtls_ssl_setup(&tls->ssl, &tls->config);
    if (!e) e = mbedtls_ssl_set_hostname(&tls->ssl, host);
    if (e) return problem(e);
    mbedtls_ssl_set_bio(&tls->ssl, tls, Tls::send, Tls::receive, nullptr);
    do e = mbedtls_ssl_handshake(&tls->ssl);
    while (tls->again(e, deadline));
    if (e) return problem(e);
    if (mbedtls_ssl_get_verify_result(&tls->ssl)) return "the certificate isn't trusted";

    // This build of the library checks no dates.
    const mbedtls_x509_crt* c = mbedtls_ssl_get_peer_cert(&tls->ssl);
    if (!c) return "the server has no certificate";
    validity = {unix_time_of(c->valid_from), unix_time_of(c->valid_to)};
    for (; c; c = c->next) {
      validity.from = max(validity.from, unix_time_of(c->valid_from));
      validity.to = min(validity.to, unix_time_of(c->valid_to));
    }
    return nullptr;
  }

  const char* problem(int e) {
    const uint32_t flags = mbedtls_ssl_get_verify_result(&tls->ssl);
    if (e == MBEDTLS_ERR_SSL_WANT_READ || e == MBEDTLS_ERR_SSL_WANT_WRITE) return "the TLS handshake took too long";
    if (e == MBEDTLS_ERR_SSL_CONN_EOF) return "the server hung up";
    if (e == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED && flags == MBEDTLS_X509_BADCERT_CN_MISMATCH) return "the certificate is for another name: a captive portal?";
    if (e == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED || e == MBEDTLS_ERR_X509_FATAL_ERROR) return "the certificate isn't trusted: a captive portal?";
    if (e == MBEDTLS_ERR_SSL_ALLOC_FAILED || e == MBEDTLS_ERR_X509_ALLOC_FAILED || (-e & 0x7F) == -MBEDTLS_ERR_MPI_ALLOC_FAILED)
      snprintf(text, sizeof text, "no memory for TLS (%u bytes free, %u in one piece)", unsigned(heap_caps_get_free_size(MALLOC_CAP_8BIT)),
               unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)));
    else snprintf(text, sizeof text, "TLS failed (-0x%04x)", unsigned(-e));
    return text;
  }

  const char* connect(const char* host, Validity& validity, uint32_t timeout_ms) override {
    return connect_to(host, validity, Deadline(timeout_ms));
  }
  bool send(const void* data, size_t n, uint32_t timeout_ms) override {
    const Deadline deadline(timeout_ms);
    for (auto* p = static_cast<const uint8_t*>(data); n;) {
      const int sent = mbedtls_ssl_write(&tls->ssl, p, n);
      if (sent > 0) p += sent, n -= size_t(sent);
      else if (!tls->again(sent, deadline)) return false;
    }
    return true;
  }
  int receive(void* data, size_t n, uint32_t timeout_ms) override {
    const Deadline deadline(timeout_ms);
    int got;
    do got = mbedtls_ssl_read(&tls->ssl, static_cast<uint8_t*>(data), n);
    while (tls->again(got, deadline));
    return got >= 0 ? got : got == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY ? 0 : -1;
  }
  void disconnect() override {
    delete tls;
    tls = nullptr;
  }

  const uint8_t* slot(int i) override { return stored ? stored + size_t(i) * SLOT_BYTES : nullptr; }
  bool store(int i, size_t at, const void* data, size_t n) override {
    if (!stored || at + n > SLOT_BYTES) return false;
    const size_t to = size_t(i) * SLOT_BYTES + at;
    // Each sector is erased just before it's written. The first holds the header, so from then on
    // the slot is empty until all of the new file is there.
    for (size_t s = (to + SECTOR - 1) / SECTOR * SECTOR; s < to + n; s += SECTOR)
      if (esp_partition_erase_range(partition, s, SECTOR)) return false;
    return !esp_partition_write(partition, to, data, n) && !memcmp(stored + to, data, n);
  }

  void save(const net::Network& network) override { settings_save_network(network); }
} device;

net::Updater* updater = nullptr;
TaskHandle_t task = nullptr;

void run(void*) {
  for (;; delay(200)) updater->step();
}

}  // namespace

void net_begin() {
  device.begin();
  static net::Updater the_updater(device, settings_load_network());
  updater = &the_updater;
  updater->begin();
  // Below all others on core 0, so that TLS takes only the time that the display leaves.
  if (xTaskCreatePinnedToCore(run, "net", 6656, nullptr, 1, &task, 0) == pdPASS) net::set_looking(true);
}

uint32_t net_wants_room() { return wanted; }
void net_has_room(uint32_t request, uint8_t* memory) {
  if (request != wanted || request == granted) return;
  room = memory;
  granted = request;
}

unsigned net_stack_free() { return task ? unsigned(uxTaskGetStackHighWaterMark(task)) : 0; }
bool net_tell(Console& out, const char* name, const char* args) { return updater->tell(out, name, args); }
bool net_command(const char* name, const char* args, const char*& error) { return updater->command(name, args, error); }
const char* net_help() { return net::Updater::help(); }
