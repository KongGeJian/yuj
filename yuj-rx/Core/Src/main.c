#include "main.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "console.h"
#include "flashcfg.h"
#include "link.h"
#include "nrf24.h"
#include "pwm.h"
#include "timebase.h"
#include "yj_link.h"

SPI_HandleTypeDef hspi1;
TIM_HandleTypeDef htim2;
TIM_HandleTypeDef htim4;
UART_HandleTypeDef huart1;
IWDG_HandleTypeDef hiwdg;

static void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_SPI1_Init(void);
static void MX_TIM2_Init(void);
static void MX_TIM4_Init(void);
static void MX_USART1_UART_Init(void);
static void MX_IWDG_Init(void);

void Error_Handler(void)
{
    __disable_irq();
    for (;;) {
    }
}

static void SystemClock_Config(void)
{
    RCC_OscInitTypeDef osc = {0};
    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState = RCC_HSE_ON;
    osc.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
    osc.PLL.PLLState = RCC_PLL_ON;
    osc.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLMUL = RCC_PLL_MUL9; /* 8MHz × 9 = 72MHz */
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
        Error_Handler();
    }

    RCC_ClkInitTypeDef clk = {0};
    clk.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 |
                    RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV2; /* 36MHz */
    clk.APB2CLKDivider = RCC_HCLK_DIV1; /* 72MHz */
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2) != HAL_OK) {
        Error_Handler();
    }
}

static void MX_GPIO_Init(void)
{
    GPIO_InitTypeDef g = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();

    HAL_GPIO_WritePin(LED_GPIO_Port, LED_Pin, GPIO_PIN_SET);       /* 熄（低有效） */
    HAL_GPIO_WritePin(NRF_CSN_GPIO_Port, NRF_CSN_Pin, GPIO_PIN_SET); /* SPI 空闲高 */
    HAL_GPIO_WritePin(NRF_CE_GPIO_Port, NRF_CE_Pin, GPIO_PIN_RESET);

    g.Pin = LED_Pin;
    g.Mode = GPIO_MODE_OUTPUT_PP;
    g.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(LED_GPIO_Port, &g);

    g.Pin = NRF_CSN_Pin;
    g.Mode = GPIO_MODE_OUTPUT_PP;
    g.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(NRF_CSN_GPIO_Port, &g);

    g.Pin = NRF_CE_Pin;
    g.Mode = GPIO_MODE_OUTPUT_PP;
    g.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(NRF_CE_GPIO_Port, &g);

    g.Pin = KEY_Pin;
    g.Mode = GPIO_MODE_INPUT;
    g.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(KEY_GPIO_Port, &g);

    g.Pin = NRF_IRQ_Pin;
    g.Mode = GPIO_MODE_INPUT;
    g.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(NRF_IRQ_GPIO_Port, &g);

    /* SPI1：SCK/MOSI 复用推挽，MISO 浮空输入 */
    g.Pin = GPIO_PIN_5 | GPIO_PIN_7;
    g.Mode = GPIO_MODE_AF_PP;
    g.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOA, &g);
    g.Pin = GPIO_PIN_6;
    g.Mode = GPIO_MODE_INPUT;
    g.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &g);

    /* USART1：PA9 TX 复用推挽，PA10 RX 浮空输入 */
    g.Pin = GPIO_PIN_9;
    g.Mode = GPIO_MODE_AF_PP;
    g.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOA, &g);
    g.Pin = GPIO_PIN_10;
    g.Mode = GPIO_MODE_INPUT;
    g.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &g);

    /* TIM2：PA0–PA3；TIM4：PB6–PB9（PWM 输出） */
    g.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3;
    g.Mode = GPIO_MODE_AF_PP;
    g.Speed = GPIO_SPEED_FREQ_LOW; /* 50Hz 信号，2MHz 档足够 */
    HAL_GPIO_Init(GPIOA, &g);
    g.Pin = GPIO_PIN_6 | GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9;
    HAL_GPIO_Init(GPIOB, &g);
}

static void MX_SPI1_Init(void)
{
    hspi1.Instance = SPI1;
    hspi1.Init.Mode = SPI_MODE_MASTER;
    hspi1.Init.Direction = SPI_DIRECTION_2LINES;
    hspi1.Init.DataSize = SPI_DATASIZE_8BIT;
    hspi1.Init.CLKPolarity = SPI_POLARITY_LOW;
    hspi1.Init.CLKPhase = SPI_PHASE_1EDGE;
    hspi1.Init.NSS = SPI_NSS_SOFT;
    /* APB2 72MHz / 8 = 9MHz（nRF24 SPI 上限 10MHz） */
    hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_8;
    hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB;
    hspi1.Init.TIMode = SPI_TIMODE_DISABLE;
    hspi1.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
    hspi1.Init.CRCPolynomial = 10;
    if (HAL_SPI_Init(&hspi1) != HAL_OK) {
        Error_Handler();
    }
}

