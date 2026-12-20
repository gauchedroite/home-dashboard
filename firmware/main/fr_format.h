// French (fr-CA) date and time text. C has no fr-CA locale, so the names are here.
// Output is UTF-8: the accents (décembre, février, août) need the generated fonts.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

// "14 h 05" (24 h) or "2 h 05 p.m." (12 h).
void fr_format_time(char *out, size_t size, const struct tm *t, bool clock_24h);

// "Samedi 19 décembre"; "Lundi 1er décembre" on the first of the month.
void fr_format_date(char *out, size_t size, const struct tm *t);
