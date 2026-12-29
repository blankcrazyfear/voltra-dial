/*
 * For the board's second chip, a plain ESP32 that this remote does not use. It comes with
 * Waveshare's Bluetooth speaker demo, which starts with the board and keeps its radio on,
 * running the battery down. This puts it into deep sleep for good instead.
 */
#include <Arduino.h>

#include "esp_sleep.h"

void setup()
{
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    esp_deep_sleep_start();   // never returns; only a reset or power-up starts it again
}

void loop() {}
