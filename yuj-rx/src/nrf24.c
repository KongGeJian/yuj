#include "nrf24.h"

#include "rx_hw.h"

#define NRF_CSN_LOW() (GPIOA->BRR = (1u << 4))
#define NRF_CSN_HIGH() (GPIOA->BSRR = (1u << 4))
#define NRF_CE_LOW() (GPIOB->BRR = (1u << 0))
#define NRF_CE_HIGH() (GPIOB->BSRR = (1u << 0))

#define NRF_REG_CONFIG 0x00u
#define NRF_REG_RF_CH 0x05u

static uint8_t spi_xfer(uint8_t v)
{
    while ((SPI1->SR & (1u << 1)) == 0u) {
    }
    SPI1->DR = v;
    while ((SPI1->SR & (1u << 0)) == 0u) {
    }
    return (uint8_t)SPI1->DR;
}

void yjr_nrf24_init(void)
{
    RCC_APB2ENR |= RCC_APB2ENR_SPI1EN | RCC_APB2ENR_IOPAEN | RCC_APB2ENR_IOPBEN;
    rx_gpio_cfg(GPIOA, 5u, 0x2u, 0x3u); /* SCK 复用推挽 50MHz */
    rx_gpio_cfg(GPIOA, 6u, 0x1u, 0x0u); /* MISO 浮空输入 */
    rx_gpio_cfg(GPIOA, 7u, 0x2u, 0x3u); /* MOSI 复用推挽 50MHz */
    rx_gpio_cfg(GPIOA, 4u, 0x0u, 0x3u); /* CSN 通用推挽输出 */
    rx_gpio_cfg(GPIOB, 0u, 0x0u, 0x3u); /* CE 通用推挽输出 */
    rx_gpio_cfg(GPIOB, 1u, 0x2u, 0x0u); /* IRQ 上拉输入 */
    GPIOB->ODR |= (1u << 1);

    NRF_CSN_HIGH();
    NRF_CE_LOW();

    /* 模式 0 / 8bit / MSB first；MSTR | BR=/8(72MHz→9MHz，nRF24 上限 10MHz) | SPE | SSM | SSI */
    SPI1->CR1 = (1u << 2) | (2u << 3) | (1u << 6) | (1u << 8) | (1u << 9);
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
