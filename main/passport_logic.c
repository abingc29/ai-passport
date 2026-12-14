// main/passport_logic.c
// Pure C11 implementation of Daniel's Passport domain model, calendar math,
// 90-day record storage, 3-button reducer, and IEEE CRC-32 save serializer.
#include "passport_logic.h"
#include "passport_quotes.h"

#include <stdio.h>
#include <string.h>

static const char *const k_default_habits[PASSPORT_HABIT_COUNT] = {
    "Homework checked",
    "Reading 30 min",
    "Piano practice",
    "Chinese 10 chars",
};

static const char *const k_month_short[12] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun",
    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
};

static const char *const k_weekday_short[7] = {
    "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun",
};

static const char *const k_weekday_full[7] = {
    "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday",
};

// Allowed character wheel for 3-button pure-English habit name editing.
static const char k_name_charset[] =
    " abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-/.+'";

const char *passport_default_habit_name(int index)
{
    if (index < 0 || index >= PASSPORT_HABIT_COUNT) {
        return "";
    }
    return k_default_habits[index];
}

bool passport_is_leap_year(uint16_t year)
{
    return ((year % 4u == 0u) && (year % 100u != 0u)) || (year % 400u == 0u);
}

uint8_t passport_days_in_month(uint16_t year, uint8_t month)
{
    static const uint8_t k_days[12] = {
        31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
    };
    if (month < 1u || month > 12u) {
        return 30u;
    }
    if (month == 2u && passport_is_leap_year(year)) {
        return 29u;
    }
    return k_days[month - 1u];
}

bool passport_date_is_valid(passport_date_t d)
{
    if (d.year < PASSPORT_YEAR_MIN || d.year > PASSPORT_YEAR_MAX) {
        return false;
    }
    if (d.month < 1u || d.month > 12u) {
        return false;
    }
    uint8_t max_d = passport_days_in_month(d.year, d.month);
    return (d.day >= 1u && d.day <= max_d);
}

bool passport_date_equals(passport_date_t a, passport_date_t b)
{
    return a.year == b.year && a.month == b.month && a.day == b.day;
}

// Howard Hinnant's civil-to-days algorithm (days relative to 1970-01-01).
int32_t passport_date_to_epoch_days(passport_date_t d)
{
    int32_t y = (int32_t)d.year;
    int32_t m = (int32_t)d.month;
    int32_t day = (int32_t)d.day;
    y -= (m <= 2) ? 1 : 0;
    const int32_t era = (y >= 0 ? y : y - 399) / 400;
    const uint32_t yoe = (uint32_t)(y - era * 400);
    const uint32_t doy = (153u * (uint32_t)(m + (m > 2 ? -3 : 9)) + 2u) / 5u + (uint32_t)day - 1u;
    const uint32_t doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return era * 146097 + (int32_t)doe - 719468;
}

passport_date_t passport_epoch_days_to_date(int32_t epoch_days)
{
    int32_t z = epoch_days + 719468;
    const int32_t era = (z >= 0 ? z : z - 146096) / 146097;
    const uint32_t doe = (uint32_t)(z - era * 146097);
    const uint32_t yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    int32_t y = (int32_t)yoe + era * 400;
    const uint32_t doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    const uint32_t mp = (5u * doy + 2u) / 153u;
    const uint32_t d = doy - (153u * mp + 2u) / 5u + 1u;
    const uint32_t m = mp + (mp < 10u ? 3u : (uint32_t)-9);
    y += (m <= 2u) ? 1 : 0;

    passport_date_t out;
    out.year = (uint16_t)y;
    out.month = (uint8_t)m;
    out.day = (uint8_t)d;
    return out;
}

passport_date_t passport_date_add_days(passport_date_t d, int32_t delta_days)
{
    int32_t min_ep = passport_date_to_epoch_days((passport_date_t){PASSPORT_YEAR_MIN, 1, 1});
    int32_t max_ep = passport_date_to_epoch_days((passport_date_t){PASSPORT_YEAR_MAX, 12, 31});
    int32_t target = passport_date_to_epoch_days(d) + delta_days;
    if (target < min_ep) {
        target = min_ep;
    } else if (target > max_ep) {
        target = max_ep;
    }
    return passport_epoch_days_to_date(target);
}

