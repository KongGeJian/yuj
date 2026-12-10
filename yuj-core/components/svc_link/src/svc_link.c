#include "svc_link.h"

#include "esp_log.h"

#include "yjc_events.h"

ESP_EVENT_DEFINE_BASE(YJC_EVENT_LINK);

static const char *TAG = "svc_link";

esp_err_t yjc_link_init(void)
{
    /* E 段实现：链路调度任务（4ms 节拍）+ 绑定/failsafe 状态机 */
    ESP_LOGW(TAG, "link init (stub)");
    return ESP_OK;
}
