/*
 * fan_logic.c
 *
 * Hardware-independent fan speed logic for the BCA152 Smart Fan.
 * See fan_logic.h.
 */

#include "fan_logic.h"

#include <stddef.h>

bool fan_level_is_valid(int level)
{
    return fan_level_to_speed(level) != FAN_SPEED_INVALID;
}

fan_speed_t fan_level_to_speed(int level)
{
    switch (level) {
        case FAN_LEVEL_OFF:
            return FAN_SPEED_OFF;

        case FAN_LEVEL_LOW:
            return FAN_SPEED_LOW;

        case FAN_LEVEL_NORMAL:
            return FAN_SPEED_NORMAL;

        case FAN_LEVEL_HIGH:
            return FAN_SPEED_HIGH;

        default:
            return FAN_SPEED_INVALID;
    }
}

bool fan_compute_outputs(int level, fan_outputs_t *out)
{
    if (out == NULL) {
        return false;
    }

    fan_speed_t speed = fan_level_to_speed(level);

    if (speed == FAN_SPEED_INVALID) {
        return false;
    }

    /* Start with everything OFF, then switch on at most one channel. */

    out->relay_low    = RELAY_OFF_LEVEL;
    out->relay_normal = RELAY_OFF_LEVEL;
    out->relay_high   = RELAY_OFF_LEVEL;

    out->ind_low      = IND_OFF_LEVEL;
    out->ind_normal   = IND_OFF_LEVEL;
    out->ind_high     = IND_OFF_LEVEL;

    switch (speed) {
        case FAN_SPEED_LOW:
            out->relay_low = RELAY_ON_LEVEL;
            out->ind_low   = IND_ON_LEVEL;
            break;

        case FAN_SPEED_NORMAL:
            out->relay_normal = RELAY_ON_LEVEL;
            out->ind_normal   = IND_ON_LEVEL;
            break;

        case FAN_SPEED_HIGH:
            out->relay_high = RELAY_ON_LEVEL;
            out->ind_high   = IND_ON_LEVEL;
            break;

        default:
            /* FAN_SPEED_OFF: everything stays OFF. */
            break;
    }

    return true;
}

bool fan_needs_change(uint8_t applied_level, uint8_t requested_level)
{
    return applied_level != requested_level;
}

bool fan_needs_switch_delay(uint8_t applied_level, uint8_t requested_level)
{
    bool was_running =
        applied_level != FAN_LEVEL_OFF &&
        applied_level != FAN_LEVEL_UNKNOWN;

    bool will_run =
        requested_level != FAN_LEVEL_OFF &&
        fan_level_is_valid(requested_level);

    return was_running &&
           will_run &&
           applied_level != requested_level;
}
