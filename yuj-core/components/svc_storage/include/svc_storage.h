#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 存储服务：NVS 初始化与命名空间访问。
 * 模型/绑定/设置均带 schema 版本号 + 迁移函数（yuj-core/law §5）。
 */
/* NVS 命名空间与键（唯一真源，禁止在组件内散落魔法字符串） */
#define YJC_NVS_CFG            "cfg"   /* 全局设置/校准 */
#define YJC_NVS_MODEL          "model" /* 模型实例（含绑定信息） */
#define YJC_NVS_META           "meta"  /* schema 版本 */
#define YJC_NVS_KEY_SCHEMA     "schema"
#define YJC_NVS_KEY_BAT_CAL    "bat_cal" /* 电池电压单点标定系数（Q16，1.0 = 65536） */
#define YJC_NVS_KEY_LED_ON     "led_on"  /* 状态灯/Logo 背光开关 0/1 */
#define YJC_NVS_KEY_LED_BRI    "led_bri" /* 状态灯亮度档位 0低/1中/2高 */
#define YJC_NVS_KEY_MPU_CAL    "mpu_cal" /* MPU6050 零偏校准三轴 int16（6 字节） */
#define YJC_NVS_SCHEMA_VERSION 1u

esp_err_t yjc_storage_init(void);

/** 确保 meta/schema 存在；缺失时写入当前版本。返回是否需要迁移。 */
esp_err_t yjc_storage_ensure_schema(void);

/** 写读校验一次（自检用，验证 NVS 分区可读写）。 */
esp_err_t storage_self_test(void);

#ifdef __cplusplus
}
#endif
