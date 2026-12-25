#include "yj_fhss.h"

static uint32_t mix32(uint32_t x)
{
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x;
}

uint8_t yj_hop_channel(uint32_t seed, uint8_t hop)
{
    uint32_t v = mix32(seed + ((uint32_t)hop + 1u) * 0x9E3779B9u);
    return (uint8_t)(YJ_HOP_BASE + (v % YJ_HOP_COUNT));
}
