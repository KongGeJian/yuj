#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 音频 HAL：MAX98357A（I2S std TX，16kHz/16bit 立体声，双声道同数据）。
 * 提供音调/音序/脉冲串播放原语；提示音表、音量与业务策略归 svc_feedback。
 */

esp_err_t yjc_audio_init(void);

/** 播放单频正弦音（阻塞到发送完成）。 */
esp_err_t audio_tone(uint32_t freq_hz, uint32_t duration_ms);

/** 播放音调序列：freq_hz/dur_ms 成对，freq_hz=0 结束。 */
esp_err_t audio_play_tones(const uint16_t *seq);

/** 播放单频音 on_ms、间隔 gap_ms、重复 count 次（静音间隔按采样点写入，阻塞）。 */
esp_err_t audio_tone_repeat(uint32_t freq_hz, uint32_t on_ms, uint32_t gap_ms, uint32_t count);

#ifdef __cplusplus
}
#endif
