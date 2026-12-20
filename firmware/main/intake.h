// Checkbox changes not yet confirmed by the server (PUT /intake). Kept in RAM and in
// cache/queue.jsonl on the microSD card, so they survive a restart while offline.
// Sent in order by the API task; PUT /intake is idempotent, so resending is safe.
#pragma once

#include <stdbool.h>
#include "dashboard.h"

typedef struct {
    char date[11];
    char meal[DASH_ID_SIZE];
    char category[DASH_ID_SIZE];
    bool checked;
} intake_change_t;

// Loads the queue left on the card by the previous run.
void intake_init(bool card_mounted);

// Records a change (from the UI). A pending change for the same box is replaced.
void intake_set(const char *date, const char *meal, const char *category, bool checked);

// The oldest pending change, without removing it. False when the queue is empty.
bool intake_peek(intake_change_t *out);

// Removes the change intake_peek() returned, once the server answered for it. A box
// changed again meanwhile stays queued with its new value.
void intake_done(const intake_change_t *sent);

int intake_pending(void);

// Applies pending changes for d->date, so a fetched or cached dashboard shows what was
// ticked on screen even before the server has it.
void intake_overlay(dashboard_t *d);
