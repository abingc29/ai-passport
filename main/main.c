// main/main.c
// Daniel's Passport — Offline Daily Habit Tracker for FoloToy AI Passport.
// Boots directly into the Harrow-styled application UI (never the baseline test
// menu), checks date certainty on cold/overnight boot, persists state changes
// immediately across power loss in dual-slot NVS, and enters ultra-low-power
// deep sleep after inactivity with any-button GPIO0 wake.
#include "bsp_audio.h"
#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "bsp_i2c.h"
#include "bsp_pins.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "key_guard.h"
#include "passport_logic.h"
#include "passport_storage.h"
#include "passport_ui.h"
#include <sys/time.h>
#include <time.h>

static const char *TAG = "daniels_passport";

#define INPUT_QUEUE_DEPTH         16
#define INPUT_POLL_PERIOD_MS      80
#define KEY_GUARD_MAX_US          (10LL * 1000 * 1000)
#define PASSPORT_RTC_MAGIC        0x44504153u // "DPAS"
#define SHORT_SLEEP_CERTAIN_SEC   (6 * 3600)  // Wakes < 6h keep date certain; overnight prompts check

typedef struct {
    bsp_btn_t btn;
    bsp_btn_ev_t event;
} input_event_t;

static QueueHandle_t s_input_queue;
static TaskHandle_t s_worker_task;
static volatile bool s_input_ready;
static key_guard_t s_key_guard;

static RTC_DATA_ATTR uint32_t s_rtc_magic;
static RTC_DATA_ATTR int64_t  s_rtc_sleep_sec;

static int64_t read_rtc_wall_seconds(void)
{
    struct timeval tv = {0};
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec;
}

static void log_sleep_step(const char *step, esp_err_t err)
{
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Deep sleep %s warning: %s", step, esp_err_to_name(err));
    }
}

static void enter_hardware_deep_sleep(void)
{
    // Refuse deep sleep while any button is physically held down so GPIO0 low-level
    // wakeup does not fire immediately at sleep entry.
    int mv = bsp_button_read_mv();
    if (mv >= 0 && mv < BSP_BTN_MV_RELEASED_MIN) {
        return;
    }

    s_input_ready = false;
    (void)passport_storage_flush(1000);

    ESP_LOGI(TAG, "Inactivity timeout reached; entering deep sleep (any button wakes)");

    int level = 0;
    esp_err_t err = bsp_button_prepare_deep_sleep(&level);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Button handoff for deep sleep failed (%s); restarting",
                 esp_err_to_name(err));
        esp_restart();
        return;
    }

    log_sleep_step("GPIO0 wake arm",
                   esp_deep_sleep_enable_gpio_wakeup(1ULL << BSP_BTN_GPIO,
                                                     ESP_GPIO_WAKEUP_GPIO_LOW));

    // Terminal peripheral shutdown sequence: CW2017 -> ES8311 -> I2S -> I2C -> LCD
    log_sleep_step("CW2017 suspend", bsp_battery_sleep());
    log_sleep_step("ES8311 suspend", bsp_audio_sleep());
    log_sleep_step("I2S pin release", bsp_audio_prepare_deep_sleep());
    log_sleep_step("I2C pin release", bsp_i2c_prepare_deep_sleep());

    if (!bsp_lvgl_lock(1000)) {
        ESP_LOGE(TAG, "Could not acquire LVGL lock before deep sleep; restarting");
        esp_restart();
        return;
    }
    log_sleep_step("ST7789 suspend", bsp_display_prepare_deep_sleep());

    s_rtc_magic = PASSPORT_RTC_MAGIC;
    s_rtc_sleep_sec = read_rtc_wall_seconds();

    esp_deep_sleep_start();
    esp_restart();
}

static void app_worker_task(void *arg)
{
    (void)arg;
    input_event_t ev;
    for (;;) {
        if (xQueueReceive(s_input_queue, &ev, pdMS_TO_TICKS(INPUT_POLL_PERIOD_MS)) == pdTRUE) {
            passport_ui_on_button(ev.btn, ev.event);
        }
        uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
        if (passport_ui_poll_idle_and_repeat(now_ms)) {
            enter_hardware_deep_sleep();
        }
    }
}

