// main/passport_ui.c
// Harrow International School Hong Kong styled LVGL 9 user interface for
// Daniel's Passport on FoloToy AI Passport (240x320 ST7789P3, 3 ADC buttons).
#include "passport_ui.h"

#include "bsp_battery.h"
#include "bsp_display.h"
#include "esp_timer.h"
#include "lvgl.h"
#include "passport_quotes.h"
#include "passport_storage.h"
#include <stdio.h>
#include <string.h>

// Distinctly Harrow color palette: Deep Navy, Antique Gold, Warm Parchment Cream
#define HP_NAVY_BG        0x0A1F44u
#define HP_NAVY_DEEP      0x06142Eu
#define HP_NAVY_CARD      0x0F2958u
#define HP_NAVY_FOCUS     0x183D80u
#define HP_GOLD           0xD4AF37u
#define HP_GOLD_BRIGHT    0xE7C65Au
#define HP_GOLD_LINE      0x9A7C28u
#define HP_GOLD_DIM       0x4F411Bu
#define HP_CREAM          0xF4EFE1u
#define HP_MUTED          0x9AAEC9u

#define REPEAT_INITIAL_MS 480u
#define REPEAT_STEP_MS    170u
#define BATTERY_POLL_MS   15000u

typedef enum {
    IDLE_AWAKE = 0,
    IDLE_DIMMED,
    IDLE_SCREEN_OFF,
} idle_stage_t;

static passport_app_t s_app;
static passport_save_blob_t s_save_blob;

static bool s_ui_ready;
static bool s_battery_ok;
static int s_cached_soc = -2;
static uint32_t s_last_bat_poll_ms;

// Idle & wake state (only accessed from the serialized app input/poll worker task)
static uint32_t s_last_activity_ms;
static idle_stage_t s_idle_stage = IDLE_AWAKE;
static bool s_swallow_wake_release;

// Held directional key auto-repeat state
static bool s_dir_held;
static bsp_btn_t s_held_btn;
static uint32_t s_next_repeat_ms;

// Persistent root LVGL widgets
static lv_obj_t *s_scr;
static lv_obj_t *s_outer_frame;
static lv_obj_t *s_body;
static lv_obj_t *s_bat_shell;
static lv_obj_t *s_bat_fill;
static lv_obj_t *s_bat_tip;

// Vector points for the geometric Harrow-inspired escutcheon shield crest
static const lv_point_precise_t k_shield_sm_outline[] = {
    {0, 0}, {14, 0}, {14, 9}, {7, 16}, {0, 9}, {0, 0}
};
static const lv_point_precise_t k_shield_sm_chief[] = {
    {2, 5}, {12, 5}
};
static const lv_point_precise_t k_shield_sm_pale[] = {
    {7, 5}, {7, 14}
};

static const lv_point_precise_t k_shield_lg_outline[] = {
    {0, 0}, {20, 0}, {20, 13}, {10, 23}, {0, 13}, {0, 0}
};
static const lv_point_precise_t k_shield_lg_chief[] = {
    {3, 7}, {17, 7}
};
static const lv_point_precise_t k_shield_lg_pale[] = {
    {10, 7}, {10, 20}
};

passport_app_t *passport_ui_app(void)
{
    return &s_app;
}

static uint32_t now_ms_monotonic(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}

static lv_obj_t *make_panel(lv_obj_t *parent, int x, int y, int w, int h,
                            uint32_t bg_hex, lv_opa_t bg_opa,
                            int radius, int border_w, uint32_t border_hex)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_radius(obj, radius, 0);
    lv_obj_set_style_bg_color(obj, lv_color_hex(bg_hex), 0);
    lv_obj_set_style_bg_opa(obj, bg_opa, 0);
    lv_obj_set_style_border_width(obj, border_w, 0);
    if (border_w > 0) {
        lv_obj_set_style_border_color(obj, lv_color_hex(border_hex), 0);
    }
    return obj;
}

static lv_obj_t *make_rule(lv_obj_t *parent, int x, int y, int w, uint32_t color_hex)
{
    return make_panel(parent, x, y, w, 1, color_hex, LV_OPA_COVER, 0, 0, 0);
}

static lv_obj_t *make_label(lv_obj_t *parent, int x, int y, int w,
                            const char *text, const lv_font_t *font,
                            uint32_t color_hex, lv_text_align_t align)
{
    lv_obj_t *lbl = lv_label_create(parent);
    lv_label_set_text(lbl, text);
    lv_obj_set_pos(lbl, x, y);
    if (w > 0) {
        lv_obj_set_width(lbl, w);
    }
    lv_obj_set_style_text_font(lbl, font, 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(color_hex), 0);
    lv_obj_set_style_text_align(lbl, align, 0);
    return lbl;
}

static void add_shield_crest(lv_obj_t *parent, int x, int y, bool large, uint32_t color_hex)
{
    const lv_point_precise_t *pts_out = large ? k_shield_lg_outline : k_shield_sm_outline;
    const lv_point_precise_t *pts_chf = large ? k_shield_lg_chief   : k_shield_sm_chief;
    const lv_point_precise_t *pts_pal = large ? k_shield_lg_pale    : k_shield_sm_pale;

    lv_obj_t *l1 = lv_line_create(parent);
    lv_line_set_points(l1, pts_out, 6);
    lv_obj_set_pos(l1, x, y);
    lv_obj_set_style_line_width(l1, large ? 2 : 1, 0);
    lv_obj_set_style_line_color(l1, lv_color_hex(color_hex), 0);
    lv_obj_set_style_line_rounded(l1, true, 0);

    lv_obj_t *l2 = lv_line_create(parent);
    lv_line_set_points(l2, pts_chf, 2);
    lv_obj_set_pos(l2, x, y);
    lv_obj_set_style_line_width(l2, 1, 0);
    lv_obj_set_style_line_color(l2, lv_color_hex(color_hex), 0);

    lv_obj_t *l3 = lv_line_create(parent);
    lv_line_set_points(l3, pts_pal, 2);
    lv_obj_set_pos(l3, x, y);
    lv_obj_set_style_line_width(l3, 1, 0);
    lv_obj_set_style_line_color(l3, lv_color_hex(color_hex), 0);
}

