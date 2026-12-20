// GET /schedule (api/README.md): two weeks of the daughter's shifts and the
// grand-daughter's school days, for Horaire.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "dashboard.h"

#define SCHED_DAYS 14 // Sunday of this week to Saturday of next week

typedef enum {
    SCHOOL_UNKNOWN, // a value this firmware doesn't know yet
    SCHOOL_DAY,     // "school"
    SCHOOL_PEDAGOGICAL,
    SCHOOL_HOLIDAY,
    SCHOOL_WEEKEND,
} school_t;

typedef struct {
    char date[11];
    dash_shift_t shift;
    char start[6], end[6]; // "07:00"; "" for vacation and off
    school_t school;
} schedule_day_t;

typedef struct {
    int n_days;
    schedule_day_t days[SCHED_DAYS];
} schedule_t;

// Parses a /schedule response into *out (zeroed first). Days with a bad date are skipped;
// only the first SCHED_DAYS are kept. False when json is not a /schedule response.
bool schedule_parse(const char *json, size_t len, schedule_t *out);
