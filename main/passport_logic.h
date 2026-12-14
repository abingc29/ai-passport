// main/passport_logic.h
// Pure C11 habit-tracker domain logic, civil calendar math, 90-day history
// store, 3-button interaction state machine, and CRC-32 dual-slot NVS save
// serializer for "Daniel's Passport".
// Zero ESP-IDF or LVGL dependencies so all logic runs in host unit tests.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PASSPORT_APP_NAME_RAW      "Daniel\xE2\x80\x99s Passport"
#define PASSPORT_APP_NAME_ASCII    "Daniel's Passport"

#define PASSPORT_HABIT_COUNT       4
#define PASSPORT_HABIT_NAME_MAX    18
#define PASSPORT_HABIT_NAME_BUF    20
#define PASSPORT_HISTORY_DAYS      90   // Keeps 90 days (>= 60-day requirement)
#define PASSPORT_WEEK_DAYS         7

#define PASSPORT_YEAR_MIN          2024
#define PASSPORT_YEAR_MAX          2099

#define PASSPORT_SAVE_MAGIC        0x53415044u // "DPAS"
#define PASSPORT_SAVE_VERSION      2u

typedef enum {
    PASSPORT_STATUS_PENDING = 0, // Empty circle
    PASSPORT_STATUS_DONE    = 1, // Gold filled "Done"
    PASSPORT_STATUS_SKIP    = 2, // Outlined "Skip"
} passport_status_t;

typedef struct {
    uint16_t year;
    uint8_t  month; // 1..12
    uint8_t  day;   // 1..31
} passport_date_t;

typedef struct {
    int32_t epoch_day;
    uint8_t status[PASSPORT_HABIT_COUNT];
} passport_day_record_t;

typedef enum {
    PASSPORT_PAGE_BOOT_DATE = 0,          // Uncertain date adjustment on boot
    PASSPORT_PAGE_TODAY,                  // Main 4-habit + 7-box + quote view
    PASSPORT_PAGE_CONFIRM,                // "Done" / "Skip today" / "Back"
    PASSPORT_PAGE_COMPLETION,             // Gold circular seal + enlarged quote + "All done today."
    PASSPORT_PAGE_WEEK,                   // 7 days x 4 small gold dots
    PASSPORT_PAGE_PARENT,                 // Parent menu (Set date / Edit names / Clear mistake / Back)
    PASSPORT_PAGE_PARENT_DATE,            // Year / Month / Day editor
    PASSPORT_PAGE_PARENT_HABITS,          // Pick which of the 4 habits to rename
    PASSPORT_PAGE_PARENT_HABIT_EDIT,      // 3-button character wheel & action editor
    PASSPORT_PAGE_PARENT_CLEAR_DAY,       // Pick a day from history to clear a mistake
    PASSPORT_PAGE_PARENT_CLEAR_HABIT,     // Clear individual habit or entire selected day
} passport_page_t;

typedef enum {
    PASSPORT_KEY_UP = 0,
    PASSPORT_KEY_DOWN,
    PASSPORT_KEY_CONFIRM,
} passport_key_t;

typedef enum {
    PASSPORT_ACT_SHORT = 0, // Direction step or Confirm short
    PASSPORT_ACT_LONG,      // Confirm long (~0.5 s)
} passport_act_t;

// Persisted NVS payload (ping-pong dual-slot atomic commit with IEEE CRC-32).
typedef struct {
    uint32_t              magic;
    uint16_t              version;
    uint16_t              record_count;
    uint32_t              generation;
    passport_date_t       current_date;
    char                  habit_names[PASSPORT_HABIT_COUNT][PASSPORT_HABIT_NAME_BUF];
    passport_day_record_t records[PASSPORT_HISTORY_DAYS];
    uint32_t              crc32;
} passport_save_blob_t;