uint8_t passport_day_of_week(passport_date_t d)
{
    // 1970-01-01 (epoch_day 0) was Thursday -> index 3 when Mon=0..Sun=6.
    int32_t ep = passport_date_to_epoch_days(d);
    int32_t rem = (ep + 3) % 7;
    if (rem < 0) {
        rem += 7;
    }
    return (uint8_t)rem;
}

int passport_day_of_year_365(passport_date_t d)
{
    if (!passport_date_is_valid(d)) {
        return 1;
    }
    int doy = 0;
    for (uint8_t m = 1; m < d.month; ++m) {
        doy += (int)passport_days_in_month(d.year, m);
    }
    doy += (int)d.day;
    if (doy < 1) {
        doy = 1;
    } else if (doy > 365) {
        doy = 365;
    }
    return doy;
}

const char *passport_month_short_name(uint8_t month)
{
    if (month < 1u || month > 12u) {
        return "---";
    }
    return k_month_short[month - 1u];
}

const char *passport_weekday_short_name(uint8_t dow)
{
    return k_weekday_short[dow % 7u];
}

const char *passport_weekday_full_name(uint8_t dow)
{
    return k_weekday_full[dow % 7u];
}

void passport_format_date(passport_date_t d, char *buf, size_t buf_size)
{
    if (!buf || buf_size == 0) {
        return;
    }
    uint8_t dow = passport_day_of_week(d);
    snprintf(buf, buf_size, "%s, %u %s %u",
             passport_weekday_short_name(dow),
             (unsigned)d.day,
             passport_month_short_name(d.month),
             (unsigned)d.year);
}

static int find_record_index(const passport_app_t *app, int32_t epoch_day)
{
    for (uint16_t i = 0; i < app->record_count; ++i) {
        if (app->records[i].epoch_day == epoch_day) {
            return (int)i;
        }
    }
    return -1;
}

static bool record_is_all_pending(const passport_day_record_t *rec)
{
    for (int i = 0; i < PASSPORT_HABIT_COUNT; ++i) {
        if (rec->status[i] != (uint8_t)PASSPORT_STATUS_PENDING) {
            return false;
        }
    }
    return true;
}

static void remove_record_at(passport_app_t *app, int idx)
{
    if (idx < 0 || idx >= (int)app->record_count) {
        return;
    }
    for (int i = idx; i + 1 < (int)app->record_count; ++i) {
        app->records[i] = app->records[i + 1];
    }
    app->record_count--;
    memset(&app->records[app->record_count], 0, sizeof(app->records[0]));
}

static passport_day_record_t *get_or_create_record(passport_app_t *app, int32_t epoch_day)
{
    int idx = find_record_index(app, epoch_day);
    if (idx >= 0) {
        return &app->records[idx];
    }

    if (app->record_count >= PASSPORT_HISTORY_DAYS) {
        // Evict the oldest calendar day so the newest >= 60..90 days remain intact.
        int oldest_idx = 0;
        for (uint16_t i = 1; i < app->record_count; ++i) {
            if (app->records[i].epoch_day < app->records[oldest_idx].epoch_day) {
                oldest_idx = (int)i;
            }
        }
        remove_record_at(app, oldest_idx);
    }

    passport_day_record_t *rec = &app->records[app->record_count++];
    rec->epoch_day = epoch_day;
    for (int i = 0; i < PASSPORT_HABIT_COUNT; ++i) {
        rec->status[i] = (uint8_t)PASSPORT_STATUS_PENDING;
    }
    return rec;
}

static void sanitize_habit_name(const char *src, char *dst, size_t dst_size)
{
    char ascii[PASSPORT_HABIT_NAME_BUF];
    passport_normalize_ascii(src ? src : "", ascii, sizeof(ascii));

    // Trim leading spaces
    size_t start = 0;
    while (ascii[start] == ' ') {
        start++;
    }

    size_t out = 0;
    for (size_t i = start; ascii[i] != '\0' && out < PASSPORT_HABIT_NAME_MAX && out + 1 < dst_size; ++i) {
        char c = ascii[i];
        if (c >= 0x20 && c <= 0x7E) {
            dst[out++] = c;
        }
    }
    // Trim trailing spaces
    while (out > 0 && dst[out - 1] == ' ') {
        out--;
    }
    dst[out] = '\0';
}

