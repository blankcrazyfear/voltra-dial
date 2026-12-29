#pragma once
#include <stdint.h>

/**
 * Backlight level by how long the knob has been idle. The knob ran for about two hours on
 * a charge with the backlight always full. No LVGL here, so it is unit-tested on the host.
 */
namespace power_save {

constexpr uint32_t DIM_AFTER_MS = 15 * 1000;
constexpr uint32_t OFF_AFTER_MS = 2 * 60 * 1000;
constexpr uint8_t FULL = 51;   // 20 %, unless set otherwise: easier on the eyes than 100 % while training
constexpr uint8_t DIM = 26;    // 10 %, whatever the brightness

/** Brightness in use, chosen in the knob's settings. */
constexpr int BRIGHTNESS_COUNT = 3;
constexpr uint8_t BRIGHTNESS_PCT[BRIGHTNESS_COUNT] = {100, 60, 20};
constexpr int BRIGHTNESS_DEFAULT = 2;
constexpr uint8_t level_of(int pct) { return (uint8_t)(pct * 255 / 100); }
static_assert(level_of(BRIGHTNESS_PCT[BRIGHTNESS_DEFAULT]) == FULL, "the default is what the screen starts at");

/** With weight loaded the screen only dims, so that it always shows it is loaded. */
inline uint8_t target(uint32_t idle_ms, bool loaded, uint8_t full = FULL)
{
    if (idle_ms < DIM_AFTER_MS) return full;
    if (idle_ms < OFF_AFTER_MS || loaded) return DIM;
    return 0;
}

/** Next level towards the target, called every 25 ms: up at once, down over about 0.6 s. */
inline uint8_t step(uint8_t level, uint8_t target, uint8_t full = FULL)
{
    const int by = full > DIM + 25 ? (full - DIM) / 25 : 1;
    return level - target <= by ? target : (uint8_t)(level - by);
}

}  // namespace power_save