static void pwm_tim_init(TIM_HandleTypeDef *htim, TIM_TypeDef *inst)
{
    htim->Instance = inst;
    htim->Init.Prescaler = 72 - 1;    /* 72MHz / 72 = 1MHz */
    htim->Init.CounterMode = TIM_COUNTERMODE_UP;
    htim->Init.Period = 20000 - 1;    /* 1MHz / 20000 = 50Hz */
    htim->Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    htim->Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
    if (HAL_TIM_PWM_Init(htim) != HAL_OK) {
        Error_Handler();
    }

    TIM_OC_InitTypeDef oc = {0};
    oc.OCMode = TIM_OCMODE_PWM1;
    oc.Pulse = 1500;
    oc.OCPolarity = TIM_OCPOLARITY_HIGH;
    oc.OCFastMode = TIM_OCFAST_DISABLE;
    for (uint32_t ch = TIM_CHANNEL_1; ch <= TIM_CHANNEL_4; ch++) {
        if (HAL_TIM_PWM_ConfigChannel(htim, &oc, ch) != HAL_OK) {
            Error_Handler();
        }
        if (HAL_TIM_PWM_Start(htim, ch) != HAL_OK) {
            Error_Handler();
        }
    }
    /* 启动计时器但关输出：未收到首个有效控制帧前不输出 */
    for (uint32_t ch = TIM_CHANNEL_1; ch <= TIM_CHANNEL_4; ch++) {
        TIM_CCxChannelCmd(htim->Instance, ch, TIM_CCx_DISABLE);
    }
}

static void MX_TIM2_Init(void)
{
    pwm_tim_init(&htim2, TIM2);
}

static void MX_TIM4_Init(void)
{
    pwm_tim_init(&htim4, TIM4);
}

static void MX_USART1_UART_Init(void)
{
    huart1.Instance = USART1;
    huart1.Init.BaudRate = 115200;
    huart1.Init.WordLength = UART_WORDLENGTH_8B;
    huart1.Init.StopBits = UART_STOPBITS_1;
    huart1.Init.Parity = UART_PARITY_NONE;
    huart1.Init.Mode = UART_MODE_TX_RX;
    huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart1.Init.OverSampling = UART_OVERSAMPLING_16;
    if (HAL_UART_Init(&huart1) != HAL_OK) {
        Error_Handler();
    }
}

static void MX_IWDG_Init(void)
{
    hiwdg.Instance = IWDG;
    hiwdg.Init.Prescaler = IWDG_PRESCALER_64; /* LSI 40kHz / 64 = 625Hz */
    hiwdg.Init.Reload = 625;                  /* ≈1000ms */
    if (HAL_IWDG_Init(&hiwdg) != HAL_OK) {
        Error_Handler();
    }
}

static char s_line[64];
static unsigned s_len;

static void handle_line(char *line)
{
    if (strcmp(line, "stat") == 0) {
        printf("rx alive, ms=%lu\r\n", (unsigned long)yjr_ms_now());
        return;
    }
    if (strcmp(line, "radio") == 0) {
        uint8_t st = 0;
        uint8_t cfg = 0;
        uint8_t rfch = 0;
        yjr_nrf24_selftest(&st, &cfg, &rfch);
        printf("nRF24 STATUS=0x%02X CONFIG=0x%02X RF_CH=0x%02X\r\n", st, cfg, rfch);
        return;
    }
    if (strncmp(line, "pwm all ", 8) == 0) {
        unsigned us = 0;
        if (sscanf(line + 8, "%u", &us) != 1) {
            printf("usage: pwm all <1000-2000>\r\n");
            return;
        }
        unsigned applied = 0;
        for (unsigned ch = 1; ch <= 8u; ch++) {
            applied = yjr_pwm_set(ch, us);
        }
        printf("pwm all %u us\r\n", applied);
        return;
    }
    if (strncmp(line, "pwm ", 4) == 0) {
        unsigned ch = 0;
        unsigned us = 0;
        unsigned applied = 0;
        if (sscanf(line + 4, "%u %u", &ch, &us) == 2) {
            applied = yjr_pwm_set(ch, us);
        }
        if (applied != 0u) {
            printf("pwm ch%u = %u us\r\n", ch, applied);
        } else {
            printf("usage: pwm <1-8> <1000-2000>\r\n");
        }
        return;
    }
    printf("unknown: %s\r\n", line);
}

