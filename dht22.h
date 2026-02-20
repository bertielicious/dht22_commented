#pragma once   // Prevents this header from being included multiple times

#include "esp_err.h"      // For esp_err_t return codes
#include "driver/gpio.h"  // For gpio_num_t and GPIO functions

// Structure to hold the decoded temperature and humidity values
typedef struct {
    float temperature;   // Temperature in °C
    float humidity;      // Relative humidity in %
} dht22_reading_t;

// Initializes the DHT22 driver on the specified GPIO pin
esp_err_t dht22_init(gpio_num_t pin);

// Performs a blocking read of the DHT22 sensor
esp_err_t dht22_read(dht22_reading_t *out);