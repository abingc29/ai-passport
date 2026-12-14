// main/passport_storage.h
// Non-blocking FreeRTOS worker for dual-slot ("slot_a" / "slot_b") atomic NVS
// persistence of Daniel's Passport records.
#pragma once

#include "esp_err.h"
#include "passport_logic.h"
#include <stdbool.h>
#include <stdint.h>

esp_err_t passport_storage_init(void);
bool      passport_storage_load(passport_app_t *app, bool date_uncertain);
esp_err_t passport_storage_start(void);
void      passport_storage_stop(void);
void      passport_storage_enqueue(const passport_save_blob_t *blob);
bool      passport_storage_flush(uint32_t timeout_ms);
