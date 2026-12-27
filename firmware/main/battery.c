#include "battery.h"

#include "bsp/esp-bsp.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "power.h"

static const char *TAG = "battery";

#define INA226_ADDR 0x41
#define REG_CONFIG 0x00
#define REG_BUS 0x02
#define REG_CURRENT 0x04
#define REG_CALIBRATION 0x05
// 16 averages, 1.1 ms bus and shunt conversions, shunt and bus continuous (as M5Stack).
#define CONFIG_VALUE 0x0527
// 0.00512 / (current LSB 0.3 mA * shunt 5 mΩ): M5Stack's calibrate(0.005, 8.192).
#define CALIBRATION_VALUE 3413
#define CURRENT_LSB 0.0003f
#define BUS_LSB 0.00125f
#define READ_MS 1000
#define LOG_EVERY 60 // readings
#define CHARGING_AMPS -0.02f // below this the battery is filling (positive is discharge)
// The IP2326 charger, on the second IO expander (0x44, the one that powers the C6).
#define PIN_NCHG_QC_EN IO_EXPANDER_PIN_NUM_5 // low: 1000 mA setting, high: 500 mA
#define PIN_CHG_EN IO_EXPANDER_PIN_NUM_7     // high: charge

static i2c_master_dev_handle_t s_dev;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static battery_t s_now;
static double s_sum[3];  // amps, per level
static uint32_t s_n[3]; // readings, per level

static esp_err_t write_reg(uint8_t reg, uint16_t value)
{
    uint8_t buf[3] = {reg, value >> 8, value & 0xff};
    return i2c_master_transmit(s_dev, buf, sizeof(buf), 100);
}

static esp_err_t read_reg(uint8_t reg, uint16_t *value)
{
    uint8_t buf[2];
    esp_err_t err = i2c_master_transmit_receive(s_dev, &reg, 1, buf, sizeof(buf), 100);
    if (err == ESP_OK) *value = (uint16_t)(buf[0] << 8 | buf[1]);
    return err;
}

// Charging from USB-C is off until CHG_EN goes high: the expander's driver resets it with
// every pin pulled low. The 1000 mA setting, as M5Stack does (about 730 mA measured): at
// 500 mA the charger does not start, it only keeps going once started.
static void enable_charging(void)
{
    esp_io_expander_handle_t x = bsp_io_expander1_init();
    const uint32_t pins = PIN_NCHG_QC_EN | PIN_CHG_EN;
    if (!x || esp_io_expander_set_dir(x, pins, IO_EXPANDER_OUTPUT) != ESP_OK ||
        esp_io_expander_set_level(x, PIN_NCHG_QC_EN, 0) != ESP_OK ||
        esp_io_expander_set_level(x, PIN_CHG_EN, 1) != ESP_OK ||
        esp_io_expander_set_output_mode(x, pins, IO_EXPANDER_OUTPUT_MODE_PUSH_PULL) != ESP_OK) {
        ESP_LOGW(TAG, "charging could not be turned on");
        return;
    }
    ESP_LOGI(TAG, "charging enabled");
}

static void task(void *arg)
{
    for (uint32_t i = 1;; i++) {
        vTaskDelay(pdMS_TO_TICKS(READ_MS));
        uint16_t bus, current;
        bool ok = read_reg(REG_BUS, &bus) == ESP_OK && read_reg(REG_CURRENT, &current) == ESP_OK;
        power_level_t level = power_level();
        taskENTER_CRITICAL(&s_lock);
        s_now.ok = ok;
        if (ok) {
            s_now.volts = bus * BUS_LSB;
            s_now.amps = (int16_t)current * CURRENT_LSB;
            s_now.charging = s_now.amps < CHARGING_AMPS;
            if (!s_now.charging) { // the means are what the tablet draws
                s_sum[level] += s_now.amps;
                s_n[level]++;
                s_now.mean[level] = s_sum[level] / s_n[level];
                s_now.minutes[level] = s_n[level] * (READ_MS / 60000.0f);
            }
        }
        battery_t b = s_now;
        taskEXIT_CRITICAL(&s_lock);
        if (i % LOG_EVERY == 0) {
            if (!b.ok) ESP_LOGW(TAG, "INA226 not answering");
            else
                ESP_LOGI(TAG, "%.2f V, %.0f mA; mean on %.0f mA (%.0f min), dimmed %.0f mA (%.0f min), off %.0f mA (%.0f min)",
                         b.volts, b.amps * 1000, b.mean[LEVEL_ON] * 1000, b.minutes[LEVEL_ON],
                         b.mean[LEVEL_DIM] * 1000, b.minutes[LEVEL_DIM], b.mean[LEVEL_OFF] * 1000,
                         b.minutes[LEVEL_OFF]);
        }
    }
}

void battery_start(void)
{
    if (bsp_i2c_init() != ESP_OK) return; // already done by the display; harmless again
    enable_charging();
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = INA226_ADDR,
        .scl_speed_hz = 400000,
    };
    if (i2c_master_bus_add_device(bsp_i2c_get_handle(), &cfg, &s_dev) != ESP_OK ||
        write_reg(REG_CONFIG, CONFIG_VALUE) != ESP_OK || write_reg(REG_CALIBRATION, CALIBRATION_VALUE) != ESP_OK) {
        ESP_LOGW(TAG, "INA226 not found at 0x%02x", INA226_ADDR);
        return;
    }
    xTaskCreate(task, "battery", 4096, NULL, 2, NULL);
}

battery_t battery_get(void)
{
    taskENTER_CRITICAL(&s_lock);
    battery_t b = s_now;
    taskEXIT_CRITICAL(&s_lock);
    return b;
}
