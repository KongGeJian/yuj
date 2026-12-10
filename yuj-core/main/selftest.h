#pragma once

/**
 * 硬件自检（bring-up self-test）：逐项初始化并验证各 HAL，串口输出 PASS/FAIL 与汇总，
 * 随后进入 1Hz 循环监控（输入/电源/充电/链路原始状态）。
 * 由 CONFIG_YJC_SELFTEST 开启；与正式服务/UI/链路互斥，测完关闭后重烧正式固件。
 */

void yjc_selftest_run(void);
