#pragma once

void battery_init();

/**
 * Take a reading and return the smoothed charge: 0..100 %, -1 on USB power (or with no
 * battery), -2 while still settling. Call about once a second.
 */
int battery_poll();
