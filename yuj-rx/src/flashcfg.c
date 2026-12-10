#include "flashcfg.h"

#include <stddef.h>
#include <string.h>

#include "yj_link.h"

#define YJR_CFG_MAGIC 0x594A5243u
#define YJR_CFG_VERSION 1u
#define YJR_FLASH_PAGE 0x0800FC00u /* 64K flash 的最后一页（1KB） */

/* ---------- FLASH 寄存器（STM32F103，基址 0x40022000） ---------- */
#define FLASH_KEYR (*(volatile uint32_t *)0x40022004u)
#define FLASH_SR (*(volatile uint32_t *)0x4002200Cu)
#define FLASH_CR (*(volatile uint32_t *)0x40022010u)
#define FLASH_AR (*(volatile uint32_t *)0x40022014u)

#define FLASH_KEY1 0x45670123u
#define FLASH_KEY2 0xCDEF89ABu

#define FLASH_SR_BSY (1u << 0)
#define FLASH_SR_PGERR (1u << 2)
#define FLASH_SR_WRPRTERR (1u << 4)
#define FLASH_SR_EOP (1u << 5)

#define FLASH_CR_PG (1u << 0)
#define FLASH_CR_PER (1u << 1)
#define FLASH_CR_STRT (1u << 6)
#define FLASH_CR_LOCK (1u << 7)

static yjr_cfg_t s_cfg;

static uint32_t crc32(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= p[i];
        for (unsigned b = 0; b < 8u; b++) {
            crc = (crc & 1u) ? (crc >> 1) ^ 0xEDB88320u : (crc >> 1);
        }
    }
    return ~crc;
}

static void cfg_defaults(yjr_cfg_t *c)
{
    static const uint8_t addr[YJ_LINK_ADDR_LEN] = YJ_LINK_ADDR;
    memset(c, 0, sizeof(*c));
    c->magic = YJR_CFG_MAGIC;
    c->version = YJR_CFG_VERSION;
    c->failsafe_ms = 500u;
    memcpy(c->addr, addr, sizeof(c->addr));
    c->seed = YJ_LINK_SEED_DEFAULT;
    for (unsigned i = 0; i < 12u; i++) {
        c->failsafe_us[i] = (i == 0u) ? 1000u : 1500u;
    }
}

bool yjr_flashcfg_load(void)
{
    yjr_cfg_t tmp;
    memcpy(&tmp, (const void *)YJR_FLASH_PAGE, sizeof(tmp));
    if (tmp.magic == YJR_CFG_MAGIC && tmp.version == YJR_CFG_VERSION &&
        tmp.crc == crc32(&tmp, offsetof(yjr_cfg_t, crc))) {
        s_cfg = tmp;
        return true;
    }
    cfg_defaults(&s_cfg);
    return false;
}

bool yjr_flashcfg_save(void)
{
    s_cfg.crc = crc32(&s_cfg, offsetof(yjr_cfg_t, crc));
    if (memcmp(&s_cfg, (const void *)YJR_FLASH_PAGE, sizeof(s_cfg)) == 0) {
        return false;
    }

    FLASH_KEYR = FLASH_KEY1;
    FLASH_KEYR = FLASH_KEY2;
    while (FLASH_SR & FLASH_SR_BSY) {
    }

    FLASH_CR |= FLASH_CR_PER;
    FLASH_AR = YJR_FLASH_PAGE;
    FLASH_CR |= FLASH_CR_STRT;
    while (FLASH_SR & FLASH_SR_BSY) {
    }
    FLASH_CR &= ~FLASH_CR_PER;

    const uint16_t *src = (const uint16_t *)&s_cfg;
    volatile uint16_t *dst = (volatile uint16_t *)YJR_FLASH_PAGE;
    FLASH_CR |= FLASH_CR_PG;
    for (size_t i = 0; i < sizeof(s_cfg) / 2u; i++) {
        dst[i] = src[i];
        while (FLASH_SR & FLASH_SR_BSY) {
        }
    }
    FLASH_CR &= ~FLASH_CR_PG;

    FLASH_SR = FLASH_SR_EOP | FLASH_SR_PGERR | FLASH_SR_WRPRTERR;
    FLASH_CR |= FLASH_CR_LOCK;
    return true;
}

yjr_cfg_t *yjr_flashcfg(void)
{
    return &s_cfg;
}
