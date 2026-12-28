#pragma once

/** 串口调试 CLI（App 层展示/交互模块）：
 *  终端式输入（提示符/回显/退格）、命令分发与各命令实现、link watch 周期输出。
 *  底层串口收发见 log.h。
 */

void yjr_cli_init(void);   /* 初始化串口收发与终端状态 */
void yjr_cli_prompt(void); /* 启动日志输出完成后显示提示符 */
void yjr_cli_poll(void);   /* 主循环调用：处理输入与 link watch 周期打印 */
