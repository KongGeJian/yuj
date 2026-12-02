#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 音频 HAL：MAX98357A（I2S std TX，16kHz/16bit 立体声，双声道同数据）。
 * 只提供原始播放能力（音调/裸 PCM）；提示音与音量策略归上层。
 */

esp_err_t core_audio_init(void);

/** 播放单频正弦音（阻塞到播放完成）。 */
esp_err_t audio_tone(uint32_t freq_hz, uint32_t duration_ms);

/** bring-up 用：三音阶提示音。 */
esp_err_t audio_melody(void);

#ifdef __cplusplus
}
#endif
