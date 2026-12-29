#include "yj_link.h"

#include <stddef.h>
#include <string.h>

#define YJ_BIND_PARAM_TRIES 16u

static const uint8_t k_bind_addr[YJ_LINK_ADDR_LEN] = YJ_LINK_BIND_ADDR;

static bool bind_addr_valid(const uint8_t addr[YJ_LINK_ADDR_LEN])
{
    bool all_zero = true;
    for (unsigned i = 0; i < YJ_LINK_ADDR_LEN; i++) {
        if (addr[i] != 0u) {
            all_zero = false;
            break;
        }
    }
    return !all_zero && memcmp(addr, k_bind_addr, YJ_LINK_ADDR_LEN) != 0;
}

bool yj_link_bind_params_valid(const uint8_t addr[YJ_LINK_ADDR_LEN], uint32_t seed, uint32_t txid)
{
    return addr != NULL && seed != 0u && txid != 0u && bind_addr_valid(addr);
}

bool yj_link_bind_params_generate(yj_link_rand_u32_fn rand_u32, void *ctx, uint8_t addr[YJ_LINK_ADDR_LEN],
                                  uint32_t *seed, uint32_t *txid)
{
    if (rand_u32 == NULL || addr == NULL || seed == NULL || txid == NULL) {
        return false;
    }
    for (unsigned tries = 0; tries < YJ_BIND_PARAM_TRIES; tries++) {
        uint32_t r0 = rand_u32(ctx);
        uint32_t r1 = rand_u32(ctx);
        addr[0] = (uint8_t)(r0);
        addr[1] = (uint8_t)(r0 >> 8);
        addr[2] = (uint8_t)(r0 >> 16);
        addr[3] = (uint8_t)(r0 >> 24);
        addr[4] = (uint8_t)(r1);
        if (bind_addr_valid(addr)) {
            break;
        }
        if (tries + 1u == YJ_BIND_PARAM_TRIES) {
            return false;
        }
    }
    for (unsigned tries = 0; tries < YJ_BIND_PARAM_TRIES; tries++) {
        *seed = rand_u32(ctx);
        if (*seed != 0u) {
            break;
        }
        if (tries + 1u == YJ_BIND_PARAM_TRIES) {
            return false;
        }
    }
    for (unsigned tries = 0; tries < YJ_BIND_PARAM_TRIES; tries++) {
        *txid = rand_u32(ctx);
        if (*txid != 0u) {
            break;
        }
        if (tries + 1u == YJ_BIND_PARAM_TRIES) {
            return false;
        }
    }
    return true;
}
