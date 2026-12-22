#include "hal_radio.h"

#include "board.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"

static const char *TAG = "hal_radio";

#define NRF_SPI_HOST ((spi_host_device_t)BOARD_NRF_SPI_HOST)
#define NRF_SPI_HZ   (4 * 1000 * 1000)

/* nRF24 命令 */
#define NRF_CMD_R_REGISTER   0x00
#define NRF_CMD_W_REGISTER   0x20
#define NRF_CMD_R_RX_PAYLOAD 0x61
#define NRF_CMD_W_TX_PAYLOAD 0xA0
#define NRF_CMD_FLUSH_TX     0xE1
#define NRF_CMD_FLUSH_RX     0xE2
#define NRF_REG_CONFIG       0x00
#define NRF_REG_STATUS       0x07
#define NRF_ST_RX_DR         (1u << 6)
#define NRF_ST_TX_DS         (1u << 5)
#define NRF_ST_MAX_RT        (1u << 4)

static spi_device_handle_t s_dev;
static SemaphoreHandle_t s_lock;

esp_err_t yjc_radio_init(void)
{
    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
        if (s_lock == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }
    spi_bus_config_t bus_cfg = {
        .mosi_io_num = BOARD_NRF_PIN_MOSI,
        .miso_io_num = BOARD_NRF_PIN_MISO,
        .sclk_io_num = BOARD_NRF_PIN_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 64,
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

static esp_err_t radio_selftest_locked(uint8_t *status, uint8_t *config)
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

static esp_err_t nrf_xfer(const uint8_t *tx, uint8_t *rx, size_t len)
{
    spi_transaction_t t = {.length = len * 8, .tx_buffer = tx, .rx_buffer = rx};
    return spi_device_polling_transmit(s_dev, &t);
}

static esp_err_t nrf_write_reg(uint8_t reg, uint8_t v)
{
    uint8_t tx[2] = {(uint8_t)(NRF_CMD_W_REGISTER | (reg & 0x1F)), v};
    uint8_t rx[2];
    return nrf_xfer(tx, rx, 2);
}

static esp_err_t nrf_write_buf(uint8_t reg, const uint8_t *buf, size_t len)
{
    uint8_t tx[1 + 8] = {(uint8_t)(NRF_CMD_W_REGISTER | (reg & 0x1F))};
    uint8_t rx[1 + 8];
    if (len > 8) {
        return ESP_ERR_INVALID_SIZE;
    }
    for (size_t i = 0; i < len; i++) {
        tx[1 + i] = buf[i];
    }
    return nrf_xfer(tx, rx, len + 1);
}

static esp_err_t nrf_flush(uint8_t cmd)
{
    uint8_t tx[1] = {cmd};
    uint8_t rx[1];
    return nrf_xfer(tx, rx, 1);
}

static uint8_t radio_status_locked(void)
{
    uint8_t tx[1] = {0xFF};
    uint8_t rx[1] = {0};
    (void)nrf_xfer(tx, rx, 1);
    return rx[0];
}

static esp_err_t radio_config_locked(const uint8_t addr[5], uint8_t channel, uint8_t rx_width)
{
    if (!s_dev) {
        return ESP_ERR_INVALID_STATE;
    }
    if (channel > 125) {
        return ESP_ERR_INVALID_ARG;
    }

    ESP_RETURN_ON_ERROR(nrf_write_reg(0x00, 0x0E), TAG, "cfg");
    ESP_RETURN_ON_ERROR(nrf_write_reg(0x01, 0x00), TAG, "aa");
    ESP_RETURN_ON_ERROR(nrf_write_reg(0x02, 0x01), TAG, "rxaddr");
    ESP_RETURN_ON_ERROR(nrf_write_reg(0x03, 0x03), TAG, "aw");
    ESP_RETURN_ON_ERROR(nrf_write_reg(0x05, channel), TAG, "ch");
    ESP_RETURN_ON_ERROR(nrf_write_reg(0x06, 0x26), TAG, "rate");
    ESP_RETURN_ON_ERROR(nrf_write_buf(0x0A, addr, 5), TAG, "rx_p0");
    ESP_RETURN_ON_ERROR(nrf_write_buf(0x10, addr, 5), TAG, "tx_addr");
    ESP_RETURN_ON_ERROR(nrf_write_reg(0x11, rx_width), TAG, "pw_p0");
    ESP_RETURN_ON_ERROR(nrf_write_reg(0x1D, 0x00), TAG, "feature");
    ESP_RETURN_ON_ERROR(nrf_flush(NRF_CMD_FLUSH_TX), TAG, "ftx");
    ESP_RETURN_ON_ERROR(nrf_flush(NRF_CMD_FLUSH_RX), TAG, "frx");
    return nrf_write_reg(0x07, 0x70);
}

static esp_err_t radio_set_channel_locked(uint8_t channel)
{
    if (!s_dev) {
        return ESP_ERR_INVALID_STATE;
    }
    if (channel > 125) {
        return ESP_ERR_INVALID_ARG;
    }
    /* 写 RF_CH 前先拉低 CE（nRF24 要求 CE 低时改配置），内部保证不与收发时序冲突 */
    esp_err_t err = gpio_set_level(BOARD_NRF_PIN_CE, 0);
    if (err != ESP_OK) {
        return err;
    }
    return nrf_write_reg(0x05, channel);
}

static esp_err_t radio_tx_locked(const uint8_t *buf, uint8_t len)
{
    if (!s_dev) {
        return ESP_ERR_INVALID_STATE;
    }
    if (len == 0 || len > 32) {
        return ESP_ERR_INVALID_SIZE;
    }

    esp_err_t err = gpio_set_level(BOARD_NRF_PIN_CE, 0);
    if (err != ESP_OK) {
        return err;
    }
    err = nrf_write_reg(0x00, 0x0E);
    if (err != ESP_OK) {
        return err;
    }
    /* 预清上一包的 TX_DS/MAX_RT，避免其残留影响本次结果判定 */
    err = nrf_write_reg(0x07, NRF_ST_TX_DS | NRF_ST_MAX_RT);
    if (err != ESP_OK) {
        return err;
    }
    err = nrf_flush(NRF_CMD_FLUSH_TX);
    if (err != ESP_OK) {
        return err;
    }
    uint8_t tx[1 + 32] = {NRF_CMD_W_TX_PAYLOAD};
    uint8_t rx[1 + 32];
    for (uint8_t i = 0; i < len; i++) {
        tx[1 + i] = buf[i];
    }
    err = nrf_xfer(tx, rx, len + 1);
    if (err != ESP_OK) {
        return err;
    }
    err = gpio_set_level(BOARD_NRF_PIN_CE, 1);
    if (err != ESP_OK) {
        return err;
    }
    esp_rom_delay_us(15);
    err = gpio_set_level(BOARD_NRF_PIN_CE, 0);
    if (err != ESP_OK) {
        return err;
    }
    int64_t t0 = esp_timer_get_time();
    /* 19B@250kbps 空口 ≈1.0ms，留 200µs 余量（25B 帧需 ~1.3ms，P4 调大） */
    while ((esp_timer_get_time() - t0) < 1200) {
        uint8_t st = radio_status_locked();
        if (st & NRF_ST_TX_DS) {
            return nrf_write_reg(0x07, NRF_ST_TX_DS);
        }
        if (st & NRF_ST_MAX_RT) {
            (void)nrf_write_reg(0x07, NRF_ST_MAX_RT);
            return ESP_ERR_TIMEOUT;
        }
        esp_rom_delay_us(20);
    }
    return ESP_ERR_TIMEOUT;
}

static esp_err_t radio_rx_locked(uint8_t *buf, uint8_t max_len, uint32_t timeout_us, uint8_t *got_len)
{
    if (!s_dev) {
        return ESP_ERR_INVALID_STATE;
    }
    if (max_len == 0 || max_len > 32) {
        return ESP_ERR_INVALID_SIZE;
    }
    *got_len = 0;

    esp_err_t err = nrf_write_reg(0x00, 0x0F);
    if (err != ESP_OK) {
        return err;
    }
    err = nrf_flush(NRF_CMD_FLUSH_RX);
    if (err != ESP_OK) {
        return err;
    }
    /* 清掉上一窗口残留的 RX_DR，避免 CE 拉高后误判为已收包 */
    err = nrf_write_reg(0x07, NRF_ST_RX_DR);
    if (err != ESP_OK) {
        return err;
    }
    err = gpio_set_level(BOARD_NRF_PIN_CE, 1);
    if (err != ESP_OK) {
        return err;
    }
    int64_t deadline = esp_timer_get_time() + (int64_t)timeout_us;
    while (!(radio_status_locked() & NRF_ST_RX_DR)) {
        if (esp_timer_get_time() >= deadline) {
            /* 超时也必须拉低 CE，避免残留高电平影响下一阶段 */
            err = gpio_set_level(BOARD_NRF_PIN_CE, 0);
            if (err != ESP_OK) {
                return err;
            }
            return ESP_ERR_TIMEOUT;
        }
        esp_rom_delay_us(10);
    }
    /* 收包完成即撤 CE；PRIM_RX 保留，radio_tx 会自行切 PTX */
    err = gpio_set_level(BOARD_NRF_PIN_CE, 0);
    if (err != ESP_OK) {
        return err;
    }
    uint8_t tx[1 + 32] = {NRF_CMD_R_RX_PAYLOAD};
    uint8_t rx[1 + 32];
    err = nrf_xfer(tx, rx, max_len + 1);
    if (err != ESP_OK) {
        return err;
    }
    for (uint8_t i = 0; i < max_len; i++) {
        buf[i] = rx[1 + i];
    }
    *got_len = max_len;
    err = nrf_write_reg(0x07, NRF_ST_RX_DR);
    if (err != ESP_OK) {
        return err;
    }
    return ESP_OK;
}

static void radio_lock(void)
{
    if (s_lock != NULL) {
        (void)xSemaphoreTake(s_lock, portMAX_DELAY);
    }
}

static void radio_unlock(void)
{
    if (s_lock != NULL) {
        (void)xSemaphoreGive(s_lock);
    }
}

esp_err_t radio_selftest(uint8_t *status, uint8_t *config)
{
    if (s_lock == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    radio_lock();
    esp_err_t err = radio_selftest_locked(status, config);
    radio_unlock();
    return err;
}

esp_err_t radio_config(const uint8_t addr[5], uint8_t channel, uint8_t rx_width)
{
    if (s_lock == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    radio_lock();
    esp_err_t err = radio_config_locked(addr, channel, rx_width);
    radio_unlock();
    return err;
}

esp_err_t radio_set_channel(uint8_t channel)
{
    if (s_lock == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    radio_lock();
    esp_err_t err = radio_set_channel_locked(channel);
    radio_unlock();
    return err;
}

esp_err_t radio_tx(const uint8_t *buf, uint8_t len)
{
    if (s_lock == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    radio_lock();
    esp_err_t err = radio_tx_locked(buf, len);
    radio_unlock();
    return err;
}

esp_err_t radio_rx(uint8_t *buf, uint8_t max_len, uint32_t timeout_us, uint8_t *got_len)
{
    if (s_lock == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    radio_lock();
    esp_err_t err = radio_rx_locked(buf, max_len, timeout_us, got_len);
    radio_unlock();
    return err;
}

uint8_t radio_status(void)
{
    if (s_lock == NULL) {
        return 0;
    }
    radio_lock();
    uint8_t st = radio_status_locked();
    radio_unlock();
    return st;
}
