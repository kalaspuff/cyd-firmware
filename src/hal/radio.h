// Gets on a network and off it again: wifi.cpp, or qemu_ethernet.cpp in QEMU, which has no WiFi. For the
// calls, see net::Link.
#pragma once
#include <cstddef>
#include <cstdint>

#include "net/updater.h"

// lwIP and ESP-IDF abort when the last bytes are gone and they need a few for a timer. Only packets can
// take that much, so anything of their size gets nothing while less than this is free: they're sent again.
constexpr uint32_t PACKET_FLOOR = 4096;
bool may_allocate(size_t bytes);

const char* radio_begin();  // once, before the others: takes what stays for good. A reason if it fails
const char* radio_on();
const char* radio_join(const net::Network& network, uint32_t timeout_ms);
const char* radio_address(uint32_t timeout_ms);
void radio_off();
