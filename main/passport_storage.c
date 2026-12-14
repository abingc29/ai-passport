// main/passport_storage.c
// Dual-slot ping-pong NVS persistence for Daniel's Passport.
// Writes occur ONLY when domain state changes, alternating between "slot_a"
// and "slot_b" so power loss mid-commit never corrupts the previous record.
#include "passport_storage.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "passport_nvs";

#define PASSPORT_NVS_NAMESPACE "dpassport"
#define PASSPORT_NVS_SLOT_A    "slot_a"
#define PASSPORT_NVS_SLOT_B    "slot_b"

static SemaphoreHandle_t s_lock;
static SemaphoreHandle_t s_stopped;
static TaskHandle_t s_task;
static passport_save_blob_t s_staged_blob;
static bool s_has_staged;
static volatile bool s_writing;
static volatile bool s_stop_req;

esp_err_t passport_storage_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS requires format (%s); reinitializing NVS partition",
                 esp_err_to_name(err));
        err = nvs_flash_erase();
        if (err == ESP_OK) {
            err = nvs_flash_init();
        }
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(err));
    }
    return err;
}

static bool read_slot(nvs_handle_t handle, const char *key, passport_save_blob_t *out_blob)
{
    size_t len = sizeof(*out_blob);
    esp_err_t err = nvs_get_blob(handle, key, out_blob, &len);
    return (err == ESP_OK && len == sizeof(*out_blob));
}

bool passport_storage_load(passport_app_t *app, bool date_uncertain)
{
    if (!app) {
        return false;
    }

    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(PASSPORT_NVS_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        ESP_LOGI(TAG, "No prior NVS record found (%s); starting fresh", esp_err_to_name(err));
        return false;
    }

    static passport_save_blob_t slot_a;
    static passport_save_blob_t slot_b;
    const bool has_a = read_slot(handle, PASSPORT_NVS_SLOT_A, &slot_a);
    const bool has_b = read_slot(handle, PASSPORT_NVS_SLOT_B, &slot_b);
    nvs_close(handle);

    const int pick = passport_pick_newest_slot(&slot_a, has_a, &slot_b, has_b);
    if (pick < 0) {
        ESP_LOGW(TAG, "No valid CRC-32 save slot (has_a=%d has_b=%d)", has_a, has_b);
        return false;
    }

    const passport_save_blob_t *chosen = (pick == 0) ? &slot_a : &slot_b;
    if (!passport_deserialize(app, chosen, date_uncertain)) {
        return false;
    }

    ESP_LOGI(TAG, "Restored slot_%c gen=%lu date=%04u-%02u-%02u days=%u",
             (pick == 0) ? 'a' : 'b',
             (unsigned long)chosen->generation,
             (unsigned)chosen->current_date.year,
             (unsigned)chosen->current_date.month,
             (unsigned)chosen->current_date.day,
             (unsigned)chosen->record_count);
    return true;
}

static esp_err_t commit_blob_to_nvs(const passport_save_blob_t *blob)
{
    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(PASSPORT_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }

    const char *key = ((blob->generation & 1u) != 0u) ? PASSPORT_NVS_SLOT_A : PASSPORT_NVS_SLOT_B;
    err = nvs_set_blob(handle, key, blob, sizeof(*blob));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}

static void storage_worker_task(void *arg)
{
    (void)arg;
    static passport_save_blob_t local_blob;

    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));

        for (;;) {
            bool have_work = false;
            if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(200)) == pdTRUE) {
                if (s_has_staged) {
                    local_blob = s_staged_blob;
                    s_has_staged = false;
                    s_writing = true;
                    have_work = true;
                }
                xSemaphoreGive(s_lock);
            }
            if (!have_work) {
                break;
            }

            esp_err_t err = commit_blob_to_nvs(&local_blob);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "NVS commit failed: %s", esp_err_to_name(err));
            } else {
                ESP_LOGI(TAG, "Saved gen=%lu (%u day records)",
                         (unsigned long)local_blob.generation,
                         (unsigned)local_blob.record_count);
            }

            if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(200)) == pdTRUE) {
                s_writing = false;
                xSemaphoreGive(s_lock);
            } else {
                s_writing = false;
            }
        }

        if (s_stop_req) {
            break;
        }
    }

    xSemaphoreGive(s_stopped);
    for (;;) {
        vTaskSuspend(NULL);
    }
}

esp_err_t passport_storage_start(void)
{
    if (s_task) {
        return ESP_OK;
    }

    s_lock = xSemaphoreCreateMutex();
    s_stopped = xSemaphoreCreateBinary();
    if (!s_lock || !s_stopped) {
        if (s_lock) { vSemaphoreDelete(s_lock); s_lock = NULL; }
        if (s_stopped) { vSemaphoreDelete(s_stopped); s_stopped = NULL; }
        return ESP_ERR_NO_MEM;
    }

    s_has_staged = false;
    s_writing = false;
    s_stop_req = false;
    if (xTaskCreate(storage_worker_task, "passport_nvs", 3584, NULL, 3, &s_task) != pdPASS) {
        vSemaphoreDelete(s_lock);
        vSemaphoreDelete(s_stopped);
        s_lock = NULL;
        s_stopped = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void passport_storage_stop(void)
{
    if (!s_task) {
        return;
    }
    s_stop_req = true;
    xTaskNotifyGive(s_task);
    if (s_stopped) {
        (void)xSemaphoreTake(s_stopped, pdMS_TO_TICKS(2000));
    }
    vTaskDelete(s_task);
    s_task = NULL;
    if (s_lock) { vSemaphoreDelete(s_lock); s_lock = NULL; }
    if (s_stopped) { vSemaphoreDelete(s_stopped); s_stopped = NULL; }
}

void passport_storage_enqueue(const passport_save_blob_t *blob)
{
    if (!blob || !s_task || !s_lock) {
        return;
    }
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_staged_blob = *blob;
        s_has_staged = true;
        xSemaphoreGive(s_lock);
        xTaskNotifyGive(s_task);
    }
}

bool passport_storage_flush(uint32_t timeout_ms)
{
    if (!s_task || !s_lock) {
        return true;
    }
    const TickType_t start = xTaskGetTickCount();
    const TickType_t budget = pdMS_TO_TICKS(timeout_ms);
    for (;;) {
        bool idle = false;
        if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(50)) == pdTRUE) {
            idle = (!s_has_staged && !s_writing);
            xSemaphoreGive(s_lock);
        }
        if (idle) {
            return true;
        }
        if ((xTaskGetTickCount() - start) >= budget) {
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
