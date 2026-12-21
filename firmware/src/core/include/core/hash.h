#pragma once

#include <stddef.h>
#include <stdint.h>

#define HASH_START UINT32_C(2166136261)
#define HASH_PRIME UINT32_C(16777619)

static inline uint32_t hash_mix_byte(uint32_t hash, uint8_t byte)
{
    return (hash ^ byte) * HASH_PRIME;
}

uint32_t hash_update(uint32_t hash, const void *bytes, size_t length);
void hash_store(uint8_t *bytes, uint32_t hash);
uint32_t hash_load(const uint8_t *bytes);
