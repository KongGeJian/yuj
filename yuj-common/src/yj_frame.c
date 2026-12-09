#include "yj_protocol.h"

static void put_bits(uint8_t *buf, unsigned bitpos, uint16_t val, unsigned nbits)
{
    for (unsigned i = 0; i < nbits; i++) {
        unsigned bp = bitpos + i;
        if (val & (uint16_t)(1u << i)) {
            buf[bp >> 3] |= (uint8_t)(1u << (bp & 7));
        }
    }
}

static uint16_t get_bits(const uint8_t *buf, unsigned bitpos, unsigned nbits)
{
    uint16_t v = 0;
    for (unsigned i = 0; i < nbits; i++) {
        unsigned bp = bitpos + i;
        if (buf[bp >> 3] & (uint8_t)(1u << (bp & 7))) {
            v |= (uint16_t)(1u << i);
        }
    }
    return v;
}

size_t yj_ctrl_encode(uint8_t *buf, size_t cap, const yj_ctrl_frame_t *f)
{
    if (buf == NULL || f == NULL || f->type != YJ_TYPE_CTRL ||
        f->cmd_len > YJ_CMD_MAX_LEN) {
        return 0;
    }
    size_t len = YJ_CTRL_MIN_LEN + f->cmd_len;
    if (cap < len) {
        return 0;
    }
    buf[0] = (uint8_t)((f->type << 4) | (f->flags & 0x0F));
    buf[1] = f->hop;
    for (size_t i = YJ_CTRL_HDR_LEN; i < YJ_CTRL_MIN_LEN; i++) {
        buf[i] = 0;
    }
    for (unsigned c = 0; c < YJ_CH_COUNT; c++) {
        int16_t v = f->ch[c];
        if (v < YJ_CH_RAW_MIN) {
            v = YJ_CH_RAW_MIN;
        }
        if (v > YJ_CH_RAW_MAX) {
            v = YJ_CH_RAW_MAX;
        }
        put_bits(buf + YJ_CTRL_HDR_LEN, c * 11u, (uint16_t)(v - YJ_CH_RAW_MIN), 11);
    }
    for (uint8_t i = 0; i < f->cmd_len; i++) {
        buf[YJ_CTRL_MIN_LEN + i] = f->cmd[i];
    }
    return len;
}

bool yj_ctrl_decode(const uint8_t *buf, size_t len, yj_ctrl_frame_t *f)
{
    if (buf == NULL || f == NULL || len < YJ_CTRL_MIN_LEN || len > YJ_CTRL_MAX_LEN) {
        return false;
    }
    uint8_t type = (uint8_t)(buf[0] >> 4);
    if (type != YJ_TYPE_CTRL) {
        return false;
    }
    f->type = type;
    f->flags = (uint8_t)(buf[0] & 0x0F);
    f->hop = buf[1];
    for (unsigned c = 0; c < YJ_CH_COUNT; c++) {
        uint16_t raw = get_bits(buf + YJ_CTRL_HDR_LEN, c * 11u, 11);
        if (raw > (uint16_t)(YJ_CH_RAW_MAX - YJ_CH_RAW_MIN)) {
            return false;
        }
        f->ch[c] = (int16_t)((int32_t)raw + YJ_CH_RAW_MIN);
    }
    f->cmd_len = (uint8_t)(len - YJ_CTRL_MIN_LEN);
    for (uint8_t i = 0; i < f->cmd_len; i++) {
        f->cmd[i] = buf[YJ_CTRL_MIN_LEN + i];
    }
    return true;
}

size_t yj_hb_encode(uint8_t *buf, size_t cap, const yj_hb_frame_t *f)
{
    if (buf == NULL || f == NULL || cap < YJ_HB_LEN) {
        return 0;
    }
    buf[0] = (uint8_t)((YJ_TYPE_TELEM_HB << 4) | (f->flags & 0x0F));
    buf[1] = (uint8_t)(f->batt_cv & 0xFF);
    buf[2] = (uint8_t)(f->batt_cv >> 8);
    buf[3] = f->lq_up;
    buf[4] = f->hop_echo;
    return YJ_HB_LEN;
}

bool yj_hb_decode(const uint8_t *buf, size_t len, yj_hb_frame_t *f)
{
    if (buf == NULL || f == NULL || len != YJ_HB_LEN) {
        return false;
    }
    if ((uint8_t)(buf[0] >> 4) != YJ_TYPE_TELEM_HB) {
        return false;
    }
    f->flags = (uint8_t)(buf[0] & 0x0F);
    f->batt_cv = (uint16_t)(buf[1] | (buf[2] << 8));
    f->lq_up = buf[3];
    f->hop_echo = buf[4];
    return true;
}
