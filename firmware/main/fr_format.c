#include "fr_format.h"

#include <stdio.h>

static const char *const DAYS[] = {
    "Dimanche", "Lundi", "Mardi", "Mercredi", "Jeudi", "Vendredi", "Samedi",
};

static const char *const MONTHS[] = {
    "janvier", "février", "mars", "avril", "mai", "juin",
    "juillet", "août", "septembre", "octobre", "novembre", "décembre",
};

void fr_format_time(char *out, size_t size, const struct tm *t, bool clock_24h)
{
    if (clock_24h) {
        snprintf(out, size, "%d h %02d", t->tm_hour, t->tm_min);
        return;
    }
    int hour = t->tm_hour % 12;
    snprintf(out, size, "%d h %02d %s", hour ? hour : 12, t->tm_min,
             t->tm_hour < 12 ? "a.m." : "p.m.");
}

void fr_format_date(char *out, size_t size, const struct tm *t)
{
    snprintf(out, size, "%s %d%s %s", DAYS[t->tm_wday % 7], t->tm_mday,
             t->tm_mday == 1 ? "er" : "", MONTHS[t->tm_mon % 12]);
}