void passport_app_init(passport_app_t *app, passport_date_t initial_date, bool date_uncertain)
{
    if (!app) {
        return;
    }
    memset(app, 0, sizeof(*app));
    if (!passport_date_is_valid(initial_date)) {
        initial_date = (passport_date_t){2026, 12, 13};
    }
    app->current_date = initial_date;
    app->edit_date = initial_date;
    for (int i = 0; i < PASSPORT_HABIT_COUNT; ++i) {
        snprintf(app->habit_names[i], sizeof(app->habit_names[i]), "%s", k_default_habits[i]);
    }
    passport_app_enter_boot_check(app, date_uncertain);
}

void passport_app_enter_boot_check(passport_app_t *app, bool date_uncertain)
{
    if (!app) {
        return;
    }
    app->edit_date = app->current_date;
    app->today_cursor = 0;
    app->page = date_uncertain ? PASSPORT_PAGE_BOOT_DATE : PASSPORT_PAGE_TODAY;
}

passport_status_t passport_get_status(const passport_app_t *app, passport_date_t d, int habit_idx)
{
    if (!app || habit_idx < 0 || habit_idx >= PASSPORT_HABIT_COUNT) {
        return PASSPORT_STATUS_PENDING;
    }
    int idx = find_record_index(app, passport_date_to_epoch_days(d));
    if (idx < 0) {
        return PASSPORT_STATUS_PENDING;
    }
    uint8_t raw = app->records[idx].status[habit_idx];
    if (raw > (uint8_t)PASSPORT_STATUS_SKIP) {
        return PASSPORT_STATUS_PENDING;
    }
    return (passport_status_t)raw;
}

passport_status_t passport_get_today_status(const passport_app_t *app, int habit_idx)
{
    if (!app) {
        return PASSPORT_STATUS_PENDING;
    }
    return passport_get_status(app, app->current_date, habit_idx);
}

bool passport_is_day_all_done(const passport_app_t *app, passport_date_t d)
{
    if (!app) {
        return false;
    }
    for (int i = 0; i < PASSPORT_HABIT_COUNT; ++i) {
        if (passport_get_status(app, d, i) != PASSPORT_STATUS_DONE) {
            return false;
        }
    }
    return true;
}

uint8_t passport_count_day_done(const passport_app_t *app, passport_date_t d)
{
    if (!app) {
        return 0;
    }
    uint8_t count = 0;
    for (int i = 0; i < PASSPORT_HABIT_COUNT; ++i) {
        if (passport_get_status(app, d, i) == PASSPORT_STATUS_DONE) {
            count++;
        }
    }
    return count;
}

const char *passport_today_quote_raw(const passport_app_t *app)
{
    if (!app) {
        return passport_quote_for_day_of_year(1);
    }
    return passport_quote_for_day_of_year(passport_day_of_year_365(app->current_date));
}

void passport_today_quote_ascii(const passport_app_t *app, char *buf, size_t buf_size)
{
    passport_normalize_ascii(passport_today_quote_raw(app), buf, buf_size);
}

bool passport_set_current_date(passport_app_t *app, passport_date_t new_date)
{
    if (!app || !passport_date_is_valid(new_date)) {
        return false;
    }
    if (passport_date_equals(app->current_date, new_date)) {
        return false;
    }
    app->current_date = new_date;
    app->generation++;
    return true;
}

bool passport_set_habit_status(passport_app_t *app, passport_date_t d, int habit_idx, passport_status_t status)
{
    if (!app || !passport_date_is_valid(d) ||
        habit_idx < 0 || habit_idx >= PASSPORT_HABIT_COUNT ||
        status > PASSPORT_STATUS_SKIP) {
        return false;
    }

    passport_status_t prev = passport_get_status(app, d, habit_idx);
    if (prev == status) {
        return false;
    }

    int32_t ep = passport_date_to_epoch_days(d);
    if (status == PASSPORT_STATUS_PENDING) {
        int idx = find_record_index(app, ep);
        if (idx >= 0) {
            app->records[idx].status[habit_idx] = (uint8_t)PASSPORT_STATUS_PENDING;
            if (record_is_all_pending(&app->records[idx])) {
                remove_record_at(app, idx);
            }
        }
    } else {
        passport_day_record_t *rec = get_or_create_record(app, ep);
        rec->status[habit_idx] = (uint8_t)status;
    }

    app->generation++;
    return true;
}

