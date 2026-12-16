/*
 * Unit tests for src/fan_logic.c
 *
 * Run on the PC (no ESP32 needed):
 *     pio test -e native
 */

#include <unity.h>

#include "fan_logic.h"

void setUp(void) {}
void tearDown(void) {}

/* Counts how many relays would be energized (active LOW). */
static int relays_on(const fan_outputs_t *o)
{
    return (o->relay_low == RELAY_ON_LEVEL) +
           (o->relay_normal == RELAY_ON_LEVEL) +
           (o->relay_high == RELAY_ON_LEVEL);
}

/* Counts how many indicator LEDs would be lit (active HIGH). */
static int leds_on(const fan_outputs_t *o)
{
    return (o->ind_low == IND_ON_LEVEL) +
           (o->ind_normal == IND_ON_LEVEL) +
           (o->ind_high == IND_ON_LEVEL);
}

/* ---------- level validation ---------- */

static void test_valid_levels_are_accepted(void)
{
    TEST_ASSERT_TRUE(fan_level_is_valid(0));
    TEST_ASSERT_TRUE(fan_level_is_valid(33));
    TEST_ASSERT_TRUE(fan_level_is_valid(66));
    TEST_ASSERT_TRUE(fan_level_is_valid(100));
}

static void test_invalid_levels_are_rejected(void)
{
    TEST_ASSERT_FALSE(fan_level_is_valid(-1));
    TEST_ASSERT_FALSE(fan_level_is_valid(1));
    TEST_ASSERT_FALSE(fan_level_is_valid(50));
    TEST_ASSERT_FALSE(fan_level_is_valid(99));
    TEST_ASSERT_FALSE(fan_level_is_valid(101));
    TEST_ASSERT_FALSE(fan_level_is_valid(255));
}

static void test_level_to_speed_mapping(void)
{
    TEST_ASSERT_EQUAL(FAN_SPEED_OFF, fan_level_to_speed(0));
    TEST_ASSERT_EQUAL(FAN_SPEED_LOW, fan_level_to_speed(33));
    TEST_ASSERT_EQUAL(FAN_SPEED_NORMAL, fan_level_to_speed(66));
    TEST_ASSERT_EQUAL(FAN_SPEED_HIGH, fan_level_to_speed(100));
    TEST_ASSERT_EQUAL(FAN_SPEED_INVALID, fan_level_to_speed(42));
}

/* ---------- relay outputs (active LOW) ---------- */

static void test_off_turns_every_relay_off(void)
{
    fan_outputs_t o;

    TEST_ASSERT_TRUE(fan_compute_outputs(0, &o));

    /* Active LOW: OFF means all pins HIGH. This was the original bug. */
    TEST_ASSERT_EQUAL(1, o.relay_low);
    TEST_ASSERT_EQUAL(1, o.relay_normal);
    TEST_ASSERT_EQUAL(1, o.relay_high);
    TEST_ASSERT_EQUAL(0, relays_on(&o));
    TEST_ASSERT_EQUAL(0, leds_on(&o));
}

static void test_low_drives_only_gpio18_low(void)
{
    fan_outputs_t o;

    TEST_ASSERT_TRUE(fan_compute_outputs(33, &o));
    TEST_ASSERT_EQUAL(0, o.relay_low);
    TEST_ASSERT_EQUAL(1, o.relay_normal);
    TEST_ASSERT_EQUAL(1, o.relay_high);
    TEST_ASSERT_EQUAL(1, o.ind_low);
    TEST_ASSERT_EQUAL(0, o.ind_normal);
    TEST_ASSERT_EQUAL(0, o.ind_high);
}

static void test_normal_drives_only_gpio19_low(void)
{
    fan_outputs_t o;

    TEST_ASSERT_TRUE(fan_compute_outputs(66, &o));
    TEST_ASSERT_EQUAL(1, o.relay_low);
    TEST_ASSERT_EQUAL(0, o.relay_normal);
    TEST_ASSERT_EQUAL(1, o.relay_high);
    TEST_ASSERT_EQUAL(0, o.ind_low);
    TEST_ASSERT_EQUAL(1, o.ind_normal);
    TEST_ASSERT_EQUAL(0, o.ind_high);
}

