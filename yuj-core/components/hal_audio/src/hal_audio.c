#include "hal_audio.h"

#include <math.h>

#include "board.h"
#include "driver/i2s_std.h"
#include "esp_check.h"
#include "esp_log.h"

static const char *TAG = "hal_audio";

#define AUDIO_SAMPLE_RATE      16000
#define AUDIO_AMPLITUDE        6000 /* 约 18% 满幅，自检控制音量 */
#define AUDIO_FRAMES_PER_CHUNK 256

static i2s_chan_handle_t s_tx;
static int16_t s_frames[AUDIO_FRAMES_PER_CHUNK * 2]; /* 立体声交织 */

esp_err_t yjc_audio_init(void)
{
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    /* 播完 tone 后 DMA 无新数据：auto_clear 让 TX 自动补 0（否则硬件反复重发最后一块缓冲 →  speaker 长鸣） */
    chan_cfg.auto_clear = true;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&chan_cfg, &s_tx, NULL), TAG, "i2s new channel");

    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_SAMPLE_RATE),
        /* MAX98357A 的 SD 脚硬件接电平：左右声道送同一数据，兼容各 SD 档位 */
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg =
            {
                .mclk = I2S_GPIO_UNUSED,
                .bclk = BOARD_I2S_PIN_BCLK,
                .ws = BOARD_I2S_PIN_LRC,
                .dout = BOARD_I2S_PIN_DIN,
                .din = I2S_GPIO_UNUSED,
                .invert_flags =
                    {
                        .mclk_inv = false,
                        .bclk_inv = false,
                        .ws_inv = false,
                    },
            },
    };
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(s_tx, &std_cfg), TAG, "i2s std init");
    ESP_RETURN_ON_ERROR(i2s_channel_enable(s_tx), TAG, "i2s enable");

    ESP_LOGI(TAG, "MAX98357A I2S ready (%d Hz, bclk=%d lrc=%d din=%d)", AUDIO_SAMPLE_RATE, BOARD_I2S_PIN_BCLK,
             BOARD_I2S_PIN_LRC, BOARD_I2S_PIN_DIN);
    return ESP_OK;
}

static esp_err_t audio_write_chunk(uint32_t frames)
{
    size_t written = 0;
    return i2s_channel_write(s_tx, s_frames, frames * 2u * sizeof(int16_t), &written, 1000);
}

static esp_err_t audio_push_frame(int16_t sample, uint32_t *chunk)
{
    s_frames[*chunk * 2] = sample;
    s_frames[*chunk * 2 + 1] = sample;
    if (++(*chunk) != AUDIO_FRAMES_PER_CHUNK) {
        return ESP_OK;
    }
    esp_err_t err = audio_write_chunk(*chunk);
    *chunk = 0u;
    return err;
}

static esp_err_t audio_emit_tone(uint32_t frames, float *phase, float phase_step, float two_pi, uint32_t *chunk)
{
    for (uint32_t i = 0u; i < frames; i++) {
        int16_t sample = (int16_t)(AUDIO_AMPLITUDE * sinf(*phase));
        *phase += phase_step;
        if (*phase >= two_pi) {
            *phase -= two_pi;
        }
        esp_err_t err = audio_push_frame(sample, chunk);
        if (err != ESP_OK) {
            return err;
        }
    }
    return ESP_OK;
}

static esp_err_t audio_emit_gap(uint32_t frames, uint32_t *chunk)
{
    for (uint32_t i = 0u; i < frames; i++) {
        esp_err_t err = audio_push_frame(0, chunk);
        if (err != ESP_OK) {
            return err;
        }
    }
    return ESP_OK;
}

static esp_err_t audio_tone_stream(uint32_t freq_hz, uint32_t on_ms, uint32_t gap_ms, uint32_t count)
{
    if (s_tx == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (freq_hz == 0u || freq_hz >= AUDIO_SAMPLE_RATE / 2u || count == 0u) {
        return ESP_ERR_INVALID_ARG;
    }
    const uint32_t on_frames = (AUDIO_SAMPLE_RATE * on_ms) / 1000u;
    const uint32_t gap_frames = (AUDIO_SAMPLE_RATE * gap_ms) / 1000u;
    if (on_frames == 0u) {
        return ESP_ERR_INVALID_ARG;
    }
    const float two_pi = 2.0f * (float)M_PI;
    const float phase_step = two_pi * (float)freq_hz / (float)AUDIO_SAMPLE_RATE;
    float phase = 0.0f;
    uint32_t chunk = 0u;
    for (uint32_t rep = 0u; rep < count; rep++) {
        esp_err_t err = audio_emit_tone(on_frames, &phase, phase_step, two_pi, &chunk);
        if (err != ESP_OK) {
            return err;
        }
        if (rep + 1u < count) {
            err = audio_emit_gap(gap_frames, &chunk);
            if (err != ESP_OK) {
                return err;
            }
        }
    }
    if (chunk > 0u) {
        return audio_write_chunk(chunk);
    }
    return ESP_OK;
}

esp_err_t audio_tone(uint32_t freq_hz, uint32_t duration_ms)
{
    return audio_tone_stream(freq_hz, duration_ms, 0u, 1u);
}

esp_err_t audio_play_tones(const uint16_t *seq)
{
    if (seq == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    for (const uint16_t *t = seq; t[0] != 0u; t += 2u) {
        if (t[1] == 0u) {
            break;
        }
        ESP_RETURN_ON_ERROR(audio_tone((uint32_t)t[0], (uint32_t)t[1]), TAG, "tone");
    }
    return ESP_OK;
}

esp_err_t audio_tone_repeat(uint32_t freq_hz, uint32_t on_ms, uint32_t gap_ms, uint32_t count)
{
    return audio_tone_stream(freq_hz, on_ms, gap_ms, count);
}