bool passport_set_habit_name(passport_app_t *app, int habit_idx, const char *new_name)
{
    if (!app || habit_idx < 0 || habit_idx >= PASSPORT_HABIT_COUNT || !new_name) {
        return false;
    }
    char cleaned[PASSPORT_HABIT_NAME_BUF];
    sanitize_habit_name(new_name, cleaned, sizeof(cleaned));
    if (cleaned[0] == '\0') {
        return false;
    }
    if (strcmp(app->habit_names[habit_idx], cleaned) == 0) {
        return false;
    }
    snprintf(app->habit_names[habit_idx], sizeof(app->habit_names[habit_idx]), "%s", cleaned);
    app->generation++;
    return true;
}

bool passport_clear_day_mistake(passport_app_t *app, passport_date_t d, int habit_idx_or_all)
{
    if (!app || !passport_date_is_valid(d)) {
        return false;
    }
    if (habit_idx_or_all >= 0 && habit_idx_or_all < PASSPORT_HABIT_COUNT) {
        return passport_set_habit_status(app, d, habit_idx_or_all, PASSPORT_STATUS_PENDING);
    }

    // Clear all 4 habits on date d
    int32_t ep = passport_date_to_epoch_days(d);
    int idx = find_record_index(app, ep);
    if (idx < 0) {
        return false;
    }
    remove_record_at(app, idx);
    app->generation++;
    return true;
}

// --- Helper functions for UI sub-editors ---
static void begin_date_editor(passport_app_t *app, passport_date_t base, bool from_boot)
{
    app->edit_date = base;
    app->date_cursor = 2; // Start focused on Day for quick confirmation
    app->date_field_locked = false;
    app->date_from_boot = from_boot;
    app->page = PASSPORT_PAGE_PARENT_DATE;
}

static void adjust_edit_date_field(passport_date_t *d, uint8_t field, int delta)
{
    if (field == 0) {
        int y = (int)d->year + delta;
        if (y < PASSPORT_YEAR_MIN) y = PASSPORT_YEAR_MAX;
        if (y > PASSPORT_YEAR_MAX) y = PASSPORT_YEAR_MIN;
        d->year = (uint16_t)y;
    } else if (field == 1) {
        int m = (int)d->month + delta;
        if (m < 1) m = 12;
        if (m > 12) m = 1;
        d->month = (uint8_t)m;
    } else if (field == 2) {
        uint8_t max_d = passport_days_in_month(d->year, d->month);
        int day = (int)d->day + delta;
        if (day < 1) day = (int)max_d;
        if (day > (int)max_d) day = 1;
        d->day = (uint8_t)day;
    }

    uint8_t max_d = passport_days_in_month(d->year, d->month);
    if (d->day > max_d) {
        d->day = max_d;
    }
}

static void begin_habit_name_editor(passport_app_t *app, uint8_t habit_idx)
{
    app->selected_habit = habit_idx;
    snprintf(app->edit_name, sizeof(app->edit_name), "%s", app->habit_names[habit_idx]);
    app->edit_name_len = (uint8_t)strlen(app->edit_name);
    if (app->edit_name_len == 0) {
        app->edit_name[0] = 'A';
        app->edit_name[1] = '\0';
        app->edit_name_len = 1;
    }
    app->name_cursor = 0;
    app->name_char_locked = false;
    app->page = PASSPORT_PAGE_PARENT_HABIT_EDIT;
}

static char cycle_charset(char current, int delta)
{
    const int n = (int)(sizeof(k_name_charset) - 1);
    int pos = 0;
    for (int i = 0; i < n; ++i) {
        if (k_name_charset[i] == current) {
            pos = i;
            break;
        }
    }
    pos = (pos + delta) % n;
    if (pos < 0) {
        pos += n;
    }
    return k_name_charset[pos];
}

static uint8_t clamp_step(uint8_t cur, uint8_t count, int delta)
{
    int next = (int)cur + delta;
    if (next < 0) {
        next = 0;
    } else if (next >= (int)count) {
        next = (int)count - 1;
    }
    return (uint8_t)next;
}

static void advance_today_cursor_to_next_pending(passport_app_t *app)
{
    for (int offset = 1; offset <= PASSPORT_HABIT_COUNT; ++offset) {
        uint8_t cand = (uint8_t)((app->selected_habit + offset) % PASSPORT_HABIT_COUNT);
        if (passport_get_today_status(app, cand) == PASSPORT_STATUS_PENDING) {
            app->today_cursor = cand;
            return;
        }
    }
    app->today_cursor = app->selected_habit;
}

