// main/passport_ui.h
// Harrow International School Hong Kong inspired LVGL 9 interface for
// Daniel's Passport (240x320 portrait, r=30 rounded corners, pure English).
#pragma once

#include "bsp_button.h"
#include "passport_logic.h"
#include <stdbool.h>
#include <stdint.h>

// Staged inactivity power management
#define PASSPORT_IDLE_DIM_MS         25000u   // Dim backlight to 20% after 25 s
#define PASSPORT_IDLE_SCREEN_OFF_MS  60000u   // Turn screen off after 60 s (instant wake on any key)
#define PASSPORT_IDLE_DEEP_SLEEP_MS  180000u  // Enter hardware deep sleep after 3 min

passport_app_t *passport_ui_app(void);

// Must be called while holding bsp_lvgl_lock().
void passport_ui_enter(bool battery_available);
void passport_ui_exit(void);

// Called from the dedicated application input task (acquires bsp_lvgl_lock internally
// for UI updates and enqueues NVS writes outside the LVGL lock only on state change).
void passport_ui_on_button(bsp_btn_t btn, bsp_btn_ev_t ev);

// Periodic 100 ms tick from the application worker task to handle held-key repeat,
// battery indicator refresh, and staged idle dim / screen-off / deep-sleep request.
// Returns true when deep-sleep idle threshold has been reached and no key is held.
bool passport_ui_poll_idle_and_repeat(uint32_t now_ms);
