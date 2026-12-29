#pragma once
#include <math.h>
#include <stdint.h>

#include "ui/workout_mode.h"

/**
 * When the knob shows its start screen (the Voltra's name, battery and Bluetooth link) and
 * when the exercise, and the choice of a mode there. No LVGL here, so it is unit-tested on the host.
 */
namespace start_screen {

/**
 * An exercise is open: the Voltra is connected and a workout mode was chosen on it. The
 * Voltra reports mode 0 in its own menu, also between two modes; -1 is not read yet.
 * Weight that is on can always be reached, to unload it.
 */
constexpr bool exercise_open(bool ready, int workout_state, bool loaded)
{
    return ready && (workout_state > 0 || (workout_state == 0 && loaded));
}

enum class Level { Low, Mid, High };
/** Colour band of the Voltra's battery ring. */
constexpr Level battery_level(int pct) { return pct < 10 ? Level::Low : pct < 25 ? Level::Mid : Level::High; }

/**
 * The modes to choose from, in a ring clockwise from the top in the order of the app's list.
 * Custom Curves is left out. Then the knob's own settings, and last the way out of the open
 * mode, to the Voltra's menu.
 */
constexpr int MENU = 0, KNOB_SETTINGS = -2;   // -2: no state of the Voltra
constexpr int PICKS[] = {workout_mode::WEIGHT, workout_mode::BAND, workout_mode::ISOKINETIC, workout_mode::DAMPER,
                         workout_mode::ISOMETRIC, workout_mode::ROWING, workout_mode::SLED, KNOB_SETTINGS, MENU};
constexpr int PICK_MAX = sizeof(PICKS) / sizeof(PICKS[0]);
/** How many are offered: the menu only while a mode is open. */
constexpr int pick_count(int open) { return open > 0 ? PICK_MAX : PICK_MAX - 1; }
/** The one to start from: the open mode, else the first. */
inline int pick_start(int open)
{
    for (int i = 0; i < PICK_MAX - 1; i++)
        if (PICKS[i] == open) return i;
    return 0;
}
/** Turn the knob: round and round. */
constexpr int pick_turn(int i, int delta, int count) { return ((i + delta) % count + count) % count; }
/**
 * The arrows at the sides that say the ring can be turned: how far they are turned, in degrees
 * clockwise, t ms into a cycle. Once right, once left, then still until the next cycle.
 */
constexpr uint32_t SWING_MS = 2000, SWING_CYCLE_MS = 4000;
constexpr float SWING_DEG = 16;
inline float swing(uint32_t t)
{
    if (t >= SWING_MS) return 0;
    const float u = (float)M_PI * t / SWING_MS;
    return SWING_DEG * sinf(2 * u) * sinf(u);   // the second sine eases it in and out
}
/** The Voltra shows what was asked for. A state of -1 is not read yet. */
constexpr bool pick_open(int asked, int state) { return asked == state; }

}  // namespace start_screen