void passport_handle_input(passport_app_t *app, passport_key_t key, passport_act_t act,
                           bool *out_persisted_changed)
{
    bool changed = false;
    if (out_persisted_changed) {
        *out_persisted_changed = false;
    }
    if (!app) {
        return;
    }

    // Directional keys only perform step actions.
    if ((key == PASSPORT_KEY_UP || key == PASSPORT_KEY_DOWN) && act == PASSPORT_ACT_LONG) {
        return;
    }
    const int dir = (key == PASSPORT_KEY_UP) ? -1 : 1;

    switch (app->page) {
        case PASSPORT_PAGE_BOOT_DATE: {
            if (key == PASSPORT_KEY_UP) {
                // Up increments the date (+1 day), Down decrements (-1 day)
                app->edit_date = passport_date_add_days(app->edit_date, 1);
            } else if (key == PASSPORT_KEY_DOWN) {
                app->edit_date = passport_date_add_days(app->edit_date, -1);
            } else if (key == PASSPORT_KEY_CONFIRM && act == PASSPORT_ACT_SHORT) {
                changed = passport_set_current_date(app, app->edit_date);
                app->today_cursor = 0;
                app->page = PASSPORT_PAGE_TODAY;
            } else if (key == PASSPORT_KEY_CONFIRM && act == PASSPORT_ACT_LONG) {
                begin_date_editor(app, app->edit_date, true);
            }
            break;
        }

        case PASSPORT_PAGE_TODAY: {
            if (key == PASSPORT_KEY_UP || key == PASSPORT_KEY_DOWN) {
                // 0..3 = four habits, 4 = 7-day weekly boxes strip
                app->today_cursor = clamp_step(app->today_cursor, PASSPORT_HABIT_COUNT + 1, dir);
            } else if (key == PASSPORT_KEY_CONFIRM && act == PASSPORT_ACT_SHORT) {
                if (app->today_cursor < PASSPORT_HABIT_COUNT) {
                    app->selected_habit = app->today_cursor;
                    app->confirm_cursor = 0; // Default to "Done"
                    app->page = PASSPORT_PAGE_CONFIRM;
                } else {
                    app->week_offset = 0;
                    app->page = PASSPORT_PAGE_WEEK;
                }
            } else if (key == PASSPORT_KEY_CONFIRM && act == PASSPORT_ACT_LONG) {
                app->parent_cursor = 0;
                app->page = PASSPORT_PAGE_PARENT;
            }
            break;
        }

        case PASSPORT_PAGE_CONFIRM: {
            if (key == PASSPORT_KEY_UP || key == PASSPORT_KEY_DOWN) {
                app->confirm_cursor = clamp_step(app->confirm_cursor, 3, dir);
            } else if (key == PASSPORT_KEY_CONFIRM && act == PASSPORT_ACT_LONG) {
                app->page = PASSPORT_PAGE_TODAY;
            } else if (key == PASSPORT_KEY_CONFIRM && act == PASSPORT_ACT_SHORT) {
                if (app->confirm_cursor == 0) {
                    changed = passport_set_habit_status(app, app->current_date,
                                                        app->selected_habit, PASSPORT_STATUS_DONE);
                    if (passport_is_day_all_done(app, app->current_date)) {
                        app->page = PASSPORT_PAGE_COMPLETION;
                    } else {
                        advance_today_cursor_to_next_pending(app);
                        app->page = PASSPORT_PAGE_TODAY;
                    }
                } else if (app->confirm_cursor == 1) {
                    changed = passport_set_habit_status(app, app->current_date,
                                                        app->selected_habit, PASSPORT_STATUS_SKIP);
                    advance_today_cursor_to_next_pending(app);
                    app->page = PASSPORT_PAGE_TODAY;
                } else {
                    app->page = PASSPORT_PAGE_TODAY;
                }
            }
            break;
        }

        case PASSPORT_PAGE_COMPLETION: {
            if (key == PASSPORT_KEY_CONFIRM) {
                app->page = PASSPORT_PAGE_TODAY;
            }
            break;
        }

        case PASSPORT_PAGE_WEEK: {
            if (key == PASSPORT_KEY_UP) {
                // Up looks back one earlier week (up to 12 weeks = 84+ days)
                if (app->week_offset < 12u) {
                    app->week_offset++;
                }
            } else if (key == PASSPORT_KEY_DOWN) {
                if (app->week_offset > 0u) {
                    app->week_offset--;
                }
            } else if (key == PASSPORT_KEY_CONFIRM) {
                app->page = PASSPORT_PAGE_TODAY;
            }
            break;
        }

        case PASSPORT_PAGE_PARENT: {
            if (key == PASSPORT_KEY_UP || key == PASSPORT_KEY_DOWN) {
                app->parent_cursor = clamp_step(app->parent_cursor, 4, dir);
            } else if (key == PASSPORT_KEY_CONFIRM && act == PASSPORT_ACT_LONG) {
                app->page = PASSPORT_PAGE_TODAY;
            } else if (key == PASSPORT_KEY_CONFIRM && act == PASSPORT_ACT_SHORT) {
                if (app->parent_cursor == 0) {
                    begin_date_editor(app, app->current_date, false);
                } else if (app->parent_cursor == 1) {
                    app->parent_habit_cursor = 0;
                    app->page = PASSPORT_PAGE_PARENT_HABITS;
                } else if (app->parent_cursor == 2) {
                    app->clear_day_offset = 0;
                    app->page = PASSPORT_PAGE_PARENT_CLEAR_DAY;
                } else {
                    app->page = PASSPORT_PAGE_TODAY;
                }
            }
            break;
        }

        case PASSPORT_PAGE_PARENT_DATE: {
            if (app->date_field_locked) {
                if (key == PASSPORT_KEY_UP) {
                    adjust_edit_date_field(&app->edit_date, app->date_cursor, 1);
                } else if (key == PASSPORT_KEY_DOWN) {
                    adjust_edit_date_field(&app->edit_date, app->date_cursor, -1);
                } else if (key == PASSPORT_KEY_CONFIRM) {
                    app->date_field_locked = false;
                }
            } else {
                if (key == PASSPORT_KEY_UP || key == PASSPORT_KEY_DOWN) {
                    app->date_cursor = clamp_step(app->date_cursor, 5, dir);
                } else if (key == PASSPORT_KEY_CONFIRM && act == PASSPORT_ACT_LONG) {
                    app->page = app->date_from_boot ? PASSPORT_PAGE_BOOT_DATE : PASSPORT_PAGE_PARENT;
                } else if (key == PASSPORT_KEY_CONFIRM && act == PASSPORT_ACT_SHORT) {
                    if (app->date_cursor <= 2u) {
                        app->date_field_locked = true;
                    } else if (app->date_cursor == 3u) { // Save Date
                        changed = passport_set_current_date(app, app->edit_date);
                        if (app->date_from_boot) {
                            app->today_cursor = 0;
                            app->page = PASSPORT_PAGE_TODAY;
                        } else {
                            app->page = PASSPORT_PAGE_PARENT;
                        }
                    } else { // Cancel
                        app->page = app->date_from_boot ? PASSPORT_PAGE_BOOT_DATE : PASSPORT_PAGE_PARENT;
                    }
                }
            }
            break;
        }

        case PASSPORT_PAGE_PARENT_HABITS: {
            if (key == PASSPORT_KEY_UP || key == PASSPORT_KEY_DOWN) {
                app->parent_habit_cursor = clamp_step(app->parent_habit_cursor, PASSPORT_HABIT_COUNT + 1, dir);
            } else if (key == PASSPORT_KEY_CONFIRM && act == PASSPORT_ACT_LONG) {
                app->page = PASSPORT_PAGE_PARENT;
            } else if (key == PASSPORT_KEY_CONFIRM && act == PASSPORT_ACT_SHORT) {
                if (app->parent_habit_cursor < PASSPORT_HABIT_COUNT) {
                    begin_habit_name_editor(app, app->parent_habit_cursor);
                } else {
                    app->page = PASSPORT_PAGE_PARENT;
                }
            }
            break;
        }

        case PASSPORT_PAGE_PARENT_HABIT_EDIT: {
            // Slots: 0 .. edit_name_len-1 (characters), then 4 tool buttons:
            // edit_name_len + 0: "+Char"
            // edit_name_len + 1: "Del"
            // edit_name_len + 2: "Default"
            // edit_name_len + 3: "Save"
            const uint8_t total_items = (uint8_t)(app->edit_name_len + 4u);
            if (app->name_char_locked) {
                if (key == PASSPORT_KEY_UP) {
                    app->edit_name[app->name_cursor] = cycle_charset(app->edit_name[app->name_cursor], 1);
                } else if (key == PASSPORT_KEY_DOWN) {
                    app->edit_name[app->name_cursor] = cycle_charset(app->edit_name[app->name_cursor], -1);
                } else if (key == PASSPORT_KEY_CONFIRM) {
                    app->name_char_locked = false;
                }
            } else {
                if (key == PASSPORT_KEY_UP || key == PASSPORT_KEY_DOWN) {
                    app->name_cursor = clamp_step(app->name_cursor, total_items, dir);
                } else if (key == PASSPORT_KEY_CONFIRM && act == PASSPORT_ACT_LONG) {
                    app->page = PASSPORT_PAGE_PARENT_HABITS;
                } else if (key == PASSPORT_KEY_CONFIRM && act == PASSPORT_ACT_SHORT) {
                    if (app->name_cursor < app->edit_name_len) {
                        app->name_char_locked = true;
                    } else {
                        uint8_t action = (uint8_t)(app->name_cursor - app->edit_name_len);
                        if (action == 0u) { // +Char
                            if (app->edit_name_len < PASSPORT_HABIT_NAME_MAX) {
                                app->edit_name[app->edit_name_len] = 'a';
                                app->edit_name_len++;
                                app->edit_name[app->edit_name_len] = '\0';
                                app->name_cursor = (uint8_t)(app->edit_name_len - 1u);
                                app->name_char_locked = true;
                            }
                        } else if (action == 1u) { // Del
                            if (app->edit_name_len > 1u) {
                                app->edit_name_len--;
                                app->edit_name[app->edit_name_len] = '\0';
                                app->name_cursor = (uint8_t)(app->edit_name_len + 1u);
                            }
                        } else if (action == 2u) { // Default
                            snprintf(app->edit_name, sizeof(app->edit_name), "%s",
                                     passport_default_habit_name(app->selected_habit));
                            app->edit_name_len = (uint8_t)strlen(app->edit_name);
                            app->name_cursor = (uint8_t)(app->edit_name_len + 3u); // focus Save
                        } else { // Save
                            changed = passport_set_habit_name(app, app->selected_habit, app->edit_name);
                            app->page = PASSPORT_PAGE_PARENT_HABITS;
                        }
                    }
                }
            }
            break;
        }

        case PASSPORT_PAGE_PARENT_CLEAR_DAY: {
            if (key == PASSPORT_KEY_UP) {
                if (app->clear_day_offset + 1u < PASSPORT_HISTORY_DAYS) {
                    app->clear_day_offset++;
                }
            } else if (key == PASSPORT_KEY_DOWN) {
                if (app->clear_day_offset > 0u) {
                    app->clear_day_offset--;
                }
            } else if (key == PASSPORT_KEY_CONFIRM && act == PASSPORT_ACT_LONG) {
                app->page = PASSPORT_PAGE_PARENT;
            } else if (key == PASSPORT_KEY_CONFIRM && act == PASSPORT_ACT_SHORT) {
                app->clear_habit_cursor = 0;
                app->page = PASSPORT_PAGE_PARENT_CLEAR_HABIT;
            }
            break;
        }

        case PASSPORT_PAGE_PARENT_CLEAR_HABIT: {
            if (key == PASSPORT_KEY_UP || key == PASSPORT_KEY_DOWN) {
                // 0..3 = habits, 4 = Clear All 4, 5 = Back
                app->clear_habit_cursor = clamp_step(app->clear_habit_cursor, PASSPORT_HABIT_COUNT + 2, dir);
            } else if (key == PASSPORT_KEY_CONFIRM && act == PASSPORT_ACT_LONG) {
                app->page = PASSPORT_PAGE_PARENT_CLEAR_DAY;
            } else if (key == PASSPORT_KEY_CONFIRM && act == PASSPORT_ACT_SHORT) {
                passport_date_t target = passport_date_add_days(app->current_date,
                                                                -(int32_t)app->clear_day_offset);
                if (app->clear_habit_cursor < PASSPORT_HABIT_COUNT) {
                    changed = passport_clear_day_mistake(app, target, (int)app->clear_habit_cursor);
                } else if (app->clear_habit_cursor == PASSPORT_HABIT_COUNT) {
                    changed = passport_clear_day_mistake(app, target, -1);
                    app->page = PASSPORT_PAGE_PARENT_CLEAR_DAY;
                } else {
                    app->page = PASSPORT_PAGE_PARENT_CLEAR_DAY;
                }
            }
            break;
        }
    }

    if (out_persisted_changed) {
        *out_persisted_changed = changed;
    }
}

