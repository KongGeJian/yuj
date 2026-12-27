#pragma once

/** 业务入口（App 层，CubeMX 不生成）：
 *  app_init  —— 时基、PWM 门控、配置载入、链路/射频初始化、上电绑定窗
 *  app_loop  —— 主循环体：喂狗、failsafe 应用、LQ/状态行/LED、链路轮询、串口调试 CLI 命令解析
 */
void app_init(void);
void app_loop(void);