typedef struct {
    // Persisted domain state
    uint32_t              generation;
    passport_date_t       current_date;
    char                  habit_names[PASSPORT_HABIT_COUNT][PASSPORT_HABIT_NAME_BUF];
    passport_day_record_t records[PASSPORT_HISTORY_DAYS];
    uint16_t              record_count;

    // Transient UI navigation state (never triggers NVS writes)
    passport_page_t       page;
    uint8_t               today_cursor;     // 0..3 = habits, 4 = 7-day weekly strip
    uint8_t               selected_habit;   // 0..3 active habit for Confirm / Rename
    uint8_t               confirm_cursor;   // 0 = Done, 1 = Skip today, 2 = Back
    uint8_t               week_offset;      // 0 = ending today, 1 = 1 week back, ...
    uint8_t               parent_cursor;    // 0..3 on Parent main menu

    // Date editor transient state (shared by Boot long-press & Parent Set Date)
    passport_date_t       edit_date;
    uint8_t               date_cursor;      // 0=Year, 1=Month, 2=Day, 3=Save, 4=Cancel
    bool                  date_field_locked;// true while Up/Down edits Year/Month/Day
    bool                  date_from_boot;   // return to Boot/Today instead of Parent

    // Habit name editor transient state
    uint8_t               parent_habit_cursor; // 0..3 = habits, 4 = Back
    char                  edit_name[PASSPORT_HABIT_NAME_BUF];
    uint8_t               edit_name_len;
    uint8_t               name_cursor;      // 0..len-1 = char slot, len..len+3 = +Add/Del/Default/Save
    bool                  name_char_locked; // true while Up/Down cycles character at name_cursor

    // Clear-mistake transient state
    uint8_t               clear_day_offset; // 0 = Today, 1 = Yesterday, ... up to PASSPORT_HISTORY_DAYS-1
    uint8_t               clear_habit_cursor; // 0..3 = habit, 4 = Clear All, 5 = Back
} passport_app_t;

// --- Default habit names ---
const char *passport_default_habit_name(int index);

// --- Civil calendar utilities ---
bool            passport_is_leap_year(uint16_t year);
uint8_t         passport_days_in_month(uint16_t year, uint8_t month);
bool            passport_date_is_valid(passport_date_t d);
bool            passport_date_equals(passport_date_t a, passport_date_t b);
int32_t         passport_date_to_epoch_days(passport_date_t d);
passport_date_t passport_epoch_days_to_date(int32_t epoch_days);
passport_date_t passport_date_add_days(passport_date_t d, int32_t delta_days);
uint8_t         passport_day_of_week(passport_date_t d);      // 0 = Mon .. 6 = Sun
int             passport_day_of_year_365(passport_date_t d);  // 1 .. 365
const char     *passport_month_short_name(uint8_t month);     // "Jan".."Dec"
const char     *passport_weekday_short_name(uint8_t dow);     // "Mon".."Sun"
const char     *passport_weekday_full_name(uint8_t dow);      // "Monday".."Sunday"
void            passport_format_date(passport_date_t d, char *buf, size_t buf_size);

// --- Application lifecycle & queries ---
void              passport_app_init(passport_app_t *app, passport_date_t initial_date, bool date_uncertain);
void              passport_app_enter_boot_check(passport_app_t *app, bool date_uncertain);
passport_status_t passport_get_status(const passport_app_t *app, passport_date_t d, int habit_idx);
passport_status_t passport_get_today_status(const passport_app_t *app, int habit_idx);
bool              passport_is_day_all_done(const passport_app_t *app, passport_date_t d);
uint8_t           passport_count_day_done(const passport_app_t *app, passport_date_t d);
const char       *passport_today_quote_raw(const passport_app_t *app);
void              passport_today_quote_ascii(const passport_app_t *app, char *buf, size_t buf_size);

// --- Direct domain mutations (return true ONLY when persisted state actually changed) ---
bool passport_set_current_date(passport_app_t *app, passport_date_t new_date);
bool passport_set_habit_status(passport_app_t *app, passport_date_t d, int habit_idx, passport_status_t status);
bool passport_set_habit_name(passport_app_t *app, int habit_idx, const char *new_name);
bool passport_clear_day_mistake(passport_app_t *app, passport_date_t d, int habit_idx_or_all);

// --- 3-button interaction reducer ---
// Processes one button action; sets *out_persisted_changed = true iff NVS must be updated.
void passport_handle_input(passport_app_t *app, passport_key_t key, passport_act_t act,
                           bool *out_persisted_changed);

// --- Power-loss resilient CRC-32 dual-slot serialization ---
uint32_t passport_crc32(const void *data, size_t len);
void     passport_serialize(const passport_app_t *app, passport_save_blob_t *out_blob);
bool     passport_blob_is_valid(const passport_save_blob_t *blob);
int      passport_pick_newest_slot(const passport_save_blob_t *slot_a, bool has_a,
                                   const passport_save_blob_t *slot_b, bool has_b);
bool     passport_deserialize(passport_app_t *app, const passport_save_blob_t *blob, bool date_uncertain);