uint32_t passport_crc32(const void *data, size_t len)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint32_t)bytes[i];
        for (int bit = 0; bit < 8; ++bit) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

void passport_serialize(const passport_app_t *app, passport_save_blob_t *out_blob)
{
    if (!app || !out_blob) {
        return;
    }
    memset(out_blob, 0, sizeof(*out_blob));
    out_blob->magic = PASSPORT_SAVE_MAGIC;
    out_blob->version = PASSPORT_SAVE_VERSION;
    out_blob->record_count = app->record_count <= PASSPORT_HISTORY_DAYS
        ? app->record_count
        : PASSPORT_HISTORY_DAYS;
    out_blob->generation = app->generation;
    out_blob->current_date = app->current_date;
    memcpy(out_blob->habit_names, app->habit_names, sizeof(out_blob->habit_names));
    memcpy(out_blob->records, app->records,
           out_blob->record_count * sizeof(out_blob->records[0]));
    out_blob->crc32 = passport_crc32(out_blob, offsetof(passport_save_blob_t, crc32));
}

bool passport_blob_is_valid(const passport_save_blob_t *blob)
{
    if (!blob) {
        return false;
    }
    if (blob->magic != PASSPORT_SAVE_MAGIC ||
        (blob->version != 1u && blob->version != PASSPORT_SAVE_VERSION)) {
        return false;
    }
    if (blob->record_count > PASSPORT_HISTORY_DAYS) {
        return false;
    }
    if (!passport_date_is_valid(blob->current_date)) {
        return false;
    }
    uint32_t expected_crc = passport_crc32(blob, offsetof(passport_save_blob_t, crc32));
    return (blob->crc32 == expected_crc);
}

