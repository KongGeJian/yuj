#include "flashcfg.h"

#include <stddef.h>
#include <string.h>

#include "rx_hw.h"
#include "yj_link.h"
#include "yj_protocol.h"

/* 64KB Flash 末页（1KB 页），末页由链接脚本 63K 上限隔离 */
#define YJR_FLASHCFG_PAGE 0x0800FC00u
#define YJR_FLASHCFG_PAGE_SIZE 1024u
#define YJR_FLASHCFG_MAGIC 0x594A5243u /* "YJRC" */
#define YJR_FLASHCFG_VERSION 1u
#define YJR_FLASHCFG_DEFAULT_MS 500u

_Static_assert(YJ_LINK_ADDR_LEN == 5, "yjr_cfg_t.addr 固定 5B，须与 BIND 帧一致");
_Static_assert(YJ_CH_COUNT == 12, "CFG 帧与 failsafe_us 固定 12 通道");
_Static_assert(sizeof(((yjr_cfg_t *)0)->failsafe_us) == YJ_CH_COUNT * sizeof(uint16_t),
               "failsafe_us 通道数须与 CFG 帧一致");
_Static_assert(sizeof(yjr_cfg_t) % 2u == 0u, "Flash 按半字编程，结构须偶数长度");
_Static_assert(offsetof(yjr_cfg_t, failsafe_us) % 2u == 0u, "半字编程要求字段半字对齐");
_Static_assert(sizeof(yjr_cfg_t) <= YJR_FLASHCFG_PAGE_SIZE, "配置不得超出末页");

static yjr_cfg_t s_cfg;

/* CRC-32（反射多项式 0xEDB88320，初值/终值异或 0xFFFFFFFF，与 zlib 一致） */
static uint32_t crc32(const void *data, size_t len)
{
    const uint8_t *p = data;
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= p[i];
        for (unsigned b = 0; b < 8u; b++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

static const yjr_cfg_t *page_cfg(void)
{
    return (const yjr_cfg_t *)YJR_FLASHCFG_PAGE;
}

static void fill_defaults(void)
{
    static const uint8_t addr[5] = YJ_LINK_ADDR;
    s_cfg.magic = YJR_FLASHCFG_MAGIC;
    s_cfg.version = YJR_FLASHCFG_VERSION;
    s_cfg.failsafe_ms = YJR_FLASHCFG_DEFAULT_MS;
    memcpy(s_cfg.addr, addr, sizeof s_cfg.addr);
    memset(s_cfg.pad, 0, sizeof s_cfg.pad);
    s_cfg.seed = YJ_LINK_SEED_DEFAULT;
    for (unsigned i = 0; i < YJ_CH_COUNT; i++) {
        s_cfg.failsafe_us[i] = 1500u;
    }
    s_cfg.failsafe_us[0] = 1000u; /* 油门最低 */
    s_cfg.crc = crc32(&s_cfg, offsetof(yjr_cfg_t, crc));
}

/* CRC 通过后仍需校验语义范围：越界值视为页损坏，回默认值 */
static bool cfg_in_range(const yjr_cfg_t *c)
{
    if (c->failsafe_ms < 100u || c->failsafe_ms > 5000u) {
        return false;
    }
    for (unsigned i = 0; i < YJ_CH_COUNT; i++) {
        if (c->failsafe_us[i] < 1000u || c->failsafe_us[i] > 2000u) {
            return false;
        }
    }
    return true;
}

bool yjr_flashcfg_load(void)
{
    const yjr_cfg_t *p = page_cfg();
    if (p->magic == YJR_FLASHCFG_MAGIC && p->version == YJR_FLASHCFG_VERSION &&
        p->crc == crc32(p, offsetof(yjr_cfg_t, crc)) && cfg_in_range(p)) {
        /* 校验通过后再整体拷入，避免 RAM 出现半新半旧 */
        memcpy(&s_cfg, p, sizeof s_cfg);
        return true;
    }
    fill_defaults();
    return false;
}

yjr_cfg_t *yjr_flashcfg(void)
{
    return &s_cfg;
}

/* 等本次操作结束，返回无错误；随后清 EOP/PGERR/WRPRTERR */
static bool flash_finish(void)
{
    while ((FLASH_SR & FLASH_SR_BSY) != 0u) {
    }
    bool ok = (FLASH_SR & (FLASH_SR_PGERR | FLASH_SR_WRPRTERR)) == 0u;
    FLASH_SR = FLASH_SR_PGERR | FLASH_SR_WRPRTERR | FLASH_SR_EOP;
    return ok;
}

static bool flash_erase_page(uint32_t addr)
{
    FLASH_CR |= FLASH_CR_PER;
    FLASH_AR = addr;
    FLASH_CR |= FLASH_CR_STRT;
    bool ok = flash_finish();
    FLASH_CR &= ~FLASH_CR_PER;
    return ok;
}

static bool flash_program(uint32_t addr, const uint8_t *src, size_t len)
{
    volatile uint16_t *dst = (volatile uint16_t *)addr;
    bool ok = true;
    FLASH_CR |= FLASH_CR_PG;
    for (size_t i = 0; i < len / 2u; i++) {
        dst[i] = (uint16_t)(src[2u * i] | ((uint16_t)src[2u * i + 1u] << 8));
        if (!flash_finish()) {
            ok = false;
            break;
        }
    }
    FLASH_CR &= ~FLASH_CR_PG;
    return ok;
}

bool yjr_flashcfg_save(void)
{
    yjr_cfg_t c = s_cfg;
    c.crc = crc32(&c, offsetof(yjr_cfg_t, crc));

    if (memcmp(&c, page_cfg(), sizeof c) == 0) {
        s_cfg.crc = c.crc;
        return false; /* 内容未变化，不擦写，避免磨损 */
    }

    /* 擦除期间取指停顿，SysTick 会丢拍，仅 CFG 变更时发生；关中断保证节拍不落到半字编程中间 */
    uint32_t primask = rx_irq_save();
    if ((FLASH_CR & FLASH_CR_LOCK) != 0u) {
        FLASH_KEYR = FLASH_KEY1;
        FLASH_KEYR = FLASH_KEY2;
    }
    bool ok = (FLASH_CR & FLASH_CR_LOCK) == 0u;
    if (ok) {
        ok = flash_erase_page(YJR_FLASHCFG_PAGE) &&
             flash_program(YJR_FLASHCFG_PAGE, (const uint8_t *)&c, sizeof c);
    }
    FLASH_CR |= FLASH_CR_LOCK;
    rx_irq_restore(primask);

    if (ok) {
        s_cfg = c; /* 写成功才同步 RAM 中的 CRC 字段 */
    }
    return ok;
}
