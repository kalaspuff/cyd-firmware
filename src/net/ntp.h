// NTP's 48 bytes, both ways (RFC 5905, as a simple client). Whatever arrives is hostile.
#pragma once
#include <cstddef>
#include <cstdint>

namespace net {

constexpr size_t NTP_BYTES = 48;

// The congress is in December 2026, and so is every time that this firmware believes.
constexpr int64_t EARLIEST_S = 1796083200, LATEST_S = 1798761600;  // December 1st, January 1st, UTC
constexpr bool plausible(int64_t unix_s) { return unix_s >= EARLIEST_S && unix_s < LATEST_S; }

// The server sends the nonce back, so somebody who doesn't see the request can't answer it.
void ntp_request(uint8_t* out, uint64_t nonce);

// Returns nullptr and the time at which the answer was sent, or what is wrong with it.
const char* ntp_reply(const uint8_t* reply, size_t size, uint64_t nonce, int64_t& unix_ms);

}  // namespace net