int passport_pick_newest_slot(const passport_save_blob_t *slot_a, bool has_a,
                              const passport_save_blob_t *slot_b, bool has_b)
{
    const bool valid_a = has_a && passport_blob_is_valid(slot_a);
    const bool valid_b = has_b && passport_blob_is_valid(slot_b);
    if (valid_a && valid_b) {
        // Signed difference handles uint32 wraparound cleanly.
        int32_t diff = (int32_t)(slot_a->generation - slot_b->generation);
        return (diff >= 0) ? 0 : 1;
    }
    if (valid_a) {
        return 0;
    }
    if (valid_b) {
        return 1;
    }
    return -1;
}

bool passport_deserialize(passport_app_t *app, const passport_save_blob_t *blob, bool date_uncertain)
{
    if (!app || !passport_blob_is_valid(blob)) {
        return false;
    }

    memset(app, 0, sizeof(*app));
    app->generation = blob->generation;
    app->current_date = blob->current_date;
    app->edit_date = blob->current_date;
    app->record_count = blob->record_count;

    for (int i = 0; i < PASSPORT_HABIT_COUNT; ++i) {
        sanitize_habit_name(blob->habit_names[i], app->habit_names[i], sizeof(app->habit_names[i]));
        if (app->habit_names[i][0] == '\0') {
            snprintf(app->habit_names[i], sizeof(app->habit_names[i]), "%s", k_default_habits[i]);
        }
    }
    if (blob->version == 1u) {
        if (strcmp(app->habit_names[1], "Reading 15 min") == 0) {
            snprintf(app->habit_names[1], sizeof(app->habit_names[1]), "%s", k_default_habits[1]);
        }
        if (strcmp(app->habit_names[3], "Chinese vocab") == 0) {
            snprintf(app->habit_names[3], sizeof(app->habit_names[3]), "%s", k_default_habits[3]);
        }
    }

    for (uint16_t i = 0; i < blob->record_count; ++i) {
        app->records[i] = blob->records[i];
        for (int h = 0; h < PASSPORT_HABIT_COUNT; ++h) {
            if (app->records[i].status[h] > (uint8_t)PASSPORT_STATUS_SKIP) {
                app->records[i].status[h] = (uint8_t)PASSPORT_STATUS_PENDING;
            }
        }
    }

    passport_app_enter_boot_check(app, date_uncertain);
    return true;
}
