/*
 * fan_logic.h
 *
 * Hardware-independent fan speed logic for the BCA152 Smart Fan.
 * This file uses no ESP-IDF or FreeRTOS headers, so the same code runs
 * on the ESP32 and in the PlatformIO native unit tests on a PC.
 */

#ifndef FAN_LOGIC_H
#define FAN_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

/* Power levels stored in Firebase at /fan/powerlevel */

#define FAN_LEVEL_OFF      0
#define FAN_LEVEL_LOW      33
#define FAN_LEVEL_NORMAL   66
#define FAN_LEVEL_HIGH     100

/* Marks the relay state as unknown (start-up), so the first
   request is always applied. */
#define FAN_LEVEL_UNKNOWN  0xFF

/* Relay module polarity: active LOW
   GPIO LOW  = relay ON
   GPIO HIGH = relay OFF */

#define RELAY_ON_LEVEL     0
#define RELAY_OFF_LEVEL    1

/* Indicator LED polarity: active HIGH */

#define IND_ON_LEVEL       1
#define IND_OFF_LEVEL      0

typedef enum {
    FAN_SPEED_OFF = 0,
    FAN_SPEED_LOW,
    FAN_SPEED_NORMAL,
    FAN_SPEED_HIGH,
    FAN_SPEED_INVALID
} fan_speed_t;

/* GPIO levels to write for one power level. */
typedef struct {
    int relay_low;      /* GPIO 18 */
    int relay_normal;   /* GPIO 19 */
    int relay_high;     /* GPIO 23 */
    int ind_low;        /* GPIO 21 */
    int ind_normal;     /* GPIO 22 */
    int ind_high;       /* GPIO 32 */
} fan_outputs_t;

/* True only for 0, 33, 66 and 100. */
bool fan_level_is_valid(int level);

/* Maps a power level to a speed. Invalid levels give FAN_SPEED_INVALID. */
fan_speed_t fan_level_to_speed(int level);

/* Fills *out with the GPIO levels for the given power level.
   Returns false (and leaves *out unchanged) for invalid levels. */
bool fan_compute_outputs(int level, fan_outputs_t *out);

/* True when the relays must be changed to reach the requested level. */
bool fan_needs_change(uint8_t applied_level, uint8_t requested_level);

/* True when the fan goes from one running speed directly to another
   running speed, so a pause is needed between releasing the old relay
   and energizing the new one. */
bool fan_needs_switch_delay(uint8_t applied_level, uint8_t requested_level);

#endif /* FAN_LOGIC_H */
