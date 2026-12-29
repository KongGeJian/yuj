#pragma once

/** 业务入口（App 层，CubeMX 不生成）：
 *  app_init  —— 时基、PWM 门控、配置载入、链路/射频初始化
 *  app_loop  —— 主循环体：上电绑定窗状态机、喂狗、failsafe 应用、LQ/LED、链路/CLI 轮询
 */
void app_init(void);
void app_loop(void);
