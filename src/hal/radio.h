// Gets on a network and off it again: wifi.cpp, or qemu_ethernet.cpp in QEMU, which has no WiFi. For the
// calls, see net::Link.
#pragma once
#include <cstdint>

#include "net/updater.h"

const char* radio_on();
const char* radio_join(const net::Network& network, uint32_t timeout_ms);
const char* radio_address(uint32_t timeout_ms);
void radio_off();
