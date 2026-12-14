// tests/test_passport_logic.c
// Host C11 unit tests for Daniel's Passport domain logic, 365 quotes,
// civil calendar, 90-day history (>= 60 days), 3-button UI state machine,
// state-change-only persistence, and dual-slot CRC-32 power-loss recovery.
#include "passport_logic.h"
#include "passport_quotes.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_quotes_and_ascii_normalizer(void)
{
    for (int doy = 1; doy <= 365; ++doy) {
        const char *q = passport_quote_for_day_of_year(doy);
        assert(q != NULL);
        assert(strlen(q) > 4);

        char ascii[128];
        passport_normalize_ascii(q, ascii, sizeof(ascii));
        assert(strlen(ascii) > 4);
        for (size_t i = 0; ascii[i] != '\0'; ++i) {
            unsigned char ch = (unsigned char)ascii[i];
            assert(ch >= 0x20u && ch <= 0x7Eu);
        }
    }

    assert(strcmp(quotes[0], "Well begun is half done.") == 0);
    assert(strcmp(quotes[364], "A little each day is enough.") == 0);

    // Day 18 uses U+2019 curly apostrophe in raw table and normalizes cleanly to ASCII '\''
    char norm[96];
    passport_normalize_ascii(quotes[17], norm, sizeof(norm));
    assert(strcmp(norm, "Today's effort is tomorrow's ease.") == 0);

    passport_normalize_ascii(PASSPORT_APP_NAME_RAW, norm, sizeof(norm));
    assert(strcmp(norm, "Daniel's Passport") == 0);
}

static void test_calendar_and_day_of_year(void)
{
    assert(!passport_is_leap_year(2026));
    assert(passport_is_leap_year(2024));
    assert(passport_is_leap_year(2028));
    assert(!passport_is_leap_year(2100));

    // 2026-12-13 is a Sunday (dow == 6 when Mon=0..Sun=6), day-of-year 347
    passport_date_t d = {2026, 12, 13};
    assert(passport_date_is_valid(d));
    assert(passport_day_of_week(d) == 6);
    assert(passport_day_of_year_365(d) == 347);

    char fmt[32];
    passport_format_date(d, fmt, sizeof(fmt));
    assert(strcmp(fmt, "Sun, 13 Dec 2026") == 0);

    assert(passport_day_of_year_365((passport_date_t){2026, 1, 1}) == 1);
    assert(passport_day_of_year_365((passport_date_t){2026, 12, 31}) == 365);
    // Leap year Dec 31 (ordinal 366) clamps safely to 365
    assert(passport_day_of_year_365((passport_date_t){2028, 12, 31}) == 365);

    // Full round-trip across 1,500 consecutive days including leap-year Feb 29
    passport_date_t cur = {2025, 1, 1};
    int32_t base_ep = passport_date_to_epoch_days(cur);
    for (int i = 0; i < 1500; ++i) {
        passport_date_t rt = passport_epoch_days_to_date(base_ep + i);
        assert(passport_date_is_valid(rt));
        assert(passport_date_to_epoch_days(rt) == base_ep + i);
    }
}

