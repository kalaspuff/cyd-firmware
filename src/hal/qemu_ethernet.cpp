#ifdef NO_DISPLAY
// QEMU has no WiFi, but an OpenCores Ethernet card (-nic user,model=open_eth) where the ESP32 has its own.
// This makes it a network, so that everything above the WiFi runs there. It polls, which is plenty.
#include <Arduino.h>
#include <esp_event.h>
#include <esp_netif.h>

#include "hal/radio.h"

namespace {

volatile uint32_t* const REGISTERS = reinterpret_cast<volatile uint32_t*>(0x3FF69000);
constexpr int MODE = 0, TX_COUNT = 0x20 / 4, MAC_LOW = 0x40 / 4, MAC_HIGH = 0x44 / 4;
constexpr uint32_t RECEIVE = 1, SEND = 2, PROMISCUOUS = 0x20, FULL_DUPLEX = 0x400;
constexpr uint32_t OWNED = 0x8000, LAST = 0x2000, PAD = 0x1000, CRC = 0x800;
constexpr int BUFFERS = 4;
struct Descriptor {
  uint32_t flags, address;
};
volatile Descriptor* const DESCRIPTORS = reinterpret_cast<volatile Descriptor*>(0x3FF69400);  // one to send, then to receive

alignas(4) uint8_t out[1536], in[BUFFERS][1536];
SemaphoreHandle_t got_address = nullptr;
esp_netif_t* card = nullptr;
struct Driver {
  esp_netif_driver_base_t base;
} driver;

esp_err_t transmit(void*, void* data, size_t n) {
  while (DESCRIPTORS[0].flags & OWNED) delay(1);
  memcpy(out, data, min(n, sizeof out));
  DESCRIPTORS[0].address = uint32_t(out);
  DESCRIPTORS[0].flags = uint32_t(n) << 16 | OWNED | LAST | PAD | CRC;
  return ESP_OK;
}
void free_buffer(void*, void* data) { free(data); }

esp_err_t attach(esp_netif_t* netif, void*) {
  esp_netif_driver_ifconfig_t config = {};
  config.handle = &driver, config.transmit = transmit, config.driver_free_rx_buffer = free_buffer;
  driver.base.netif = netif;
  return esp_netif_set_driver_config(netif, &config);
}

void poll(void*) {
  for (int i = 0;; delay(1)) {
    for (; !(DESCRIPTORS[1 + i].flags & OWNED); i = (i + 1) % BUFFERS) {
      const size_t n = DESCRIPTORS[1 + i].flags >> 16;
      if (void* copy = n > 4 && n <= sizeof in[0] && may_allocate(n) ? malloc(n) : nullptr) {
        memcpy(copy, in[i], n);
        esp_netif_receive(card, copy, n - 4, copy);
      }
      DESCRIPTORS[1 + i].flags = OWNED | (i == BUFFERS - 1 ? LAST : 0);
    }
  }
}

void on_address(void*, esp_event_base_t, int32_t, void*) { xSemaphoreGive(got_address); }

}  // namespace

const char* radio_begin() {
  got_address = xSemaphoreCreateBinary();
  esp_netif_init();
  esp_event_loop_create_default();
  esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, on_address, nullptr);
  const esp_netif_config_t config = ESP_NETIF_DEFAULT_ETH();
  card = esp_netif_new(&config);
  driver.base.post_attach = attach;
  esp_netif_attach(card, &driver);
  uint8_t mac[6] = {0x02, 0, 0, 0, 0, 1};
  esp_netif_set_mac(card, mac);

  REGISTERS[MODE] = 0;
  REGISTERS[TX_COUNT] = 1;
  REGISTERS[MAC_LOW] = uint32_t(mac[2]) << 24 | uint32_t(mac[3]) << 16 | uint32_t(mac[4]) << 8 | mac[5];
  REGISTERS[MAC_HIGH] = uint32_t(mac[0]) << 8 | mac[1];
  for (int i = 0; i < BUFFERS; i++) {
    DESCRIPTORS[1 + i].address = uint32_t(in[i]);
    DESCRIPTORS[1 + i].flags = OWNED | (i == BUFFERS - 1 ? LAST : 0);
  }
  REGISTERS[MODE] = RECEIVE | SEND | PROMISCUOUS | FULL_DUPLEX;
  xTaskCreatePinnedToCore(poll, "ethernet", 4096, nullptr, 5, nullptr, 0);
  return nullptr;
}

const char* radio_on() { return nullptr; }

const char* radio_join(const net::Network&, uint32_t) {
  xSemaphoreTake(got_address, 0);
  esp_netif_action_start(card, nullptr, 0, nullptr);
  esp_netif_action_connected(card, nullptr, 0, nullptr);
  return nullptr;
}

const char* radio_address(uint32_t timeout_ms) {
  return xSemaphoreTake(got_address, pdMS_TO_TICKS(timeout_ms)) ? nullptr : "no address from DHCP";
}

void radio_off() {
  esp_netif_action_disconnected(card, nullptr, 0, nullptr);
  esp_netif_action_stop(card, nullptr, 0, nullptr);
}
#endif
