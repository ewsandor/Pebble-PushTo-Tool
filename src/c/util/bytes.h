#pragma once

// Little-endian readers for packed resource records and AppMessage payloads (DESIGN §8.8, §10.2).
// Pebble-free: the host tests compile the ephemeris and catalog code with this header.

#include <stdint.h>

static inline uint16_t bytes_u16(const uint8_t *p) {
  return (uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8);
}

static inline uint32_t bytes_u32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
         ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
