#include "hal_radio.h"

#include "board.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_log.h"

static const char *TAG = "hal_radio";

#define NRF_SPI_HOST ((spi_host_device_t)BOARD_NRF_SPI_HOST)
#define NRF_SPI_HZ   (4 * 1000 * 1000)

/* nRF24 命令 */
#define NRF_CMD_R_REGISTER 0x00
#define NRF_REG_CONFIG     0x00
#define NRF_REG_STATUS     0x07

static spi_device_handle_t s_dev;

esp_err_t yjc_radio_init(void)
{
    spi_bus_config_t bus_cfg = {
        .mosi_io_num = BOARD_NRF_PIN_MOSI,
        .miso_io_num = BOARD_NRF_PIN_MISO,
        .sclk_io_num = BOARD_NRF_PIN_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 32,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(NRF_SPI_HOST, &bus_cfg, SPI_DMA_CH_AUTO), TAG, "spi3 bus init");

    spi_device_interface_config_t dev_cfg = {
        .clock_speed_hz = NRF_SPI_HZ,
        .mode = 0,
        .spics_io_num = BOARD_NRF_PIN_CS,
        .queue_size = 4,
    };
    ESP_RETURN_ON_ERROR(spi_bus_add_device(NRF_SPI_HOST, &dev_cfg, &s_dev), TAG, "nrf add");

    gpio_config_t ce_cfg = {
        .pin_bit_mask = 1ULL << BOARD_NRF_PIN_CE,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&ce_cfg), TAG, "ce gpio");
    ESP_RETURN_ON_ERROR(gpio_set_level(BOARD_NRF_PIN_CE, 0), TAG, "ce low");

    gpio_config_t irq_cfg = {
        .pin_bit_mask = 1ULL << BOARD_NRF_PIN_IRQ,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&irq_cfg), TAG, "irq gpio");

    ESP_LOGI(TAG, "nRF24 SPI%d ready (%d MHz, cs=%d ce=%d irq=%d)", BOARD_NRF_SPI_HOST + 1, NRF_SPI_HZ / 1000000,
             BOARD_NRF_PIN_CS, BOARD_NRF_PIN_CE, BOARD_NRF_PIN_IRQ);
    return ESP_OK;
}

esp_err_t radio_selftest(uint8_t *status, uint8_t *config)
{
    if (!s_dev) {
        return ESP_ERR_INVALID_STATE;
    }

    /* 第一字节的 MISO 是 STATUS；读寄存器需“命令 + 1 个哑字节”，数据在第二字节 */
    uint8_t cmd_status = NRF_CMD_R_REGISTER | NRF_REG_STATUS;
    uint8_t st = 0;
    spi_transaction_t t_status = {
        .length = 8,
        .tx_buffer = &cmd_status,
        .rx_buffer = &st,
    };
    ESP_RETURN_ON_ERROR(spi_device_polling_transmit(s_dev, &t_status), TAG, "spi status");

    uint8_t tx[2] = {NRF_CMD_R_REGISTER | NRF_REG_CONFIG, 0x00};
    uint8_t rx[2] = {0};
    spi_transaction_t t_config = {
        .length = sizeof(tx) * 8,
        .tx_buffer = tx,
        .rx_buffer = rx,
    };
    ESP_RETURN_ON_ERROR(spi_device_polling_transmit(s_dev, &t_config), TAG, "spi config");

    *status = st;
    *config = rx[1];
    if ((*status == 0x00 || *status == 0xFF) && (*config == 0x00 || *config == 0xFF)) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    return ESP_OK;
}
