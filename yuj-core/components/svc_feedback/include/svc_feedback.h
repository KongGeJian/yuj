#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "yjc_events.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 反馈服务：震动 + 提示音，表驱动 + 100ms 同 id 去重。
 * 10 键按键反馈仅提示音、无震动；震动用于低电/链路等系统告警及后续开火/撞击场景。
 * 事件订阅：POWER（低电/严重低电/故障）、LINK（DOWN/BIND_OK）、MODEL（切换）。
 * 音调在 feedback 任务内阻塞播放（16kHz 正弦），不占 UI 任务。
 */

/** 初始化马达/音频 HAL 与队列（可重复调用）。 */
esp_err_t yjc_feedback_init(void);

/** 启动反馈任务（优先级 3、core 0、栈 3072）。 */
esp_err_t yjc_feedback_start(void);

/** 投递一次反馈动作（非阻塞；队列满则丢弃）。 */
esp_err_t yjc_feedback_play(yjc_feedback_id_t id);

/** 全局静音（只关震动，音频保留）。 */
void yjc_feedback_set_mute(bool mute);

/** 按键提示音开关（只影响 10 键按键音，系统告警音不受影响）。 */
void yjc_feedback_set_key_beep(bool on);

/** 设备检查：播放单频测试音（不受静音/去重影响）。 */
esp_err_t yjc_feedback_test_tone(uint32_t freq_hz, uint32_t duration_ms);

/** 设备检查：马达按逻辑强度（%）转动 duration_ms 后停止。 */
esp_err_t yjc_feedback_test_motor(uint8_t percent, uint32_t duration_ms);

#ifdef __cplusplus
}
#endif