static void test_boot_and_habit_confirmation_flow(void)
{
    passport_app_t app;
    passport_app_init(&app, (passport_date_t){2026, 12, 12}, true);
    assert(app.page == PASSPORT_PAGE_BOOT_DATE);

    assert(strcmp(app.habit_names[0], "Homework checked") == 0);
    assert(strcmp(app.habit_names[1], "Reading 30 min") == 0);
    assert(strcmp(app.habit_names[2], "Piano practice") == 0);
    assert(strcmp(app.habit_names[3], "Chinese 10 chars") == 0);

    // Boot Date Check: confirm WITHOUT changing date -> zero NVS write!
    bool changed = true;
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
    assert(!changed);
    assert(app.page == PASSPORT_PAGE_TODAY);

    // Simulate cold boot next morning: Up (+1 day to 2026-12-13) + Confirm -> NVS write!
    passport_app_enter_boot_check(&app, true);
    assert(app.page == PASSPORT_PAGE_BOOT_DATE);
    passport_handle_input(&app, PASSPORT_KEY_UP, PASSPORT_ACT_SHORT, &changed);
    assert(!changed);
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
    assert(changed);
    assert(app.page == PASSPORT_PAGE_TODAY);
    assert(passport_date_equals(app.current_date, (passport_date_t){2026, 12, 13}));

    // Navigation on Today must never trigger NVS writes
    passport_handle_input(&app, PASSPORT_KEY_DOWN, PASSPORT_ACT_SHORT, &changed);
    assert(!changed && app.today_cursor == 1);
    passport_handle_input(&app, PASSPORT_KEY_UP, PASSPORT_ACT_SHORT, &changed);
    assert(!changed && app.today_cursor == 0);

    // Enter Confirm page on Habit 0, choose "Back" -> no NVS write
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
    assert(!changed && app.page == PASSPORT_PAGE_CONFIRM);
    passport_handle_input(&app, PASSPORT_KEY_DOWN, PASSPORT_ACT_SHORT, &changed);
    passport_handle_input(&app, PASSPORT_KEY_DOWN, PASSPORT_ACT_SHORT, &changed);
    assert(app.confirm_cursor == 2);
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
    assert(!changed && app.page == PASSPORT_PAGE_TODAY);

    // Mark Habit 0 "Done" -> saves immediately, returns to Today, advances cursor to Habit 1
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
    assert(changed);
    assert(passport_get_today_status(&app, 0) == PASSPORT_STATUS_DONE);
    assert(app.page == PASSPORT_PAGE_TODAY);
    assert(app.today_cursor == 1);

    // Re-confirming Habit 0 as "Done" when already "Done" -> NO duplicate NVS write!
    app.today_cursor = 0;
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
    assert(!changed);

    // Complete remaining Habits 1, 2, 3 -> 4th completion opens PASSPORT_PAGE_COMPLETION!
    for (uint8_t h = 1; h < PASSPORT_HABIT_COUNT; ++h) {
        app.today_cursor = h;
        passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
        passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
        assert(changed);
        if (h < PASSPORT_HABIT_COUNT - 1) {
            assert(app.page == PASSPORT_PAGE_TODAY);
        } else {
            assert(app.page == PASSPORT_PAGE_COMPLETION);
        }
    }
    assert(passport_is_day_all_done(&app, app.current_date));

    // Confirm returns from Completion page to Today
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
    assert(!changed && app.page == PASSPORT_PAGE_TODAY);

    // Navigate down to the 7-day weekly boxes strip (cursor == 4) and open Week page
    while (app.today_cursor < 4) {
        passport_handle_input(&app, PASSPORT_KEY_DOWN, PASSPORT_ACT_SHORT, &changed);
    }
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
    assert(!changed && app.page == PASSPORT_PAGE_WEEK);
    passport_handle_input(&app, PASSPORT_KEY_UP, PASSPORT_ACT_SHORT, &changed);
    assert(!changed && app.week_offset == 1);
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_LONG, &changed);
    assert(!changed && app.page == PASSPORT_PAGE_TODAY);
}

