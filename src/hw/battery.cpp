#include "battery.h"

#include <Arduino.h>

#include "battery_filter.h"
#include "board_pins.h"

void battery_init()
{
    analogReadResolution(12);
    // Arduino 3.x only accepts a per-pin attenuation once the channel exists, so
    // take a throwaway reading first. Without this it logs
    // "Pin is not configured as analog channel" and keeps the default attenuation.
    (void)analogRead(PIN_BAT_ADC);
    analogSetPinAttenuation(PIN_BAT_ADC, ADC_11db);
}

int battery_poll()
{
    static battery::Filter filter;
    constexpr int SAMPLES = 32;   // ~2 ms
    uint32_t acc = 0;
    for (int i = 0; i < SAMPLES; i++) acc += analogReadMilliVolts(PIN_BAT_ADC);
    return filter.update((int)(acc * 2 / SAMPLES));   // 10k/10k divider
}
