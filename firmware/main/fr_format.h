// French (fr-CA) date and time text. C has no fr-CA locale, so the names are here.
// Output is UTF-8: the accents (décembre, février, août) need the generated fonts.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

// "14 h 05" (24 h; the device has no 12 h mode).
void fr_format_time(char *out, size_t size, const struct tm *t);

// The clock on Accueil: "14:05", always 24 h.
void fr_format_clock(char *out, size_t size, const struct tm *t);

// "Samedi 19 décembre"; "Lundi 1er décembre" on the first of the month.
void fr_format_date(char *out, size_t size, const struct tm *t);

// "23:00" -> "23 h", "07:30" -> "7 h 30"; anything else is copied as is.
void fr_format_hour(char *out, size_t size, const char *hhmm);

// "14 au 27 décembre", or "29 décembre au 11 janvier" across two months.
void fr_format_range(char *out, size_t size, const char *from, const char *to);

// Dates as the API sends them (YYYY-MM-DD), at noon local time (away from DST edges);
// tm_wday is filled in. False when the text is not a date.
bool fr_parse_date(const char *date, struct tm *t);

// date plus days, as YYYY-MM-DD; "" when date is not a date.
void fr_add_days(const char *date, int days, char out[11]);

// The Sunday of date's week, as YYYY-MM-DD: weeks start on Sunday, like the family's
// paper calendars.
void fr_week_start(const char *date, char out[11]);