static void test_parent_handbook_and_ninety_day_retention(void)
{
    passport_app_t app;
    passport_app_init(&app, (passport_date_t){2026, 9, 1}, false);
    assert(app.page == PASSPORT_PAGE_TODAY);

    // Record 75 consecutive days (>= 60 required) and verify retention
    passport_date_t d = {2026, 9, 1};
    for (int day_i = 0; day_i < 75; ++day_i) {
        bool chg = passport_set_current_date(&app, d);
        if (day_i > 0) assert(chg);
        assert(passport_set_habit_status(&app, d, day_i % 4, PASSPORT_STATUS_DONE));
        if (day_i < 74) {
            d = passport_date_add_days(d, 1);
        }
    }
    assert(app.record_count == 75);

    // Record 25 more days (total 100 > 90 capacity): newest 90 days must all survive!
    for (int extra = 0; extra < 25; ++extra) {
        d = passport_date_add_days(d, 1);
        assert(passport_set_current_date(&app, d));
        assert(passport_set_habit_status(&app, d, 0, PASSPORT_STATUS_DONE));
    }
    assert(app.record_count == PASSPORT_HISTORY_DAYS);
    assert(PASSPORT_HISTORY_DAYS >= 60);
    for (int back = 0; back < 60; ++back) {
        passport_date_t check_d = passport_date_add_days(app.current_date, -back);
        uint8_t any_done = passport_count_day_done(&app, check_d);
        assert(any_done >= 1);
    }

    // Long-press Confirm on Today -> Parent page
    bool changed = false;
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_LONG, &changed);
    assert(!changed && app.page == PASSPORT_PAGE_PARENT);

    // Parent item 1: Edit Habit Names -> rename Habit 1
    passport_handle_input(&app, PASSPORT_KEY_DOWN, PASSPORT_ACT_SHORT, &changed);
    assert(app.parent_cursor == 1);
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
    assert(app.page == PASSPORT_PAGE_PARENT_HABITS);
    // Pick Habit 2 ("Reading 30 min")
    passport_handle_input(&app, PASSPORT_KEY_DOWN, PASSPORT_ACT_SHORT, &changed);
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
    assert(app.page == PASSPORT_PAGE_PARENT_HABIT_EDIT);
    // Lock first character 'R' and cycle +1 ('S'), unlock, move to Save, confirm
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
    assert(app.name_char_locked);
    passport_handle_input(&app, PASSPORT_KEY_UP, PASSPORT_ACT_SHORT, &changed);
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
    assert(!app.name_char_locked);
    while (app.name_cursor < app.edit_name_len + 3u) {
        passport_handle_input(&app, PASSPORT_KEY_DOWN, PASSPORT_ACT_SHORT, &changed);
    }
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
    assert(changed);
    assert(strcmp(app.habit_names[1], "Seading 30 min") == 0);
    assert(app.page == PASSPORT_PAGE_PARENT_HABITS);

    // Back to Parent menu, test Clear a Day's Mistake on Today
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_LONG, &changed);
    assert(app.page == PASSPORT_PAGE_PARENT);
    passport_handle_input(&app, PASSPORT_KEY_DOWN, PASSPORT_ACT_SHORT, &changed);
    assert(app.parent_cursor == 2);
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
    assert(app.page == PASSPORT_PAGE_PARENT_CLEAR_DAY);
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
    assert(app.page == PASSPORT_PAGE_PARENT_CLEAR_HABIT);
    // Habit 0 on Today is currently Done -> clear it back to Pending!
    assert(passport_get_today_status(&app, 0) == PASSPORT_STATUS_DONE);
    passport_handle_input(&app, PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT, &changed);
    assert(changed);
    assert(passport_get_today_status(&app, 0) == PASSPORT_STATUS_PENDING);

    // Dual-slot CRC-32 power-loss recovery test
    passport_save_blob_t slot_a;
    passport_save_blob_t slot_b;
    passport_serialize(&app, &slot_a);
    assert(passport_blob_is_valid(&slot_a));

    assert(passport_set_habit_status(&app, app.current_date, 2, PASSPORT_STATUS_SKIP));
    passport_serialize(&app, &slot_b);
    assert(passport_blob_is_valid(&slot_b));
    assert(passport_pick_newest_slot(&slot_a, true, &slot_b, true) == 1);

    // Simulate torn Flash write corrupting slot_b -> seamlessly falls back to slot_a!
    slot_b.records[0].status[0] ^= 0xFFu;
    assert(!passport_blob_is_valid(&slot_b));
    assert(passport_pick_newest_slot(&slot_a, true, &slot_b, true) == 0);

    passport_app_t restored;
    assert(passport_deserialize(&restored, &slot_a, false));
    assert(restored.page == PASSPORT_PAGE_TODAY);
    assert(passport_date_equals(restored.current_date, app.current_date));
    assert(strcmp(restored.habit_names[1], "Seading 30 min") == 0);

    // Verify v1 -> v2 automatic default habit-name migration preserves completion records
    passport_save_blob_t v1_blob = slot_a;
    v1_blob.version = 1u;
    snprintf(v1_blob.habit_names[1], sizeof(v1_blob.habit_names[1]), "Reading 15 min");
    snprintf(v1_blob.habit_names[3], sizeof(v1_blob.habit_names[3]), "Chinese vocab");
    v1_blob.crc32 = passport_crc32(&v1_blob, offsetof(passport_save_blob_t, crc32));
    assert(passport_deserialize(&restored, &v1_blob, false));
    assert(strcmp(restored.habit_names[1], "Reading 30 min") == 0);
    assert(strcmp(restored.habit_names[3], "Chinese 10 chars") == 0);
}

int main(void)
{
    test_quotes_and_ascii_normalizer();
    test_calendar_and_day_of_year();
    test_boot_and_habit_confirmation_flow();
    test_parent_handbook_and_ninety_day_retention();
    printf("test_passport_logic: PASS\n");
    return 0;
}
