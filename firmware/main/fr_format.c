#include "fr_format.h"

#include <stdio.h>
#include <string.h>

static const char *const DAYS[] = {
    "Dim.", "Lun.", "Mar.", "Mer.", "Jeu.", "Ven.", "Sam.",
};

static const char *const MONTHS[] = {
    "janvier", "février", "mars", "avril", "mai", "juin",
    "juillet", "août", "septembre", "octobre", "novembre", "décembre",
};

static const char *const MONTHS_SHORT[] = {
    "janv.", "févr.", "mars", "avr.", "mai", "juin",
    "juill.", "août", "sept.", "oct.", "nov.", "déc.",
};

void fr_format_time(char *out, size_t size, const struct tm *t)
{
    snprintf(out, size, "%d h %02d", t->tm_hour, t->tm_min);
}

void fr_format_clock(char *out, size_t size, const struct tm *t)
{
    snprintf(out, size, "%02d:%02d", t->tm_hour, t->tm_min);
}

void fr_format_date(char *out, size_t size, const struct tm *t)
{
    snprintf(out, size, "%s %d%s %s", DAYS[t->tm_wday % 7], t->tm_mday,
             t->tm_mday == 1 ? "er" : "", MONTHS_SHORT[t->tm_mon % 12]);
}

void fr_format_hour(char *out, size_t size, const char *hhmm)
{
    int h, m;
    if (sscanf(hhmm, "%d:%d", &h, &m) != 2) {
        snprintf(out, size, "%s", hhmm);
    } else if (m) {
        snprintf(out, size, "%d h %02d", h, m);
    } else {
        snprintf(out, size, "%d h", h);
    }
}

bool fr_parse_date(const char *date, struct tm *t)
{
    memset(t, 0, sizeof(*t));
    if (sscanf(date, "%4d-%2d-%2d", &t->tm_year, &t->tm_mon, &t->tm_mday) != 3) return false;
    t->tm_year -= 1900;
    t->tm_mon -= 1;
    t->tm_hour = 12;
    t->tm_isdst = -1;
    mktime(t);
    return true;
}

void fr_add_days(const char *date, int days, char out[11])
{
    struct tm t;
    if (!fr_parse_date(date, &t)) {
        out[0] = '\0';
        return;
    }
    t.tm_mday += days;
    mktime(&t);
    strftime(out, 11, "%Y-%m-%d", &t);
}

void fr_week_start(const char *date, char out[11])
{
    struct tm t;
    if (!fr_parse_date(date, &t)) {
        out[0] = '\0';
        return;
    }
    fr_add_days(date, -t.tm_wday, out); // tm_wday: 0 is Sunday
}

void fr_format_range(char *out, size_t size, const char *from, const char *to)
{
    struct tm a, b;
    if (!fr_parse_date(from, &a) || !fr_parse_date(to, &b)) {
        out[0] = '\0';
        return;
    }
    if (a.tm_mon == b.tm_mon) {
        snprintf(out, size, "%d%s au %d %s", a.tm_mday, a.tm_mday == 1 ? "er" : "", b.tm_mday,
                 MONTHS[b.tm_mon % 12]);
    } else {
        snprintf(out, size, "%d%s %s au %d %s", a.tm_mday, a.tm_mday == 1 ? "er" : "",
                 MONTHS[a.tm_mon % 12], b.tm_mday, MONTHS[b.tm_mon % 12]);
    }
}
