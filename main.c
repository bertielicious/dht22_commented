#include "dht22.h"          // Header for this driver
#include "esp_log.h"        // Logging macros
#include "esp_timer.h"      // Microsecond timer
#include "driver/gpio.h"    // GPIO functions

#define TAG "DHT22"         // Tag used for ESP_LOG messages

// Stores the GPIO pin used for the DHT22 data line
static gpio_num_t dht_pin;

// Timing constants for the DHT22 protocol
#define DHT22_START_LOW_US     1000   // Host pulls line low for 1 ms
#define DHT22_START_RELEASE_US 30     // Host releases line for 30 us

// -----------------------------------------------------------------------------
// Helper function: wait until the pin reaches a specific logic level
// Returns 0 on success, -1 on timeout
// -----------------------------------------------------------------------------
static inline int wait_for_level(int level, uint32_t timeout_us)
{
    int64_t start = esp_timer_get_time();   // Record start time in microseconds

    // Loop until the pin matches the desired level
    while (gpio_get_level(dht_pin) != level) {

        // If we've waited longer than timeout_us, give up
        if ((esp_timer_get_time() - start) > timeout_us) {
            return -1;   // Timed out
        }
    }

    return 0;   // Success
}

// -----------------------------------------------------------------------------
// Initialize the DHT22 GPIO pin
// -----------------------------------------------------------------------------
esp_err_t dht22_init(gpio_num_t pin)
{
    dht_pin = pin;   // Store the pin globally

    // Configure the pin as open‑drain with pull‑up
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << pin,        // Select this pin
        .mode = GPIO_MODE_INPUT_OUTPUT_OD,  // Open‑drain mode
        .pull_up_en = GPIO_PULLUP_ENABLE,   // Enable internal pull‑up
    };

    // Apply the configuration
    return gpio_config(&cfg);
}

// -----------------------------------------------------------------------------
// Perform a blocking read of the DHT22 sensor
// -----------------------------------------------------------------------------
esp_err_t dht22_read(dht22_reading_t *out)
{
    uint8_t data[5] = {0};   // Buffer for the 5 bytes sent by the sensor

    // -------------------------------------------------------------------------
    // Send start signal to the DHT22
    // -------------------------------------------------------------------------

    gpio_set_direction(dht_pin, GPIO_MODE_OUTPUT_OD);  // Set pin as output
    gpio_set_level(dht_pin, 0);                        // Pull line LOW
    esp_rom_delay_us(DHT22_START_LOW_US);              // Hold for 1 ms

    gpio_set_level(dht_pin, 1);                        // Release line (HIGH)
    esp_rom_delay_us(DHT22_START_RELEASE_US);          // Wait 30 us

    gpio_set_direction(dht_pin, GPIO_MODE_INPUT);      // Switch to input mode

    // -------------------------------------------------------------------------
    // Sensor response sequence:
    // 1. Sensor pulls LOW (80 us)
    // 2. Sensor pulls HIGH (80 us)
    // 3. Sensor pulls LOW again to start data transmission
    // -------------------------------------------------------------------------

    if (wait_for_level(0, 100) < 0) return ESP_ERR_TIMEOUT;  // Wait for LOW
    if (wait_for_level(1, 100) < 0) return ESP_ERR_TIMEOUT;  // Wait for HIGH
    if (wait_for_level(0, 100) < 0) return ESP_ERR_TIMEOUT;  // Wait for LOW

    // -------------------------------------------------------------------------
    // Read 40 bits (5 bytes)
    // Each bit:
    //   - Starts with a 50 us LOW
    //   - Followed by HIGH:
    //       ~26–28 us = 0
    //       ~70 us    = 1
    // -------------------------------------------------------------------------

    for (int bit = 0; bit < 40; bit++) {

        // Wait for the HIGH pulse that begins the bit
        if (wait_for_level(1, 70) < 0) return ESP_ERR_TIMEOUT;

        int64_t start = esp_timer_get_time();   // Timestamp when HIGH begins

        // Wait for the HIGH pulse to end (line goes LOW)
        if (wait_for_level(0, 100) < 0) return ESP_ERR_TIMEOUT;

        int64_t duration = esp_timer_get_time() - start;  // HIGH pulse width

        // Determine which byte we are filling
        int byte = bit / 8;

        // Shift existing bits left to make room for the new bit
        data[byte] <<= 1;

        // If HIGH lasted >50 us, it's a '1'
        if (duration > 50) {
            data[byte] |= 1;
        }
    }

    // -------------------------------------------------------------------------
    // Verify checksum
    // -------------------------------------------------------------------------

    uint8_t sum = data[0] + data[1] + data[2] + data[3];

    if (sum != data[4]) {
        ESP_LOGE(TAG, "Checksum error");
        return ESP_ERR_INVALID_CRC;
    }

    // -------------------------------------------------------------------------
    // Convert raw data to temperature and humidity
    // -------------------------------------------------------------------------

    uint16_t rh = (data[0] << 8) | data[1];   // Humidity * 10
    uint16_t tp = (data[2] << 8) | data[3];   // Temperature * 10

    out->humidity = rh / 10.0f;               // Convert to %
    out->temperature = (tp & 0x8000)          // Check sign bit
                       ? -(tp & 0x7FFF) / 10.0f
                       : tp / 10.0f;

    return ESP_OK;   // Success
}

#include <stdio.h>           // For printf
#include "dht22.h"           // Our driver
#include "esp_log.h"         // Logging
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define DHT_PIN GPIO_NUM_19   // Choose your GPIO pin

void app_main(void)
{
    // Initialize the DHT22 driver
    ESP_ERROR_CHECK(dht22_init(DHT_PIN));

    while (1) {

        dht22_reading_t r;   // Struct to hold results

        // Perform a blocking read
        esp_err_t err = dht22_read(&r);

        if (err == ESP_OK) {
            // Print temperature and humidity
            printf("Temp: %.1f°C  Humidity: %.1f%%\n",
                   r.temperature, r.humidity);
        } else {
            // Print error message
            printf("DHT22 read failed: %s\n", esp_err_to_name(err));
        }

        // Wait 2 seconds before next reading
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}
