#include "svc_storage.h"

#include "esp_check.h"
#include "esp_log.h"
#include "nvs_flash.h"

static const char *TAG = "svc_storage";

esp_err_t yjc_storage_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        /* 分区写满或版本升级：擦除后重建（schema 迁移在应用层做，见 law §5） */
        ESP_LOGW(TAG, "nvs needs erase (%s)", esp_err_to_name(err));
        ESP_RETURN_ON_ERROR(nvs_flash_erase(), TAG, "nvs erase failed");
        err = nvs_flash_init();
    }
    ESP_RETURN_ON_ERROR(err, TAG, "nvs init failed");
    return ESP_OK;
}

esp_err_t storage_self_test(void)
{
    nvs_handle_t handle;
    ESP_RETURN_ON_ERROR(nvs_open("selftest", NVS_READWRITE, &handle), TAG, "nvs open");

    const uint32_t magic = 0x594A5531; /* "YUJ1" */
    esp_err_t err = nvs_set_u32(handle, "magic", magic);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }

    uint32_t readback = 0;
    if (err == ESP_OK) {
        err = nvs_get_u32(handle, "magic", &readback);
    }
    nvs_close(handle);

    if (err != ESP_OK) {
        return err;
    }
    return readback == magic ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t yjc_storage_ensure_schema(void)
{
    nvs_handle_t handle;
    ESP_RETURN_ON_ERROR(nvs_open(YJC_NVS_META, NVS_READWRITE, &handle), TAG, "meta open");
    uint32_t ver = 0;
    esp_err_t err = nvs_get_u32(handle, YJC_NVS_KEY_SCHEMA, &ver);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        err = nvs_set_u32(handle, YJC_NVS_KEY_SCHEMA, YJC_NVS_SCHEMA_VERSION);
        if (err == ESP_OK) {
            err = nvs_commit(handle);
        }
    }
    nvs_close(handle);
    return err;
}
