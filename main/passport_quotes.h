// main/passport_quotes.h
// Daily quotes table (365 entries indexed by day-of-year 1..365) and
// ASCII typography normalizer for built-in LVGL Montserrat fonts.
#pragma once

#include <stddef.h>

#define PASSPORT_QUOTE_COUNT 365

extern const char *quotes[365];

// Return the raw quote pointer for 1-based day_of_year (clamped to 1..365).
const char *passport_quote_for_day_of_year(int day_of_year);

// Copy UTF-8 string into dst while normalizing typographic curly apostrophes,
// curly double quotes, and en/em dashes into printable ASCII (0x20..0x7E)
// covered by LVGL's built-in Montserrat fonts without placeholder boxes.
void passport_normalize_ascii(const char *src, char *dst, size_t dst_size);