static void poll_uart(void)
{
    int c;
    while ((c = yjr_console_getc()) >= 0) {
        if (c == '\r' || c == '\n') {
            if (s_len > 0u) {
                s_line[s_len] = '\0';
                handle_line(s_line);
                s_len = 0u;
            }
        } else if (s_len < sizeof(s_line) - 1u) {
            s_line[s_len++] = (char)c;
            yjr_console_putc((char)c); /* 回显 */
        }
    }
}

int main(void)
{
    HAL_Init();
    SystemClock_Config();
    yjr_timebase_init();
    MX_GPIO_Init();
    MX_SPI1_Init();
    MX_USART1_UART_Init();
    MX_TIM2_Init();
    MX_TIM4_Init();
    MX_IWDG_Init();

    setvbuf(stdout, NULL, _IONBF, 0); /* nano+nosys 默认全缓冲 */

    bool cfg_ok = yjr_flashcfg_load(); /* 绑定/failsafe 预设，坏则回默认安全值 */
    yjr_link_init();                   /* 只清 RAM 状态；射频参数由 apply_cfg/绑定模式配置 */
    yjr_link_set_failsafe(yjr_flashcfg()->failsafe_us, yjr_flashcfg()->failsafe_ms);
    yjr_nrf24_init();

    printf("\r\nyuj-rx boot: 72MHz, build %s %s\r\n", __DATE__, __TIME__);
    printf("rx cfg: %s, failsafe=%ums\r\n", cfg_ok ? "flash" : "defaults",
           (unsigned)yjr_flashcfg()->failsafe_ms);

    /* 上电 5s 内按住 PB11 进绑定；否则按 flash 地址/种子起链路 */
    bool bind = false;
    uint32_t t0 = yjr_ms_now();
    while ((yjr_ms_now() - t0) < 5000u) {
        if (HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_RESET) {
            bind = true;
            break;
        }
        HAL_IWDG_Refresh(&hiwdg);
    }
    if (bind) {
        (void)yjr_bind_enter();
        printf("rx bind mode: ch=%u, 4Hz LED, waiting request\r\n", (unsigned)YJ_LINK_BIND_CH);
    } else {
        yjr_link_apply_cfg();
    }

    uint32_t last_lq = 0;
    uint32_t last_led = 0;
    uint32_t last_print = 0;
    for (;;) {
        HAL_IWDG_Refresh(&hiwdg);
        if (yjr_link_failsafe_take()) {
            for (unsigned ch = 1; ch <= 8u; ch++) {
                yjr_pwm_set(ch, yjr_link_failsafe_us(ch));
            }
        }
        if (yjr_ms_now() - last_lq >= 1000u) {
            last_lq = yjr_ms_now();
            yjr_link_tick_1s(last_lq);
        }
        /* PC13：绑定中 4Hz 快闪，failsafe 中 1Hz 周期，否则 1s 慢闪 */
        uint32_t led_half_ms = yjr_bind_active() ? 125u
                               : yjr_link_failsafe_active() ? 250u
                                                            : 1000u;
        if (yjr_ms_now() - last_led >= led_half_ms) {
            last_led = yjr_ms_now();
            HAL_GPIO_TogglePin(LED_GPIO_Port, LED_Pin);
        }
        /* 状态行 2s 一次：打印本身阻塞轮询，缩短高频丢帧窗口 */
        if (yjr_ms_now() - last_print >= 2000u) {
            last_print = yjr_ms_now();
            yjr_link_stat_t st;
            yjr_link_stat(&st);
            printf("rx alive %lu ms, frames=%lu bad=%u hop=%u ch=%u lq_up=%u%% hb_tx=%lu hb_fail=%u cfg_fail=%u fs=%u bind=%u\r\n",
                   (unsigned long)last_print, (unsigned long)st.rx_frames, st.rx_bad, st.last_hop,
                   st.channel, st.lq_up, (unsigned long)st.hb_tx, st.hb_fail, st.cfg_fail,
                   yjr_link_failsafe_active() ? 1u : 0u, yjr_bind_active() ? 1u : 0u);
        }
        if (yjr_bind_active()) {
            (void)yjr_bind_poll();
        } else {
            yjr_link_poll();
        }
        poll_uart();
    }
}
