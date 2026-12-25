#include "net/ntp.h"

#include <cstring>

namespace net {
namespace {

constexpr int64_t UNIX_IN_NTP = 2208988800;  // seconds from 1900 to 1970

uint32_t u32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

}  // namespace

void ntp_request(uint8_t* out, uint64_t nonce) {
  memset(out, 0, NTP_BYTES);
  out[0] = 4 << 3 | 3;  // version 4, a client
  for (int i = 0; i < 8; i++) out[40 + i] = uint8_t(nonce >> (56 - 8 * i));
}

const char* ntp_reply(const uint8_t* p, size_t size, uint64_t nonce, int64_t& unix_ms) {
  if (size < NTP_BYTES) return "a short answer";
  const int leap = p[0] >> 6, version = p[0] >> 3 & 7, mode = p[0] & 7, stratum = p[1];
  if (mode != 4 || version < 3 || version > 4) return "not an NTP answer";
  if ((uint64_t(u32(p + 24)) << 32 | u32(p + 28)) != nonce) return "an answer to another question";
  if (stratum == 0) return "it refuses";
  if (stratum > 15 || leap == 3) return "its clock isn't set";
  const uint32_t seconds = u32(p + 40), fraction = u32(p + 44);
  if (!seconds) return "an answer without a time";
  unix_ms = (int64_t(seconds) - UNIX_IN_NTP) * 1000 + int64_t(uint64_t(fraction) * 1000 >> 32);
  if (!plausible(unix_ms / 1000)) return "its time isn't in December 2026";
  return nullptr;
}

}  // namespace net
