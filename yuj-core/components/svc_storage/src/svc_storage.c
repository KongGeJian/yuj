#include "svc_storage.h"

#include <string.h>

#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_image_format.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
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

static uint32_t image_len_or_zero(const esp_partition_t *part)
{
    if (part == NULL) {
        return 0u;
    }
    esp_partition_pos_t pos = {.offset = part->address, .size = part->size};
    esp_image_metadata_t meta;
    memset(&meta, 0, sizeof(meta));
    return (esp_image_get_metadata(&pos, &meta) == ESP_OK) ? (uint32_t)meta.image_len : 0u;
}

esp_err_t yjc_storage_get_usage(yjc_storage_usage_t *out)
{
    ESP_RETURN_ON_FALSE(out != NULL, ESP_ERR_INVALID_ARG, TAG, "usage out NULL");
    memset(out, 0, sizeof(*out));

    const esp_partition_t *run = esp_ota_get_running_partition();
    const esp_partition_t *ota0 =
        esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
    const esp_partition_t *ota1 =
        esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, NULL);
    const esp_partition_t *other = NULL;
    if (run != NULL) {
        if (ota0 != NULL && run->address == ota0->address) {
            other = ota1;
        } else if (ota1 != NULL && run->address == ota1->address) {
            other = ota0;
        }
    }
    if (run != NULL) {
        strlcpy(out->active_slot, run->label, sizeof(out->active_slot));
        out->app_total = (uint32_t)run->size;
        out->app_used = image_len_or_zero(run);
    }
    if (other != NULL) {
        strlcpy(out->other_slot, other->label, sizeof(out->other_slot));
        out->other_total = (uint32_t)other->size;
        out->other_used = image_len_or_zero(other);
    }

    nvs_stats_t st;
    if (nvs_get_stats(NULL, &st) == ESP_OK) {
        out->nvs_used_entries = (uint32_t)st.used_entries;
        out->nvs_total_entries = (uint32_t)st.total_entries;
        if (st.total_entries > 0u) {
            out->nvs_pct = (uint32_t)((st.used_entries * 100u) / st.total_entries);
        }
    }

    const esp_partition_t *assets =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "assets");
    if (assets != NULL) {
        out->assets_total = (uint32_t)assets->size;
    }
    const esp_partition_t *core =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, NULL);
    if (core != NULL) {
        out->coredump_total = (uint32_t)core->size;
    }
#ifdef CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH
    out->coredump_enabled = true;
#else
    out->coredump_enabled = false;
#endif

    const uint32_t int_caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    size_t ram_total = heap_caps_get_total_size(int_caps);
    size_t ram_free = heap_caps_get_free_size(int_caps);
    out->ram_total = (uint32_t)ram_total;
    out->ram_used = (uint32_t)(ram_total - ram_free);

    size_t ps_total = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
    size_t ps_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    out->psram_total = (uint32_t)ps_total;
    out->psram_used = (uint32_t)(ps_total - ps_free);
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
