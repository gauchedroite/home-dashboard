// Battery voltage and current from the Tab5's INA226 (I2C 0x41, 5 mΩ shunt; setup from
// M5Stack's M5Tab5-UserDemo). Read every second, with the mean current kept per screen
// level (on, dimmed, off), to see what each costs. Logged every minute, shown in
// Paramètres (it has to be read unplugged, without the serial log). Also turns on charging
// from USB-C, which is off by default.
#pragma once

#include <stdbool.h>

typedef struct {
    bool ok;         // false: the INA226 did not answer
    float volts;     // bus voltage
    float amps;      // positive is discharge, negative is charge
    bool charging;   // current is going into the battery
    int percent;     // level estimated from the voltage, 0–100; -1 without a battery
    float mean[3];   // mean current per power level (power.h), since boot, not while charging
    float minutes[3]; // time those means cover
} battery_t;

// Before wifi_start(): both use the IO expander at 0x44, which has no lock.
void battery_start(void);

// The latest reading. Any task.
battery_t battery_get(void);
