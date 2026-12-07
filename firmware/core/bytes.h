// Reading and writing multi-byte numbers in packets.
#ifndef BYTES_H
#define BYTES_H

#include <stdint.h>

static inline uint16_t get_be16(const uint8_t *p) {
    return (uint16_t)((p[0] << 8) | p[1]);
}

static inline uint16_t get_le16(const uint8_t *p) {
    return (uint16_t)((p[1] << 8) | p[0]);
}

static inline void put_be16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static inline void put_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static inline uint32_t get_be32(const uint8_t *p) {
    return ((uint32_t)get_be16(p) << 16) | get_be16(p + 2);
}

static inline uint64_t get_be48(const uint8_t *p) {
    return ((uint64_t)get_be16(p) << 32) | get_be32(p + 2);
}

static inline void put_be48(uint8_t *p, uint64_t v) {
    for (int i = 5; i >= 0; i--, v >>= 8) p[i] = (uint8_t)v;
}

#endif
