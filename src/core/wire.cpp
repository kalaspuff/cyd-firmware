#include "core/wire.h"

#include <cstring>

uint16_t crc16(const void* data, size_t n) {
  const auto* p = static_cast<const uint8_t*>(data);
  uint16_t crc = 0xFFFF;
  while (n--) {
    crc = uint16_t(crc ^ *p++ << 8);
    for (int i = 0; i < 8; i++) crc = uint16_t(crc & 0x8000 ? crc << 1 ^ 0x1021 : crc << 1);
  }
  return crc;
}

uint32_t crc32(const void* data, size_t n, uint32_t crc) {
  static const uint32_t NIBBLE[16] = {0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4,
                                      0x4DB26158, 0x5005713C, 0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C,
                                      0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
  const auto* p = static_cast<const uint8_t*>(data);
  crc = ~crc;
  while (n--) {
    crc ^= *p++;
    crc = crc >> 4 ^ NIBBLE[crc & 15];
    crc = crc >> 4 ^ NIBBLE[crc & 15];
  }
  return ~crc;
}

size_t rle_pack(const uint8_t* src, size_t n, uint8_t* out, size_t room, size_t& taken) {
  size_t in = 0, used = 0;
  auto run_at = [&](size_t at) {
    size_t run = 1;
    while (run < 130 && at + run < n && src[at + run] == src[at]) run++;
    return run;
  };
  while (in < n && used + 2 <= room) {
    const size_t run = run_at(in);
    if (run >= 3) {
      out[used++] = uint8_t(run + 125);
      out[used++] = src[in];
      in += run;
      continue;
    }
    size_t len = run;
    const size_t most = room - used - 1 < 128 ? room - used - 1 : 128;
    if (len > most) len = most;
    while (len < most && in + len < n && run_at(in + len) < 3) len++;
    out[used++] = uint8_t(len - 1);
    memcpy(out + used, src + in, len);
    used += len, in += len;
  }
  taken = in;
  return used;
}
