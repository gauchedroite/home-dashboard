// Battery voltage and current from the Tab5's INA226 (I2C 0x41, 5 mΩ shunt; setup from
// M5Stack's M5Tab5-UserDemo). Read every second, with the mean current kept per screen
// level (on, dimmed, off), to see what each costs. Logged every minute, shown in
// Paramètres (it has to be read unplugged, without the serial log).
#pragma once

#include <stdbool.h>

typedef struct {
    bool ok;         // false: the INA226 did not answer
    float volts;     // bus voltage
    float amps;      // signed, as the INA226 gives it (sign not yet known)
    float mean[3];   // mean current per power level (power.h), since boot
    float minutes[3]; // time spent at each level, since boot
} battery_t;

void battery_start(void);

// The latest reading. Any task.
battery_t battery_get(void);
