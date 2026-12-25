#include "nrf24.h"

#include <stdbool.h>

#include "main.h"
#include "spi.h"
#include "timebase.h"
#include "yj_link.h"

#define NRF_CSN_LOW()  HAL_GPIO_WritePin(NRF_CSN_GPIO_Port, NRF_CSN_Pin, GPIO_PIN_RESET)
#define NRF_CSN_HIGH() HAL_GPIO_WritePin(NRF_CSN_GPIO_Port, NRF_CSN_Pin, GPIO_PIN_SET)
#define NRF_CE_LOW()   HAL_GPIO_WritePin(NRF_CE_GPIO_Port, NRF_CE_Pin, GPIO_PIN_RESET)
#define NRF_CE_HIGH()  HAL_GPIO_WritePin(NRF_CE_GPIO_Port, NRF_CE_Pin, GPIO_PIN_SET)

#define NRF_REG_CONFIG 0x00u
#define NRF_REG_RF_CH  0x05u

#define NRF_REG_STATUS 0x07u

#define NRF_CMD_W_REGISTER   0x20u
#define NRF_CMD_R_RX_PAYLOAD 0x61u
#define NRF_CMD_W_TX_PAYLOAD 0xA0u
#define NRF_CMD_FLUSH_TX     0xE1u
#define NRF_CMD_FLUSH_RX     0xE2u

#define NRF_ST_RX_DR  (1u << 6)
#define NRF_ST_TX_DS  (1u << 5)
#define NRF_ST_MAX_RT (1u << 4)

static uint8_t spi_xfer(uint8_t v)
{
    uint8_t rx = 0xFFu;
    /* 9MHz 下单字节 ≈0.9µs；10ms 超时仅用于故障兜底，正常路径不会等待 */
    (void)HAL_SPI_TransmitReceive(&hspi1, &v, &rx, 1u, 10u);
    return rx;
}

void yjr_nrf24_init(void)
{
    /* SPI1/引脚/时钟均由 MX_SPI1_Init 与 MX_GPIO_Init 完成，这里只复位 nRF24 控制脚 */
    NRF_CSN_HIGH();
    NRF_CE_LOW();
}

uint8_t yjr_nrf24_status(void)
{
    NRF_CSN_LOW();
    uint8_t s = spi_xfer(0xFFu); /* NOP：回读 STATUS(0x07) */
    NRF_CSN_HIGH();
    return s;
}

uint8_t yjr_nrf24_read_reg(uint8_t reg)
{
    NRF_CSN_LOW();
    (void)spi_xfer((uint8_t)(reg & 0x1Fu)); /* R_REGISTER | reg */
    uint8_t v = spi_xfer(0xFFu);
    NRF_CSN_HIGH();
    return v;
}

void yjr_nrf24_selftest(uint8_t *status, uint8_t *config, uint8_t *rf_ch)
{
    *status = yjr_nrf24_status();
    *config = yjr_nrf24_read_reg(NRF_REG_CONFIG);
    *rf_ch = yjr_nrf24_read_reg(NRF_REG_RF_CH);
}

void yjr_nrf24_write_reg(uint8_t reg, uint8_t v)
{
    NRF_CSN_LOW();
    (void)spi_xfer((uint8_t)(NRF_CMD_W_REGISTER | (reg & 0x1Fu)));
    (void)spi_xfer(v);
    NRF_CSN_HIGH();
}

void yjr_nrf24_write_buf(uint8_t reg, const uint8_t *buf, uint8_t len)
{
    NRF_CSN_LOW();
    (void)spi_xfer((uint8_t)(NRF_CMD_W_REGISTER | (reg & 0x1Fu)));
    for (uint8_t i = 0; i < len; i++) {
        (void)spi_xfer(buf[i]);
    }
    NRF_CSN_HIGH();
}

/* 完整读命令（如 R_RX_PAYLOAD）：寄存器读走 read_buf，其余命令走此入口 */
static void read_cmd(uint8_t cmd, uint8_t *buf, uint8_t len)
{
    NRF_CSN_LOW();
    (void)spi_xfer(cmd);
    for (uint8_t i = 0; i < len; i++) {
        buf[i] = spi_xfer(0xFFu);
    }
    NRF_CSN_HIGH();
}

void yjr_nrf24_read_buf(uint8_t reg, uint8_t *buf, uint8_t len)
{
    read_cmd((uint8_t)(reg & 0x1Fu), buf, len); /* R_REGISTER | reg */
}

void yjr_nrf24_flush(uint8_t flush_cmd)
{
    NRF_CSN_LOW();
    (void)spi_xfer(flush_cmd);
    NRF_CSN_HIGH();
}

