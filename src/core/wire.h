// What goes over the serial line: checksums and run-length encoding. tools/cyd.py has the other end.
#pragma once
#include <cstddef>
#include <cstdint>

uint16_t crc16(const void* data, size_t n);                    // CRC-16/CCITT-FALSE
uint32_t crc32(const void* data, size_t n, uint32_t crc = 0);  // zlib's; pass the last result to go on

// Packs as much of src as fits in out, and says in `taken` how much that was. A control byte c
// below 128 is followed by c + 1 literal bytes; from 128 on, by one byte that repeats c - 125 times.
size_t rle_pack(const uint8_t* src, size_t n, uint8_t* out, size_t room, size_t& taken);