static void test_high_drives_only_gpio23_low(void)
{
    fan_outputs_t o;

    TEST_ASSERT_TRUE(fan_compute_outputs(100, &o));
    TEST_ASSERT_EQUAL(1, o.relay_low);
    TEST_ASSERT_EQUAL(1, o.relay_normal);
    TEST_ASSERT_EQUAL(0, o.relay_high);
    TEST_ASSERT_EQUAL(0, o.ind_low);
    TEST_ASSERT_EQUAL(0, o.ind_normal);
    TEST_ASSERT_EQUAL(1, o.ind_high);
}

static void test_never_more_than_one_relay_on(void)
{
    for (int level = -5; level <= 260; level++) {
        fan_outputs_t o;

        if (fan_compute_outputs(level, &o)) {
            TEST_ASSERT_TRUE(relays_on(&o) <= 1);
            TEST_ASSERT_EQUAL(relays_on(&o), leds_on(&o));
        }
    }
}

static void test_invalid_level_leaves_outputs_unchanged(void)
{
    fan_outputs_t o = { 7, 7, 7, 7, 7, 7 };

    TEST_ASSERT_FALSE(fan_compute_outputs(50, &o));
    TEST_ASSERT_EQUAL(7, o.relay_low);
    TEST_ASSERT_EQUAL(7, o.relay_normal);
    TEST_ASSERT_EQUAL(7, o.relay_high);
    TEST_ASSERT_EQUAL(7, o.ind_low);
}

static void test_null_output_pointer_is_rejected(void)
{
    TEST_ASSERT_FALSE(fan_compute_outputs(33, NULL));
}

/* ---------- switching decisions ---------- */

static void test_same_level_needs_no_change(void)
{
    TEST_ASSERT_FALSE(fan_needs_change(33, 33));
    TEST_ASSERT_FALSE(fan_needs_change(0, 0));
    TEST_ASSERT_TRUE(fan_needs_change(33, 66));
}

static void test_first_call_after_boot_always_applies(void)
{
    TEST_ASSERT_TRUE(fan_needs_change(FAN_LEVEL_UNKNOWN, 0));
    TEST_ASSERT_FALSE(fan_needs_switch_delay(FAN_LEVEL_UNKNOWN, 33));
}

static void test_delay_only_between_two_running_speeds(void)
{
    TEST_ASSERT_TRUE(fan_needs_switch_delay(33, 66));
    TEST_ASSERT_TRUE(fan_needs_switch_delay(100, 33));

    TEST_ASSERT_FALSE(fan_needs_switch_delay(0, 33));   /* starting   */
    TEST_ASSERT_FALSE(fan_needs_switch_delay(66, 0));   /* stopping   */
    TEST_ASSERT_FALSE(fan_needs_switch_delay(66, 66));  /* no change  */
    TEST_ASSERT_FALSE(fan_needs_switch_delay(33, 50));  /* invalid    */
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    UNITY_BEGIN();

    RUN_TEST(test_valid_levels_are_accepted);
    RUN_TEST(test_invalid_levels_are_rejected);
    RUN_TEST(test_level_to_speed_mapping);
    RUN_TEST(test_off_turns_every_relay_off);
    RUN_TEST(test_low_drives_only_gpio18_low);
    RUN_TEST(test_normal_drives_only_gpio19_low);
    RUN_TEST(test_high_drives_only_gpio23_low);
    RUN_TEST(test_never_more_than_one_relay_on);
    RUN_TEST(test_invalid_level_leaves_outputs_unchanged);
    RUN_TEST(test_null_output_pointer_is_rejected);
    RUN_TEST(test_same_level_needs_no_change);
    RUN_TEST(test_first_call_after_boot_always_applies);
    RUN_TEST(test_delay_only_between_two_running_speeds);

    return UNITY_END();
}