static esp_err_t app_worker_init(void)
{
    s_input_queue = xQueueCreate(INPUT_QUEUE_DEPTH, sizeof(input_event_t));
    if (!s_input_queue) {
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreate(app_worker_task, "passport_app", 4096, NULL, 5, &s_worker_task) != pdPASS) {
        vQueueDelete(s_input_queue);
        s_input_queue = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

static void app_worker_deinit(void)
{
    s_input_ready = false;
    if (s_worker_task) {
        vTaskDelete(s_worker_task);
        s_worker_task = NULL;
    }
    if (s_input_queue) {
        vQueueDelete(s_input_queue);
        s_input_queue = NULL;
    }
}

// Runs on the button component's shared esp_timer task; enqueue only and return immediately.
static void on_key(bsp_btn_t btn, bsp_btn_ev_t ev, void *user)
{
    (void)user;
    // Consume deep-sleep key-wake guard BEFORE readiness check so an early release
    // disarms the guard instead of dropping the first user press after boot.
    const bool was_armed = s_key_guard.armed;
    if (key_guard_consume(&s_key_guard, ev == BSP_BTN_RELEASE, esp_timer_get_time())) {
        if (was_armed && !s_key_guard.armed) {
            ESP_LOGI(TAG, "Wake key released; input armed");
        }
        return;
    }
    if (!s_input_ready || !s_input_queue) {
        return;
    }
    const input_event_t input = { .btn = btn, .event = ev };
    (void)xQueueSend(s_input_queue, &input, 0);
}

void app_main(void)
{
    ESP_LOGI(TAG, "Daniel's Passport starting");

    const uint32_t wake_causes = esp_sleep_get_wakeup_causes();
    if (wake_causes & (1u << ESP_SLEEP_WAKEUP_GPIO)) {
        key_guard_arm(&s_key_guard, esp_timer_get_time(), KEY_GUARD_MAX_US);
        ESP_LOGI(TAG, "GPIO key wake detected: guarding held wake key until release");
    }

    // Determine whether today's date is certain (short deep-sleep wake) or uncertain
    // (cold power-on, battery loss, first boot, or long overnight sleep).
    bool date_uncertain = true;
    if (esp_reset_reason() == ESP_RST_DEEPSLEEP && s_rtc_magic == PASSPORT_RTC_MAGIC) {
        int64_t now_sec = read_rtc_wall_seconds();
        int64_t slept_sec = now_sec - s_rtc_sleep_sec;
        if (slept_sec >= 0 && slept_sec < SHORT_SLEEP_CERTAIN_SEC) {
            date_uncertain = false;
        }
    }

    // 1. Initialize NVS and restore persisted habit tracker records if available.
    esp_err_t nvs_err = passport_storage_init();
    passport_app_t *app = passport_ui_app();
    const passport_date_t default_date = { 2026, 12, 13 };
    passport_app_init(app, default_date, true);

    bool restored = false;
    if (nvs_err == ESP_OK) {
        restored = passport_storage_load(app, date_uncertain);
        (void)passport_storage_start();
    }

    // 2. Initialize board peripherals via BSP.
    bsp_i2c_init();
    if (bsp_display_init() != ESP_OK || !bsp_lvgl_init()) {
        ESP_LOGE(TAG, "Display/LVGL init failed (MOSI=%d SCLK=%d CS=%d DC=%d BL=%d)",
                 BSP_LCD_MOSI, BSP_LCD_SCLK, BSP_LCD_CS, BSP_LCD_DC, BSP_LCD_BL);
        return;
    }
    bsp_display_backlight(100);

    bool battery_ok = (bsp_battery_init() == ESP_OK);

    // Offline silent application: suspend ES8311 immediately so codec burns minimal standby power.
    if (bsp_audio_init() == ESP_OK) {
        (void)bsp_audio_sleep();
    }

    esp_err_t worker_err = app_worker_init();
    esp_err_t button_err = (worker_err == ESP_OK)
        ? bsp_button_init(on_key, NULL)
        : ESP_ERR_INVALID_STATE;
    if (worker_err != ESP_OK || button_err != ESP_OK) {
        ESP_LOGE(TAG, "Button subsystem init failed (worker=%s btn=%s)",
                 esp_err_to_name(worker_err), esp_err_to_name(button_err));
        if (worker_err == ESP_OK) {
            app_worker_deinit();
        }
    } else if (s_key_guard.armed) {
        const bool released = bsp_button_read_mv() >= BSP_BTN_MV_RELEASED_MIN;
        key_guard_sync_released(&s_key_guard, released);
    }

    // 3. Enter redesigned Harrow UI directly.
    if (bsp_lvgl_lock(1000)) {
        passport_ui_enter(battery_ok);
        bsp_lvgl_unlock();
        s_input_ready = (worker_err == ESP_OK && button_err == ESP_OK);
    }

    ESP_LOGI(TAG, "Daniel's Passport ready: restored=%d date_uncertain=%d battery=%d buttons=%d",
             restored, date_uncertain, battery_ok, s_input_ready);
}