static void update_battery_widget(int soc)
{
    if (!s_bat_shell || !s_bat_fill || !s_bat_tip) {
        return;
    }
    if (soc < 0 || soc > 100) {
        lv_obj_add_flag(s_bat_shell, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_bat_tip, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_remove_flag(s_bat_shell, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_bat_tip, LV_OBJ_FLAG_HIDDEN);

    int fill_w = (soc * 14 + 50) / 100;
    if (soc > 0 && fill_w < 2) {
        fill_w = 2;
    }
    lv_obj_set_width(s_bat_fill, fill_w);
}

static void add_standard_header(lv_obj_t *parent, const char *title, const char *subtitle_gold)
{
    add_shield_crest(parent, 18, 16, false, HP_GOLD);
    make_label(parent, 38, 12, 152, title, &lv_font_montserrat_16, HP_CREAM, LV_TEXT_ALIGN_LEFT);
    make_label(parent, 38, 32, 168, subtitle_gold, &lv_font_montserrat_12, HP_GOLD, LV_TEXT_ALIGN_LEFT);
    make_rule(parent, 14, 50, 212, HP_GOLD_LINE);
}

// --- Page 0: Boot Date Uncertainty Check ---
static void build_boot_date_page(lv_obj_t *p)
{
    add_standard_header(p, PASSPORT_APP_NAME_ASCII, "DATE CHECK");

    make_label(p, 18, 62, 204, "Confirm Today's Date",
               &lv_font_montserrat_14, HP_MUTED, LV_TEXT_ALIGN_CENTER);

    lv_obj_t *card = make_panel(p, 18, 88, 204, 118,
                                HP_NAVY_CARD, LV_OPA_COVER, 8, 1, HP_GOLD);
    make_panel(card, 4, 4, 194, 108, HP_NAVY_CARD, LV_OPA_TRANSP, 5, 1, HP_GOLD_DIM);

    uint8_t dow = passport_day_of_week(s_app.edit_date);
    make_label(card, 10, 14, 182, passport_weekday_full_name(dow),
               &lv_font_montserrat_14, HP_GOLD, LV_TEXT_ALIGN_CENTER);

    char date_str[32];
    snprintf(date_str, sizeof(date_str), "%u %s %u",
             (unsigned)s_app.edit_date.day,
             passport_month_short_name(s_app.edit_date.month),
             (unsigned)s_app.edit_date.year);
    make_label(card, 8, 42, 186, date_str,
               &lv_font_montserrat_20, HP_CREAM, LV_TEXT_ALIGN_CENTER);

    make_rule(card, 32, 74, 138, HP_GOLD_DIM);
    make_label(card, 8, 84, 186, "UP: +1 Day    DOWN: -1 Day",
               &lv_font_montserrat_12, HP_MUTED, LV_TEXT_ALIGN_CENTER);

    make_panel(p, 28, 224, 184, 34, HP_NAVY_FOCUS, LV_OPA_COVER, 6, 1, HP_GOLD);
    make_label(p, 28, 233, 184, "OK: Open Passport",
               &lv_font_montserrat_14, HP_GOLD_BRIGHT, LV_TEXT_ALIGN_CENTER);

    make_label(p, 20, 274, 200, "Hold OK: Set Year / Month",
               &lv_font_montserrat_12, HP_GOLD_LINE, LV_TEXT_ALIGN_CENTER);
}

// --- Page 1: Today Page ---
static void build_today_page(lv_obj_t *p)
{
    char date_buf[32];
    passport_format_date(s_app.current_date, date_buf, sizeof(date_buf));
    add_standard_header(p, PASSPORT_APP_NAME_ASCII, date_buf);

    // Four habit rows (y = 54..203)
    for (int i = 0; i < PASSPORT_HABIT_COUNT; ++i) {
        const bool sel = (s_app.today_cursor == (uint8_t)i);
        const int y = 54 + i * 38;
        const passport_status_t st = passport_get_today_status(&s_app, i);

        lv_obj_t *row = make_panel(p, 10, y, 220, 34,
                                   sel ? HP_NAVY_FOCUS : HP_NAVY_CARD,
                                   LV_OPA_COVER, 5,
                                   1, sel ? HP_GOLD : HP_GOLD_DIM);
        if (sel) {
            // Subtle gold left spine marker on active habit row
            make_panel(row, 0, 4, 3, 24, HP_GOLD, LV_OPA_COVER, 1, 0, 0);
        }

        uint32_t name_color = (st == PASSPORT_STATUS_SKIP) ? HP_MUTED : HP_CREAM;
        lv_obj_t *name_lbl = make_label(row, 7, 7, 166, s_app.habit_names[i],
                                        &lv_font_montserrat_16, name_color, LV_TEXT_ALIGN_LEFT);
        lv_label_set_long_mode(name_lbl, LV_LABEL_LONG_CLIP);

        // Right status: empty circle / gold filled "Done" / "Skip"
        if (st == PASSPORT_STATUS_DONE) {
            lv_obj_t *pill = make_panel(row, 175, 6, 39, 20,
                                        HP_GOLD, LV_OPA_COVER, 10, 0, 0);
            make_label(pill, 0, 3, 39, "Done",
                       &lv_font_montserrat_12, HP_NAVY_BG, LV_TEXT_ALIGN_CENTER);
        } else if (st == PASSPORT_STATUS_SKIP) {
            lv_obj_t *pill = make_panel(row, 175, 6, 39, 20,
                                        HP_NAVY_BG, LV_OPA_COVER, 10, 1, HP_GOLD_LINE);
            make_label(pill, 0, 2, 37, "Skip",
                       &lv_font_montserrat_12, HP_GOLD, LV_TEXT_ALIGN_CENTER);
        } else {
            // Empty gold circle (16x16)
            make_panel(row, 187, 8, 16, 16,
                       HP_NAVY_BG, LV_OPA_TRANSP, 8, 2, HP_GOLD);
        }
    }

    // Thin gold horizontal divider above weekly strip & daily quote
    make_rule(p, 14, 208, 212, HP_GOLD_LINE);

    // Seven weekly boxes (trailing 7 days ending current_date), selectable at cursor == 4
    const bool week_sel = (s_app.today_cursor == PASSPORT_HABIT_COUNT);
    lv_obj_t *week_tray = make_panel(p, 12, 212, 216, 38,
                                     week_sel ? HP_NAVY_FOCUS : HP_NAVY_DEEP,
                                     LV_OPA_COVER, 5,
                                     1, week_sel ? HP_GOLD : HP_GOLD_DIM);

    for (int d_idx = 0; d_idx < PASSPORT_WEEK_DAYS; ++d_idx) {
        passport_date_t day_d = passport_date_add_days(s_app.current_date, d_idx - 6);
        uint8_t dow = passport_day_of_week(day_d);
        char day_letter[2] = { passport_weekday_short_name(dow)[0], '\0' };
        const bool is_today = (d_idx == 6);
        const int col_x = 8 + d_idx * 29;

        make_label(week_tray, col_x, 2, 20, day_letter,
                   &lv_font_montserrat_12,
                   is_today ? HP_GOLD_BRIGHT : HP_MUTED,
                   LV_TEXT_ALIGN_CENTER);

        uint8_t done_cnt = passport_count_day_done(&s_app, day_d);
        if (done_cnt == PASSPORT_HABIT_COUNT) {
            // All 4 done -> solid Harrow gold box
            make_panel(week_tray, col_x + 1, 18, 18, 13,
                       HP_GOLD, LV_OPA_COVER, 2, 1, HP_GOLD_BRIGHT);
        } else if (done_cnt > 0) {
            // Partial progress -> gold-bordered box with inner gold core
            lv_obj_t *bx = make_panel(week_tray, col_x + 1, 18, 18, 13,
                                      HP_NAVY_CARD, LV_OPA_COVER, 2, 1, HP_GOLD);
            int bar_w = (done_cnt * 12) / PASSPORT_HABIT_COUNT;
            if (bar_w < 3) bar_w = 3;
            make_panel(bx, 2, 3, bar_w, 5, HP_GOLD, LV_OPA_COVER, 1, 0, 0);
        } else {
            make_panel(week_tray, col_x + 1, 18, 18, 13,
                       HP_NAVY_BG, LV_OPA_COVER, 2,
                       1, is_today ? HP_GOLD_LINE : HP_GOLD_DIM);
        }
    }

    // Today's daily quote in smaller gold text at bottom (y = 254..300)
    char quote_buf[96];
    passport_today_quote_ascii(&s_app, quote_buf, sizeof(quote_buf));
    lv_obj_t *q_lbl = make_label(p, 20, 255, 200, quote_buf,
                                 &lv_font_montserrat_14, HP_GOLD, LV_TEXT_ALIGN_CENTER);
    lv_label_set_long_mode(q_lbl, LV_LABEL_LONG_WRAP);
}

// --- Page 2: Confirm Page ("Done" / "Skip today" / "Back") ---
static void build_confirm_page(lv_obj_t *p)
{
    char date_buf[32];
    passport_format_date(s_app.current_date, date_buf, sizeof(date_buf));
    add_standard_header(p, PASSPORT_APP_NAME_ASCII, date_buf);

    const uint8_t h_idx = s_app.selected_habit;
    const passport_status_t cur_st = passport_get_today_status(&s_app, h_idx);
    const char *st_word = (cur_st == PASSPORT_STATUS_DONE) ? "Current: Done"
                        : (cur_st == PASSPORT_STATUS_SKIP) ? "Current: Skipped"
                        : "Current: Pending";

    make_label(p, 16, 62, 208, s_app.habit_names[h_idx],
               &lv_font_montserrat_18, HP_CREAM, LV_TEXT_ALIGN_CENTER);
    make_label(p, 16, 88, 208, st_word,
               &lv_font_montserrat_12, HP_GOLD, LV_TEXT_ALIGN_CENTER);
    make_rule(p, 40, 108, 160, HP_GOLD_DIM);

    static const char *const k_opts[3] = {
        "Done",
        "Skip today",
        "Back",
    };

    for (int i = 0; i < 3; ++i) {
        const bool sel = (s_app.confirm_cursor == (uint8_t)i);
        const int y = 120 + i * 46;
        lv_obj_t *btn = make_panel(p, 22, y, 196, 38,
                                   sel ? HP_NAVY_FOCUS : HP_NAVY_CARD,
                                   LV_OPA_COVER, 6,
                                   sel ? 2 : 1, sel ? HP_GOLD : HP_GOLD_DIM);

        if (i == 0) {
            // Gold filled dot emblem for Done
            make_panel(btn, 14, 11, 12, 12, HP_GOLD, LV_OPA_COVER, 6, 0, 0);
        } else if (i == 1) {
            // Hollow gold circle for Skip today
            make_panel(btn, 14, 11, 12, 12, HP_NAVY_BG, LV_OPA_TRANSP, 6, 1, HP_GOLD_LINE);
        }

        make_label(btn, 0, 8, 192, k_opts[i],
                   &lv_font_montserrat_16,
                   sel ? HP_GOLD_BRIGHT : HP_CREAM,
                   LV_TEXT_ALIGN_CENTER);
    }

    make_label(p, 20, 276, 200, "OK: Confirm   |   Hold OK: Back",
               &lv_font_montserrat_12, HP_GOLD_LINE, LV_TEXT_ALIGN_CENTER);
}

// --- Page 3: Completion Page (Gold Circular Seal + Enlarged Quote + "All done today.") ---
static void build_completion_page(lv_obj_t *p)
{
    char date_buf[32];
    passport_format_date(s_app.current_date, date_buf, sizeof(date_buf));
    make_label(p, 24, 15, 192, date_buf,
               &lv_font_montserrat_12, HP_GOLD_LINE, LV_TEXT_ALIGN_CENTER);

    // Double-ring formal gold circular passport seal (86x86 centered at x=77, y=34)
    lv_obj_t *seal_outer = make_panel(p, 77, 34, 86, 86,
                                      HP_NAVY_DEEP, LV_OPA_COVER, 43, 2, HP_GOLD);
    lv_obj_t *seal_inner = make_panel(seal_outer, 5, 5, 72, 72,
                                      HP_NAVY_DEEP, LV_OPA_TRANSP, 36, 1, HP_GOLD_LINE);
    add_shield_crest(seal_inner, 25, 11, true, HP_GOLD_BRIGHT);
    make_label(seal_inner, 0, 42, 70, "4 / 4",
               &lv_font_montserrat_14, HP_GOLD_BRIGHT, LV_TEXT_ALIGN_CENTER);

    make_rule(p, 44, 130, 152, HP_GOLD_LINE);

    // Enlarged daily quote in gold
    char quote_buf[96];
    passport_today_quote_ascii(&s_app, quote_buf, sizeof(quote_buf));
    lv_obj_t *q_lbl = make_label(p, 20, 144, 200, quote_buf,
                                 &lv_font_montserrat_20, HP_GOLD_BRIGHT, LV_TEXT_ALIGN_CENTER);
    lv_label_set_long_mode(q_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(q_lbl, 4, 0);

    make_rule(p, 62, 246, 116, HP_GOLD_LINE);

    make_label(p, 20, 256, 200, "All done today.",
               &lv_font_montserrat_16, HP_CREAM, LV_TEXT_ALIGN_CENTER);

    make_label(p, 24, 285, 192, "Press OK to return",
               &lv_font_montserrat_12, HP_GOLD_LINE, LV_TEXT_ALIGN_CENTER);
}

// --- Page 4: Week Page (Seven days x four small gold dots) ---
static void build_week_page(lv_obj_t *p)
{
    int32_t end_delta = -(int32_t)(s_app.week_offset * PASSPORT_WEEK_DAYS);
    passport_date_t d_end = passport_date_add_days(s_app.current_date, end_delta);
    passport_date_t d_start = passport_date_add_days(d_end, -6);

    char range_buf[40];
    snprintf(range_buf, sizeof(range_buf), "%u %s - %u %s %u",
             (unsigned)d_start.day, passport_month_short_name(d_start.month),
             (unsigned)d_end.day, passport_month_short_name(d_end.month),
             (unsigned)d_end.year);
    add_standard_header(p, "Weekly Record", range_buf);

    uint8_t total_done = 0;

    for (int row_i = 0; row_i < PASSPORT_WEEK_DAYS; ++row_i) {
        passport_date_t d = passport_date_add_days(d_start, row_i);
        const bool is_today = passport_date_equals(d, s_app.current_date);
        const int y = 55 + row_i * 31;

        lv_obj_t *row = make_panel(p, 14, y, 212, 28,
                                   is_today ? HP_NAVY_FOCUS : HP_NAVY_CARD,
                                   LV_OPA_COVER, 4,
                                   1, is_today ? HP_GOLD : HP_GOLD_DIM);

        char day_lbl[24];
        snprintf(day_lbl, sizeof(day_lbl), "%s %02u %s",
                 passport_weekday_short_name(passport_day_of_week(d)),
                 (unsigned)d.day,
                 passport_month_short_name(d.month));
        make_label(row, 8, 5, 104, day_lbl,
                   &lv_font_montserrat_14,
                   is_today ? HP_GOLD_BRIGHT : HP_CREAM,
                   LV_TEXT_ALIGN_LEFT);

        // Four small gold dots (one per habit)
        for (int h = 0; h < PASSPORT_HABIT_COUNT; ++h) {
            passport_status_t st = passport_get_status(&s_app, d, h);
            const int dot_x = 120 + h * 22;
            if (st == PASSPORT_STATUS_DONE) {
                total_done++;
                make_panel(row, dot_x, 8, 10, 10, HP_GOLD, LV_OPA_COVER, 5, 0, 0);
            } else if (st == PASSPORT_STATUS_SKIP) {
                lv_obj_t *ring = make_panel(row, dot_x, 8, 10, 10,
                                            HP_NAVY_BG, LV_OPA_COVER, 5, 1, HP_GOLD_LINE);
                make_panel(ring, 2, 4, 4, 1, HP_GOLD_LINE, LV_OPA_COVER, 0, 0, 0);
            } else {
                make_panel(row, dot_x, 8, 10, 10,
                           HP_NAVY_DEEP, LV_OPA_COVER, 5, 1, HP_GOLD_DIM);
            }
        }
    }

    make_rule(p, 16, 274, 208, HP_GOLD_LINE);
    char foot_buf[48];
    snprintf(foot_buf, sizeof(foot_buf), "Done %u/28  |  UP/DN Week  |  OK Back",
             (unsigned)total_done);
    make_label(p, 14, 281, 212, foot_buf,
               &lv_font_montserrat_12, HP_GOLD, LV_TEXT_ALIGN_CENTER);
}

// --- Page 5: Parent Main Menu ---
static void build_parent_page(lv_obj_t *p)
{
    add_standard_header(p, "Parent Handbook", PASSPORT_APP_NAME_ASCII);

    static const char *const k_items[4] = {
        "Set Date",
        "Edit Habit Names",
        "Clear a Day's Mistake",
        "Back to Today",
    };

    for (int i = 0; i < 4; ++i) {
        const bool sel = (s_app.parent_cursor == (uint8_t)i);
        const int y = 66 + i * 48;
        lv_obj_t *card = make_panel(p, 16, y, 208, 40,
                                    sel ? HP_NAVY_FOCUS : HP_NAVY_CARD,
                                    LV_OPA_COVER, 5,
                                    sel ? 2 : 1, sel ? HP_GOLD : HP_GOLD_DIM);
        make_label(card, 12, 10, 184, k_items[i],
                   &lv_font_montserrat_16,
                   sel ? HP_GOLD_BRIGHT : HP_CREAM,
                   LV_TEXT_ALIGN_LEFT);
    }

    make_label(p, 20, 276, 200, "OK: Select   |   Hold OK: Back",
               &lv_font_montserrat_12, HP_GOLD_LINE, LV_TEXT_ALIGN_CENTER);
}

// --- Page 6: Parent Set Date ---
static void build_parent_date_page(lv_obj_t *p)
{
    char preview[32];
    passport_format_date(s_app.edit_date, preview, sizeof(preview));
    add_standard_header(p, "Set Date", preview);

    static const char *const k_labels[3] = { "Year", "Month", "Day" };
    char vals[3][16];
    snprintf(vals[0], sizeof(vals[0]), "%u", (unsigned)s_app.edit_date.year);
    snprintf(vals[1], sizeof(vals[1]), "%s (%02u)",
             passport_month_short_name(s_app.edit_date.month),
             (unsigned)s_app.edit_date.month);
    snprintf(vals[2], sizeof(vals[2]), "%02u", (unsigned)s_app.edit_date.day);

    for (int i = 0; i < 3; ++i) {
        const bool sel = (s_app.date_cursor == (uint8_t)i);
        const bool editing = (sel && s_app.date_field_locked);
        const int y = 60 + i * 44;

        lv_obj_t *row = make_panel(p, 16, y, 208, 36,
                                   editing ? HP_GOLD : (sel ? HP_NAVY_FOCUS : HP_NAVY_CARD),
                                   LV_OPA_COVER, 5,
                                   1, sel ? HP_GOLD_BRIGHT : HP_GOLD_DIM);
        make_label(row, 12, 9, 76, k_labels[i],
                   &lv_font_montserrat_14,
                   editing ? HP_NAVY_BG : HP_MUTED,
                   LV_TEXT_ALIGN_LEFT);
        make_label(row, 90, 8, 104, vals[i],
                   &lv_font_montserrat_16,
                   editing ? HP_NAVY_BG : (sel ? HP_GOLD_BRIGHT : HP_CREAM),
                   LV_TEXT_ALIGN_RIGHT);
    }

    // Save & Cancel buttons
    for (int b = 0; b < 2; ++b) {
        const bool sel = (s_app.date_cursor == (uint8_t)(3 + b));
        lv_obj_t *btn = make_panel(p, 16 + b * 108, 204, 100, 36,
                                   sel ? HP_NAVY_FOCUS : HP_NAVY_CARD,
                                   LV_OPA_COVER, 5,
                                   sel ? 2 : 1, sel ? HP_GOLD : HP_GOLD_DIM);
        make_label(btn, 0, 9, 96, (b == 0) ? "Save Date" : "Cancel",
                   &lv_font_montserrat_14,
                   sel ? HP_GOLD_BRIGHT : HP_CREAM,
                   LV_TEXT_ALIGN_CENTER);
    }

    const char *hint = s_app.date_field_locked
        ? "UP/DN: Change Value  |  OK: Lock"
        : "OK: Edit / Save  |  Hold OK: Back";
    make_label(p, 16, 274, 208, hint,
               &lv_font_montserrat_12, HP_GOLD_LINE, LV_TEXT_ALIGN_CENTER);
}

// --- Page 7: Parent Choose Habit to Edit ---
static void build_parent_habits_page(lv_obj_t *p)
{
    add_standard_header(p, "Edit Habit Names", "Select habit to rename");

    for (int i = 0; i < PASSPORT_HABIT_COUNT + 1; ++i) {
        const bool sel = (s_app.parent_habit_cursor == (uint8_t)i);
        const int y = 58 + i * 42;
        lv_obj_t *row = make_panel(p, 14, y, 212, 36,
                                   sel ? HP_NAVY_FOCUS : HP_NAVY_CARD,
                                   LV_OPA_COVER, 5,
                                   1, sel ? HP_GOLD : HP_GOLD_DIM);
        char line[32];
        if (i < PASSPORT_HABIT_COUNT) {
            snprintf(line, sizeof(line), "%d. %s", i + 1, s_app.habit_names[i]);
        } else {
            snprintf(line, sizeof(line), "Back");
        }
        make_label(row, 10, 8, 192, line,
                   &lv_font_montserrat_14,
                   sel ? HP_GOLD_BRIGHT : HP_CREAM,
                   LV_TEXT_ALIGN_LEFT);
    }

    make_label(p, 18, 278, 204, "OK: Edit   |   Hold OK: Back",
               &lv_font_montserrat_12, HP_GOLD_LINE, LV_TEXT_ALIGN_CENTER);
}

// --- Page 8: Parent 3-Button Habit Name Character Editor ---
static void build_parent_habit_edit_page(lv_obj_t *p)
{
    char sub[32];
    snprintf(sub, sizeof(sub), "Habit %u (%u/%u chars)",
             (unsigned)(s_app.selected_habit + 1u),
             (unsigned)s_app.edit_name_len,
             (unsigned)PASSPORT_HABIT_NAME_MAX);
    add_standard_header(p, "Rename Habit", sub);

    // Live Today-row preview
    lv_obj_t *prev = make_panel(p, 14, 58, 212, 34,
                                HP_NAVY_DEEP, LV_OPA_COVER, 5, 1, HP_GOLD_LINE);
    make_label(prev, 8, 7, 196, s_app.edit_name,
               &lv_font_montserrat_16, HP_CREAM, LV_TEXT_ALIGN_LEFT);

    // 2 rows x 9 character cells (18 max chars)
    for (uint8_t idx = 0; idx < s_app.edit_name_len; ++idx) {
        const int col = idx % 9;
        const int r = idx / 9;
        const int cx = 13 + col * 24;
        const int cy = 102 + r * 34;
        const bool sel = (s_app.name_cursor == idx);
        const bool locked = (sel && s_app.name_char_locked);

        lv_obj_t *cell = make_panel(p, cx, cy, 21, 28,
                                    locked ? HP_GOLD : (sel ? HP_NAVY_FOCUS : HP_NAVY_CARD),
                                    LV_OPA_COVER, 3,
                                    1, sel ? HP_GOLD_BRIGHT : HP_GOLD_DIM);
        char ch_str[2] = {
            (s_app.edit_name[idx] == ' ') ? '_' : s_app.edit_name[idx],
            '\0'
        };
        make_label(cell, 0, 5, 19, ch_str,
                   &lv_font_montserrat_14,
                   locked ? HP_NAVY_BG : (sel ? HP_GOLD_BRIGHT : HP_CREAM),
                   LV_TEXT_ALIGN_CENTER);
    }

    // 4 action buttons in 2x2 grid: +Char, Del, Default, Save
    static const char *const k_tools[4] = { "+Letter", "Delete", "Default", "Save" };
    for (uint8_t t = 0; t < 4u; ++t) {
        const bool sel = (s_app.name_cursor == (uint8_t)(s_app.edit_name_len + t));
        const int bx = 14 + (t % 2) * 110;
        const int by = 180 + (t / 2) * 40;
        lv_obj_t *btn = make_panel(p, bx, by, 102, 32,
                                   sel ? HP_NAVY_FOCUS : HP_NAVY_CARD,
                                   LV_OPA_COVER, 5,
                                   sel ? 2 : 1, sel ? HP_GOLD : HP_GOLD_DIM);
        make_label(btn, 0, 7, 98, k_tools[t],
                   &lv_font_montserrat_14,
                   sel ? HP_GOLD_BRIGHT : HP_CREAM,
                   LV_TEXT_ALIGN_CENTER);
    }

    const char *hint = s_app.name_char_locked
        ? "UP/DN: Cycle Char  |  OK: Lock"
        : "UP/DN: Move  |  OK: Pick  |  Hold: Back";
    make_label(p, 12, 274, 216, hint,
               &lv_font_montserrat_12, HP_GOLD_LINE, LV_TEXT_ALIGN_CENTER);
}

// --- Page 9: Parent Clear Mistake - Day Picker ---
static void build_parent_clear_day_page(lv_obj_t *p)
{
    passport_date_t target = passport_date_add_days(s_app.current_date,
                                                    -(int32_t)s_app.clear_day_offset);
    char sub[32];
    if (s_app.clear_day_offset == 0) {
        snprintf(sub, sizeof(sub), "Today");
    } else {
        snprintf(sub, sizeof(sub), "%u day%s ago",
                 (unsigned)s_app.clear_day_offset,
                 (s_app.clear_day_offset == 1u) ? "" : "s");
    }
    add_standard_header(p, "Clear Mistake", sub);

    lv_obj_t *card = make_panel(p, 16, 62, 208, 158,
                                HP_NAVY_CARD, LV_OPA_COVER, 6, 1, HP_GOLD);
    char d_buf[32];
    passport_format_date(target, d_buf, sizeof(d_buf));
    make_label(card, 10, 10, 188, d_buf,
               &lv_font_montserrat_16, HP_GOLD_BRIGHT, LV_TEXT_ALIGN_CENTER);
    make_rule(card, 20, 34, 168, HP_GOLD_DIM);

    for (int h = 0; h < PASSPORT_HABIT_COUNT; ++h) {
        passport_status_t st = passport_get_status(&s_app, target, h);
        const char *st_txt = (st == PASSPORT_STATUS_DONE) ? "Done"
                           : (st == PASSPORT_STATUS_SKIP) ? "Skip"
                           : "---";
        uint32_t st_col = (st == PASSPORT_STATUS_DONE) ? HP_GOLD_BRIGHT
                        : (st == PASSPORT_STATUS_SKIP) ? HP_MUTED
                        : HP_GOLD_DIM;
        const int ry = 42 + h * 26;
        make_label(card, 12, ry, 132, s_app.habit_names[h],
                   &lv_font_montserrat_12, HP_CREAM, LV_TEXT_ALIGN_LEFT);
        make_label(card, 146, ry, 48, st_txt,
                   &lv_font_montserrat_12, st_col, LV_TEXT_ALIGN_RIGHT);
    }

    make_panel(p, 24, 232, 192, 32, HP_NAVY_FOCUS, LV_OPA_COVER, 5, 1, HP_GOLD);
    make_label(p, 24, 240, 192, "OK: Select Day to Clear",
               &lv_font_montserrat_14, HP_GOLD_BRIGHT, LV_TEXT_ALIGN_CENTER);

    make_label(p, 16, 276, 208, "UP/DN: Change Day  |  Hold OK: Back",
               &lv_font_montserrat_12, HP_GOLD_LINE, LV_TEXT_ALIGN_CENTER);
}

// --- Page 10: Parent Clear Mistake - Habit / Full-Day Action ---
static void build_parent_clear_habit_page(lv_obj_t *p)
{
    passport_date_t target = passport_date_add_days(s_app.current_date,
                                                    -(int32_t)s_app.clear_day_offset);
    char d_buf[32];
    passport_format_date(target, d_buf, sizeof(d_buf));
    add_standard_header(p, "Clear Record", d_buf);

    for (int i = 0; i < PASSPORT_HABIT_COUNT + 2; ++i) {
        const bool sel = (s_app.clear_habit_cursor == (uint8_t)i);
        const int y = 56 + i * 36;
        lv_obj_t *row = make_panel(p, 14, y, 212, 32,
                                   sel ? HP_NAVY_FOCUS : HP_NAVY_CARD,
                                   LV_OPA_COVER, 4,
                                   1, sel ? HP_GOLD : HP_GOLD_DIM);
        if (i < PASSPORT_HABIT_COUNT) {
            passport_status_t st = passport_get_status(&s_app, target, i);
            const char *st_txt = (st == PASSPORT_STATUS_DONE) ? "Done"
                               : (st == PASSPORT_STATUS_SKIP) ? "Skip"
                               : "Empty";
            make_label(row, 8, 7, 146, s_app.habit_names[i],
                       &lv_font_montserrat_14,
                       sel ? HP_GOLD_BRIGHT : HP_CREAM, LV_TEXT_ALIGN_LEFT);
            make_label(row, 154, 8, 50, st_txt,
                       &lv_font_montserrat_12,
                       (st == PASSPORT_STATUS_PENDING) ? HP_MUTED : HP_GOLD,
                       LV_TEXT_ALIGN_RIGHT);
        } else if (i == PASSPORT_HABIT_COUNT) {
            make_label(row, 8, 7, 196, "Clear All 4 Habits",
                       &lv_font_montserrat_14,
                       sel ? HP_GOLD_BRIGHT : HP_GOLD, LV_TEXT_ALIGN_CENTER);
        } else {
            make_label(row, 8, 7, 196, "Back",
                       &lv_font_montserrat_14,
                       sel ? HP_GOLD_BRIGHT : HP_CREAM, LV_TEXT_ALIGN_CENTER);
        }
    }

    make_label(p, 16, 278, 208, "OK: Clear to Empty  |  Hold: Back",
               &lv_font_montserrat_12, HP_GOLD_LINE, LV_TEXT_ALIGN_CENTER);
}

static void render_current_page_locked(void)
{
    if (!s_ui_ready || !s_body) {
        return;
    }
    lv_obj_clean(s_body);

    switch (s_app.page) {
        case PASSPORT_PAGE_BOOT_DATE:          build_boot_date_page(s_body); break;
        case PASSPORT_PAGE_TODAY:              build_today_page(s_body); break;
        case PASSPORT_PAGE_CONFIRM:            build_confirm_page(s_body); break;
        case PASSPORT_PAGE_COMPLETION:         build_completion_page(s_body); break;
        case PASSPORT_PAGE_WEEK:               build_week_page(s_body); break;
        case PASSPORT_PAGE_PARENT:             build_parent_page(s_body); break;
        case PASSPORT_PAGE_PARENT_DATE:        build_parent_date_page(s_body); break;
        case PASSPORT_PAGE_PARENT_HABITS:      build_parent_habits_page(s_body); break;
        case PASSPORT_PAGE_PARENT_HABIT_EDIT:  build_parent_habit_edit_page(s_body); break;
        case PASSPORT_PAGE_PARENT_CLEAR_DAY:   build_parent_clear_day_page(s_body); break;
        case PASSPORT_PAGE_PARENT_CLEAR_HABIT: build_parent_clear_habit_page(s_body); break;
        default:                               build_today_page(s_body); break;
    }
}

void passport_ui_enter(bool battery_available)
{
    s_battery_ok = battery_available;
    s_last_activity_ms = now_ms_monotonic();
    s_last_bat_poll_ms = s_last_activity_ms;
    s_idle_stage = IDLE_AWAKE;
    s_dir_held = false;
    s_swallow_wake_release = false;

    s_scr = lv_obj_create(NULL);
    lv_obj_remove_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(s_scr, lv_color_hex(HP_NAVY_BG), 0);
    lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(s_scr, 0, 0);
    lv_obj_set_style_border_width(s_scr, 0, 0);

    // Dynamic page body container
    s_body = make_panel(s_scr, 0, 0, 240, 320, HP_NAVY_BG, LV_OPA_TRANSP, 0, 0, 0);

    // Concentric r=24 fine gold passport frame inside the r=30 rounded screen mask
    s_outer_frame = make_panel(s_scr, 6, 6, 228, 308,
                               HP_NAVY_BG, LV_OPA_TRANSP, 24, 1, HP_GOLD_LINE);
    lv_obj_remove_flag(s_outer_frame, LV_OBJ_FLAG_CLICKABLE);

    // Top-right battery level indicator (gracefully hidden when soc == -1)
    s_bat_shell = make_panel(s_scr, 196, 17, 18, 10,
                             HP_NAVY_BG, LV_OPA_COVER, 2, 1, HP_GOLD_LINE);
    s_bat_fill = make_panel(s_bat_shell, 1, 1, 0, 6,
                            HP_GOLD, LV_OPA_COVER, 1, 0, 0);
    s_bat_tip = make_panel(s_scr, 214, 20, 2, 4,
                           HP_GOLD_LINE, LV_OPA_COVER, 0, 0, 0);

    int initial_soc = s_battery_ok ? bsp_battery_soc() : -1;
    s_cached_soc = initial_soc;
    update_battery_widget(initial_soc);

    s_ui_ready = true;
    render_current_page_locked();
    lv_screen_load(s_scr);
}

void passport_ui_exit(void)
{
    s_ui_ready = false;
    s_dir_held = false;
    if (s_scr) {
        lv_obj_delete(s_scr);
        s_scr = NULL;
        s_outer_frame = NULL;
        s_body = NULL;
        s_bat_shell = NULL;
        s_bat_fill = NULL;
        s_bat_tip = NULL;
    }
}

static void dispatch_logical_action(passport_key_t key, passport_act_t act)
{
    const passport_page_t prev_page = s_app.page;
    bool persisted_changed = false;

    passport_handle_input(&s_app, key, act, &persisted_changed);

    if (s_app.page != prev_page) {
        // Stop any directional hold-repeat on page transition
        s_dir_held = false;
    }

    if (persisted_changed) {
        // Save immediately on state change (outside LVGL lock!)
        passport_serialize(&s_app, &s_save_blob);
        passport_storage_enqueue(&s_save_blob);
    }

    if (bsp_lvgl_lock(300)) {
        render_current_page_locked();
        bsp_lvgl_unlock();
    }
}

void passport_ui_on_button(bsp_btn_t btn, bsp_btn_ev_t ev)
{
    if (!s_ui_ready) {
        return;
    }

    const uint32_t now = now_ms_monotonic();

    // If screen was turned off in idle standby, ANY button press wakes the display
    // immediately and swallows that wake gesture until release so no habit is toggled
    // blindly in the dark.
    if (s_idle_stage == IDLE_SCREEN_OFF) {
        s_last_activity_ms = now;
        s_idle_stage = IDLE_AWAKE;
        s_dir_held = false;
        bsp_display_backlight(100);
        s_swallow_wake_release = (ev != BSP_BTN_RELEASE);
        return;
    }

    if (s_swallow_wake_release) {
        s_last_activity_ms = now;
        if (ev == BSP_BTN_RELEASE) {
            s_swallow_wake_release = false;
        }
        return;
    }

    if (s_idle_stage == IDLE_DIMMED) {
        s_idle_stage = IDLE_AWAKE;
        bsp_display_backlight(100);
    }
    s_last_activity_ms = now;

    if (ev == BSP_BTN_RELEASE) {
        if (s_dir_held && btn == s_held_btn) {
            s_dir_held = false;
        }
        return;
    }

    // UP and DOWN act immediately on PRESS (zero double-click merge latency)
    // and arm smooth hold-to-repeat for date / 90-day history / letter cycling.
    if (btn == BSP_BTN_UP || btn == BSP_BTN_DOWN) {
        if (ev == BSP_BTN_PRESS) {
            s_dir_held = true;
            s_held_btn = btn;
            s_next_repeat_ms = now + REPEAT_INITIAL_MS;
            dispatch_logical_action(btn == BSP_BTN_UP ? PASSPORT_KEY_UP : PASSPORT_KEY_DOWN,
                                    PASSPORT_ACT_SHORT);
        }
        return;
    }

    // CONFIRM (OK) distinguishes Short press (CLICK/DOUBLE) vs Long press (~0.5 s).
    if (btn == BSP_BTN_OK) {
        s_dir_held = false;
        if (ev == BSP_BTN_CLICK || ev == BSP_BTN_DOUBLE) {
            dispatch_logical_action(PASSPORT_KEY_CONFIRM, PASSPORT_ACT_SHORT);
        } else if (ev == BSP_BTN_LONG) {
            dispatch_logical_action(PASSPORT_KEY_CONFIRM, PASSPORT_ACT_LONG);
        }
    }
}

bool passport_ui_poll_idle_and_repeat(uint32_t now_ms)
{
    if (!s_ui_ready) {
        return false;
    }

    // 1. Directional key hold-to-repeat
    if (s_dir_held && (int32_t)(now_ms - s_next_repeat_ms) >= 0) {
        s_next_repeat_ms = now_ms + REPEAT_STEP_MS;
        s_last_activity_ms = now_ms;
        dispatch_logical_action(s_held_btn == BSP_BTN_UP ? PASSPORT_KEY_UP : PASSPORT_KEY_DOWN,
                                PASSPORT_ACT_SHORT);
    }

    // 2. Periodic battery SOC refresh while screen is visible
    if (s_battery_ok && s_idle_stage != IDLE_SCREEN_OFF &&
        (uint32_t)(now_ms - s_last_bat_poll_ms) >= BATTERY_POLL_MS) {
        s_last_bat_poll_ms = now_ms;
        int soc = bsp_battery_soc();
        if (soc != s_cached_soc) {
            s_cached_soc = soc;
            if (bsp_lvgl_lock(150)) {
                update_battery_widget(soc);
                bsp_lvgl_unlock();
            }
        }
    }

    // 3. Staged inactivity power policy: Dim -> Screen-Off -> Hardware Deep Sleep
    const uint32_t idle_ms = now_ms - s_last_activity_ms;
    if (idle_ms >= PASSPORT_IDLE_DEEP_SLEEP_MS) {
        return true;
    }
    if (idle_ms >= PASSPORT_IDLE_SCREEN_OFF_MS) {
        if (s_idle_stage != IDLE_SCREEN_OFF) {
            s_idle_stage = IDLE_SCREEN_OFF;
            s_dir_held = false;
            bsp_display_backlight(0);
        }
    } else if (idle_ms >= PASSPORT_IDLE_DIM_MS) {
        if (s_idle_stage == IDLE_AWAKE) {
            s_idle_stage = IDLE_DIMMED;
            bsp_display_backlight(20);
        }
    }

    return false;
}
