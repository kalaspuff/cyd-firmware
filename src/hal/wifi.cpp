#ifndef NO_DISPLAY
// A WiFi client, and nothing else: no access point, no open port, no 802.11b.
#include <Arduino.h>
#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_netif.h>
#include <esp_wifi.h>

#include <atomic>

#include "hal/radio.h"

namespace {

constexpr EventBits_t CONNECTED = 1, ADDRESS = 2, LOST = 4;
EventGroupHandle_t happened = nullptr;
std::atomic<int> lost_reason{0};
esp_netif_t* station = nullptr;
bool driver = false;
char text[64];

void on_event(void*, esp_event_base_t base, int32_t id, void* data) {
  if (base == IP_EVENT) {
    if (id == IP_EVENT_STA_GOT_IP) xEventGroupSetBits(happened, ADDRESS);
  } else if (id == WIFI_EVENT_STA_CONNECTED) {
    xEventGroupSetBits(happened, CONNECTED);
  } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
    lost_reason = static_cast<const wifi_event_sta_disconnected_t*>(data)->reason;
    xEventGroupSetBits(happened, LOST);
  }
}

const char* reason_text(int reason) {
  switch (reason) {
    case WIFI_REASON_NO_AP_FOUND:
      return "not in range";
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
      return "in range, but with other security than expected";
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_MIC_FAILURE:
      snprintf(text, sizeof text, "refused, is the password right? (reason %d)", reason);
      return text;
    case WIFI_REASON_ASSOC_TOOMANY:
      return "the access point is full";
    default:
      snprintf(text, sizeof text, "can't connect (reason %d)", reason);
      return text;
  }
}

esp_err_t start() {
  static bool ready = false;
  if (!ready) {
    happened = xEventGroupCreate();
    if (!happened) return ESP_ERR_NO_MEM;
    if (const esp_err_t e = esp_netif_init()) return e;
    const esp_err_t e = esp_event_loop_create_default();
    if (e && e != ESP_ERR_INVALID_STATE) return e;
    if (const esp_err_t f = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, nullptr)) return f;
    if (const esp_err_t f = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, nullptr)) return f;
    ready = true;
  }
  station = esp_netif_create_default_wifi_sta();
  if (!station) return ESP_ERR_NO_MEM;

  // The download is 13 KB, so this takes the least memory that works rather than the most speed.
  wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
  config.static_rx_buf_num = 4;
  config.dynamic_rx_buf_num = 8;
  config.dynamic_tx_buf_num = 8;
  config.mgmt_sbuf_num = 8;
  config.ampdu_rx_enable = config.ampdu_tx_enable = config.amsdu_tx_enable = 0;
  config.nvs_enable = 0;
  if (const esp_err_t e = esp_wifi_init(&config)) return e;
  driver = true;
  if (const esp_err_t e = esp_wifi_set_storage(WIFI_STORAGE_RAM)) return e;
  if (const esp_err_t e = esp_wifi_set_mode(WIFI_MODE_STA)) return e;
  if (const esp_err_t e = esp_wifi_config_11b_rate(WIFI_IF_STA, true)) return e;
  if (const esp_err_t e = esp_wifi_set_country_code("DE", false)) return e;  // the event uses channel 13 too
  if (const esp_err_t e = esp_wifi_start()) return e;
  esp_wifi_set_max_tx_power(52);  // 13 dBm: access points are near, and others want the air too
  esp_wifi_set_ps(WIFI_PS_NONE);  // for a few seconds only
  return ESP_OK;
}

}  // namespace

const char* radio_on() {
  // esp_netif_create_default_wifi_sta() aborts without memory, so don't let it come to that.
  const size_t left = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  if (left < 30000) {
    snprintf(text, sizeof text, "only %u bytes of memory are free", unsigned(left));
    return text;
  }
  const esp_err_t e = start();
  return e ? esp_err_to_name(e) : nullptr;
}

const char* radio_join(const net::Network& network, uint32_t timeout_ms) {
  const uint32_t begin = millis();
  esp_wifi_disconnect();
  delay(100);  // its event belongs to the network before
  wifi_config_t config = {};
  // Both may fill their fields without a zero at the end.
  memcpy(config.sta.ssid, network.ssid, strnlen(network.ssid, sizeof config.sta.ssid));
  memcpy(config.sta.password, network.password, strnlen(network.password, sizeof config.sta.password));
  config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
  config.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
  config.sta.threshold.authmode = *network.password ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
  config.sta.pmf_cfg.capable = true;
  config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
  if (const esp_err_t e = esp_wifi_set_config(WIFI_IF_STA, &config)) return esp_err_to_name(e);

  // Air this busy loses packets, so once isn't enough.
  for (int tries = 0; tries < 3; tries++) {
    xEventGroupClearBits(happened, CONNECTED | ADDRESS | LOST);
    if (const esp_err_t e = esp_wifi_connect()) return esp_err_to_name(e);
    const uint32_t passed = millis() - begin;
    const EventBits_t bits =
        passed < timeout_ms ? xEventGroupWaitBits(happened, CONNECTED | LOST, pdFALSE, pdFALSE, pdMS_TO_TICKS(timeout_ms - passed)) : 0;
    if (bits & CONNECTED) return nullptr;
    if (!(bits & LOST)) return "no answer in time";
    if (tries && lost_reason == WIFI_REASON_NO_AP_FOUND) break;
  }
  return reason_text(lost_reason);
}

const char* radio_address(uint32_t timeout_ms) {
  const EventBits_t bits = xEventGroupWaitBits(happened, ADDRESS | LOST, pdFALSE, pdFALSE, pdMS_TO_TICKS(timeout_ms));
  if (bits & ADDRESS) return nullptr;
  return bits & LOST ? reason_text(lost_reason) : "no address from DHCP";
}

void radio_off() {
  if (driver) {
    esp_wifi_disconnect();
    esp_wifi_stop();
    esp_wifi_deinit();
    driver = false;
  }
  if (station) esp_netif_destroy_default_wifi(station);
  station = nullptr;
}
#endif
