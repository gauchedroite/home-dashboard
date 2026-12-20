// Historique: for each meal, a table of its categories × the last 7 days, ✓ or –, with
// ‹ › to move a week at a time. Layout: firmware/DESIGN.md.
#pragma once

// Shows Historique for the 7 days ending today; Retour comes back to the screen that was
// active. LVGL task.
void ui_history_open(void);