void yjr_nrf24_mode_tx(void)
{
    NRF_CE_LOW();                      /* 切换 PRIM_RX 须 CE 低 */
    yjr_nrf24_write_reg(0x00u, 0x0Eu); /* PWR_UP + EN_CRC + CRCO(2B)，PRIM_RX=0 */
}

void yjr_nrf24_mode_rx(void)
{
    yjr_nrf24_write_reg(0x00u, 0x0Fu); /* 同上 + PRIM_RX=1 */
    NRF_CE_HIGH();
}

void yjr_nrf24_set_channel(uint8_t ch)
{
    yjr_nrf24_write_reg(NRF_REG_RF_CH, (uint8_t)(ch & 0x7Fu)); /* RF_CH 为 7bit */
}

void yjr_nrf24_ce_low(void)
{
    NRF_CE_LOW();
}

void yjr_nrf24_config(const uint8_t addr[5], uint8_t channel)
{
    NRF_CE_LOW();
    yjr_nrf24_write_reg(0x00u, 0x0Eu);              /* PTX 待机 */
    yjr_nrf24_write_reg(0x01u, 0x00u);              /* EN_AA=0（手动应答窗口） */
    yjr_nrf24_write_reg(0x02u, 0x01u);              /* EN_RXADDR=P0 */
    yjr_nrf24_write_reg(0x03u, 0x03u);              /* SETUP_AW=5 字节 */
    yjr_nrf24_write_reg(0x04u, 0x7Fu);              /* SETUP_RETR 无关（AA 关） */
    yjr_nrf24_write_reg(0x05u, channel);            /* RF_CH */
    yjr_nrf24_write_reg(0x06u, 0x26u);              /* 250kbps + 0dBm */
    yjr_nrf24_write_buf(0x0Au, addr, 5u);           /* RX_ADDR_P0 */
    yjr_nrf24_write_buf(0x10u, addr, 5u);           /* TX_ADDR */
    yjr_nrf24_write_reg(0x11u, YJ_LINK_CTRL_WIDTH); /* RX_PW_P0（由 link 层按角色覆盖） */
    yjr_nrf24_write_reg(0x1Du, 0x00u);              /* FEATURE=0 */
    yjr_nrf24_flush(NRF_CMD_FLUSH_TX);
    yjr_nrf24_flush(NRF_CMD_FLUSH_RX);
    yjr_nrf24_write_reg(0x07u, 0x70u); /* 清 RX_DR/TX_DS/MAX_RT */
}

bool yjr_nrf24_send(const uint8_t *buf, uint8_t len, uint32_t timeout_us)
{
    yjr_nrf24_mode_tx();
    yjr_nrf24_flush(NRF_CMD_FLUSH_TX);
    /* 预清残留 TX_DS/MAX_RT，避免上一次超时的旧标志把本次误判成功 */
    yjr_nrf24_write_reg(NRF_REG_STATUS, NRF_ST_TX_DS | NRF_ST_MAX_RT);
    NRF_CSN_LOW();
    (void)spi_xfer(NRF_CMD_W_TX_PAYLOAD);
    for (uint8_t i = 0; i < len; i++) {
        (void)spi_xfer(buf[i]);
    }
    NRF_CSN_HIGH();
    NRF_CE_HIGH();
    for (volatile unsigned i = 0; i < 360u; i++) { /* ≈20µs @72MHz（>10µs 要求） */
    }
    NRF_CE_LOW();

    uint32_t t0 = yjr_us_now();
    while ((yjr_us_now() - t0) < timeout_us) {
        uint8_t st = yjr_nrf24_status();
        if (st & NRF_ST_TX_DS) {
            yjr_nrf24_write_reg(NRF_REG_STATUS, NRF_ST_TX_DS);
            return true;
        }
        if (st & NRF_ST_MAX_RT) {
            yjr_nrf24_flush(NRF_CMD_FLUSH_TX);
            yjr_nrf24_write_reg(NRF_REG_STATUS, NRF_ST_MAX_RT | NRF_ST_TX_DS);
            return false;
        }
        /* ~20µs 轮询间隔：读 20 次 STATUS 的估计不可靠，用短忙等 */
        for (volatile unsigned i = 0; i < 360u; i++) {
        }
    }
    yjr_nrf24_flush(NRF_CMD_FLUSH_TX);
    return false;
}

bool yjr_nrf24_rx_ready(void)
{
    return (yjr_nrf24_status() & NRF_ST_RX_DR) != 0u;
}

bool yjr_nrf24_get_payload(uint8_t *buf, uint8_t len)
{
    if (!yjr_nrf24_rx_ready()) {
        return false;
    }
    read_cmd(NRF_CMD_R_RX_PAYLOAD, buf, len);
    yjr_nrf24_write_reg(NRF_REG_STATUS, NRF_ST_RX_DR);
    return true;
}
