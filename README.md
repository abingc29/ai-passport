<p align="right">
  <a href="README.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Daniel's Passport — Offline Daily Habit Handbook

An offline daily habit tracker built specifically for **FoloToy AI Passport** (ESP32-C3, 8 MB Flash, no PSRAM, 240x320 ST7789P3 display, and three shared-ADC physical buttons), tailored for a 9-year-old pupil named **Daniel** at **Harrow International School Hong Kong**.

## Design & Features

- **Harrow Handbook Visual Identity**: Deep Harrow Navy (`#0A1F44`) canvas, Antique Gold (`#D4AF37`) and fine brass (`#9A7C28`) hairline borders, warm parchment cream (`#F4EFE1`) formal English typography, a concentric `r=24` passport border aligned with the `r=30` hardware rounded screen mask, and a restrained geometric vector escutcheon shield crest.
- **Four Daily Habits**:
  1. `Homework checked`
  2. `Reading 30 min`
  3. `Piano practice`
  4. `Chinese 10 chars`
- **365 Daily Quotes**: Selects one short motto per day of the year (`1..365`), rendered in smaller gold text on the **Today** page and enlarged (`Montserrat 20`) beneath a double-ring gold circular passport seal on the **Completion** page (`"All done today."`).
- **Weekly Ledger**: Trailing 7-day summary boxes on the **Today** page plus a dedicated **Week** page (`7 days x 4 small gold dots`) browsable across 90 days of saved history.
- **Parent Handbook (`Hold Confirm` on Today)**: Set Year/Month/Day date, edit any of the four habit names with a 3-button character wheel, or clear an accidental entry on an individual habit or entire day.
- **Power-Loss Resilient NVS Persistence**: Dual-slot (`slot_a` / `slot_b`) IEEE CRC-32 ping-pong storage writes **only on state change**, retaining 90 days of records (exceeding the 60-day requirement).
- **Boot Date Certainty & Staged Auto-Sleep**: Prompts for fast `UP`/`DOWN` date confirmation on cold or overnight boot, dims at 25 s, blanks screen at 60 s (instant wake on any key), and enters full hardware deep sleep at 3 minutes with GPIO0 low-level wakeup on any button.

## Three-Button Controls

| Button & Gesture | Behavior |
| --- | --- |
| `UP` / `DOWN` | Move selection, adjust date (`+1` / `-1` day on boot check), browse weekly history, or cycle characters |
| `Confirm` (`OK`) Short Press | Open habit confirmation (`Done` / `Skip today` / `Back`), open `Week` page from the 7-day strip, or confirm action |
| `Confirm` (`OK`) Long Press (~0.5 s) | Return to previous page, open **Parent Handbook** from **Today**, or open full `Year/Month/Day` editor from Boot Date Check |
| Any Button (when sleeping) | Wake display from standby or hardware deep sleep |

## Architecture

- [`main/passport_quotes.h`](main/passport_quotes.h) / [`main/passport_quotes.c`](main/passport_quotes.c): Verbatim 365 daily quotes table and UTF-8 typographic punctuation normalizer for built-in LVGL Montserrat fonts.
- [`main/passport_logic.h`](main/passport_logic.h) / [`main/passport_logic.c`](main/passport_logic.c): Pure C11 civil calendar, 90-day record store, 3-button page reducer, state-change detector, and CRC-32 dual-slot serializer.
- [`main/passport_storage.h`](main/passport_storage.h) / [`main/passport_storage.c`](main/passport_storage.c): Non-blocking FreeRTOS NVS worker managing alternating `"slot_a"` / `"slot_b"` commits and pre-sleep flush.
- [`main/passport_ui.h`](main/passport_ui.h) / [`main/passport_ui.c`](main/passport_ui.c): Custom LVGL 9 Harrow Navy & Gold interface, vector shield crest, battery indicator, and staged idle power manager.
- [`main/main.c`](main/main.c): Boot date-certainty check, deep-sleep GPIO0 key-wake guard, immediate ES8311 codec suspend, and ordered terminal deep-sleep shutdown.

## Validation & Flashing

With **ESP-IDF v5.5.3** activated (see [Environment Setup](docs/development/engineering/environment-setup.md) and [Build and Test](docs/development/engineering/build-and-test.md)):

```bash
./tools/validate.sh --static    # Repository checks, glyph check, and host C/Python tests
./tools/validate.sh --firmware  # Isolated ESP-IDF v5.5.3 build + merged 0x0 image verification
./tools/validate.sh             # Complete validation gate
```

Flash the verified merged image from `0x0` (see [Firmware Layout](docs/development/engineering/firmware-layout.md#flashing-and-stored-data) regarding stored NVS data):

```bash
python -m esptool --chip esp32c3 -p <PORT> -b 460800 \
    write-flash 0x0 build/FoloToy-AI-Passport-full.bin
```

For AI agent instructions, start at [`AGENTS.md`](AGENTS.md).
