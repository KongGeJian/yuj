#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/**
 * bring-up 演示：逐个初始化并验证各 HAL/服务（不实现业务功能）。
 * 覆盖：NVS、RGB 灯、LCD、喇叭、马达、电池采样、ADS7828、TCA9555/按键、nRF24。
 */
void core_demo_run(void);

#ifdef __cplusplus
}
#endif
