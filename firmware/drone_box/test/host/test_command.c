// Host unit tests for the `command` component.
//
// These run on the development machine, not the ESP32-S3. They cover the parts
// of the firmware that can be got wrong by reasoning rather than by wiring:
// the parse table, the stall-floor clamp, the LEDC full-scale correction and
// limit-switch latch. Test IDs match the table in README.md.

#include <string.h>

#include "command.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

// ---------------------------------------------------------------------------
// U01-U04: command_parse
// ---------------------------------------------------------------------------

static void assert_cmd(uint8_t c, cmd_kind_t kind, int value)
{
    const command_t cmd = command_parse(c);
    TEST_ASSERT_EQUAL_INT(kind, cmd.kind);
    TEST_ASSERT_EQUAL_INT(value, cmd.value);
}

static void test_parse_directions(void)
{
    assert_cmd('e', CMD_DIRECTION, 'e');
    assert_cmd('r', CMD_DIRECTION, 'r');
    assert_cmd('s', CMD_DIRECTION, 's');
}

static void test_parse_modes(void)
{
    assert_cmd('d', CMD_DECAY_TOGGLE,  0);
    assert_cmd('A', CMD_RAW_HOLD,     'A');
    assert_cmd('B', CMD_RAW_HOLD,     'B');
    assert_cmd('c', CMD_STEPPER,      'c');  // stepper on, clockwise
    assert_cmd('w', CMD_STEPPER,      'w');  // stepper on, counter-clockwise
    assert_cmd('f', CMD_STEPPER,      'f');  // stepper off
    assert_cmd('K', CMD_REVEAL_KEY,    0);   // serial-only bench affordance
    assert_cmd('W', CMD_PROVISION,     0);   // serial-only, interactive
    assert_cmd('X', CMD_FORGET_WIFI,   0);
    assert_cmd('P', CMD_PAIR,          0);   // serial-only: opens the BLE window
}

static void test_parse_digits(void)
{
    // '0' means full speed, not zero -- inherited from the Arduino sketch.
    assert_cmd('0', CMD_SPEED, 100);
    assert_cmd('1', CMD_SPEED,  10);
    assert_cmd('5', CMD_SPEED,  50);
    assert_cmd('9', CMD_SPEED,  90);
}

static void test_parse_ignores_noise(void)
{
    assert_cmd('\r', CMD_IGNORE, 0);        // line endings must not act
    assert_cmd('\n', CMD_IGNORE, 0);
    assert_cmd(' ',  CMD_IGNORE, 0);
    assert_cmd('z',  CMD_IGNORE, 0);
    assert_cmd('o',  CMD_IGNORE, 0);        // 'o' is not stepper-on: see command.c
    assert_cmd('n',  CMD_IGNORE, 0);        // 'n'/'m' were rejected as neighbours
    assert_cmd('m',  CMD_IGNORE, 0);
    assert_cmd('E',  CMD_IGNORE, 0);        // case matters: 'E' is not 'e'
    assert_cmd(0x00, CMD_IGNORE, 0);
    // The position commands are gone: extend, retract and stop only (spec 002).
    assert_cmd('h',  CMD_IGNORE, 0);
    assert_cmd('t',  CMD_IGNORE, 0);
    assert_cmd('+',  CMD_IGNORE, 0);
    assert_cmd('-',  CMD_IGNORE, 0);
    assert_cmd('p',  CMD_IGNORE, 0);
    assert_cmd(0xFF, CMD_IGNORE, 0);
}

// ---------------------------------------------------------------------------
// U17-U19: the interlock predicates
//
// The actuator and the stepper share one mechanism and one supply, so the
// firmware allows exactly one of them to be energised. These decide which side
// a command falls on, and `controller` enforces the rule using them -- so this
// is the one place the rule itself can be checked without a board.
// ---------------------------------------------------------------------------

static bool energises_actuator(uint8_t c)
{
    return command_energises_actuator(command_parse(c));
}

static bool energises_stepper(uint8_t c)
{
    return command_energises_stepper(command_parse(c));
}

static void test_actuator_commands_are_recognised(void)
{
    TEST_ASSERT_TRUE(energises_actuator('e'));      // jog extend
    TEST_ASSERT_TRUE(energises_actuator('r'));      // jog retract
    TEST_ASSERT_TRUE(energises_actuator('A'));      // raw hold drives a pin
    TEST_ASSERT_TRUE(energises_actuator('B'));
}

static void test_stop_and_queries_are_never_blocked(void)
{
    // The whole point of the predicate: stop must pass the interlock gate, or
    // a running stepper would make the actuator's own STOP unreachable.
    TEST_ASSERT_FALSE(energises_actuator('s'));
    TEST_ASSERT_FALSE(energises_actuator('d'));     // decay toggle, no drive
    TEST_ASSERT_FALSE(energises_actuator('5'));     // speed only
    TEST_ASSERT_FALSE(energises_actuator('0'));
    TEST_ASSERT_FALSE(energises_actuator('K'));     // not about the motor at all
    TEST_ASSERT_FALSE(energises_actuator('W'));
    TEST_ASSERT_FALSE(energises_actuator('\r'));    // CMD_IGNORE
}

static void test_the_two_sides_never_overlap(void)
{
    // Both directions are on the stepper's side and no command is on both --
    // if one ever were, the interlock would deadlock itself, refusing a
    // command because of the state it would itself create.
    TEST_ASSERT_TRUE(energises_stepper('c'));       // clockwise
    TEST_ASSERT_TRUE(energises_stepper('w'));       // counter-clockwise
    TEST_ASSERT_FALSE(energises_stepper('f'));      // off: always allowed
    TEST_ASSERT_FALSE(energises_actuator('c'));
    TEST_ASSERT_FALSE(energises_actuator('w'));
    TEST_ASSERT_FALSE(energises_actuator('f'));

    for (int c = 0; c < 256; c++) {
        const command_t cmd = command_parse((uint8_t)c);
        TEST_ASSERT_FALSE(command_energises_actuator(cmd) &&
                          command_energises_stepper(cmd));
    }
}

// ---------------------------------------------------------------------------
// U05-U07: the stall-floor clamp
// ---------------------------------------------------------------------------

static void test_speed_clamp_raises_weak_speeds(void)
{
    TEST_ASSERT_EQUAL_INT(SPEED_MIN_PCT, speed_clamp(10));
    TEST_ASSERT_EQUAL_INT(SPEED_MIN_PCT, speed_clamp(30));
    TEST_ASSERT_EQUAL_INT(SPEED_MIN_PCT, speed_clamp(0));
    TEST_ASSERT_EQUAL_INT(SPEED_MIN_PCT, speed_clamp(-5));
}

static void test_speed_clamp_passes_usable_speeds(void)
{
    TEST_ASSERT_EQUAL_INT(50,  speed_clamp(50));    // exactly at the floor
    TEST_ASSERT_EQUAL_INT(70,  speed_clamp(70));
    TEST_ASSERT_EQUAL_INT(100, speed_clamp(100));
    TEST_ASSERT_EQUAL_INT(100, speed_clamp(150));   // and caps the top
}

static void test_speed_is_clamped_reports_accurately(void)
{
    TEST_ASSERT_TRUE(speed_is_clamped(10));
    TEST_ASSERT_TRUE(speed_is_clamped(49));
    TEST_ASSERT_FALSE(speed_is_clamped(50));
    TEST_ASSERT_FALSE(speed_is_clamped(100));
    TEST_ASSERT_TRUE(speed_is_clamped(101));
}

// ---------------------------------------------------------------------------
// U08-U10: duty conversion -- the regression tests that matter most
// ---------------------------------------------------------------------------

static void test_full_speed_is_full_scale_not_255(void)
{
    // THE bug that cost an afternoon: LEDC's 8-bit duty range is 0..256.
    // 255 is 99.6% and the ZK-5AD's forward input ignores it. Only 256 holds
    // the pin solidly high. Arduino's ledcWrite() applies the same correction.
    TEST_ASSERT_EQUAL_UINT32(256, speed_to_duty(100));
    TEST_ASSERT_EQUAL_UINT32(DUTY_FULL_SCALE, speed_to_duty(100));
    TEST_ASSERT_NOT_EQUAL_UINT32(255, speed_to_duty(100));
}

static void test_duty_matches_arduino_map(void)
{
    // Integer truncation is intentional: it matches Arduino's map().
    TEST_ASSERT_EQUAL_UINT32(127, speed_to_duty(50));
    TEST_ASSERT_EQUAL_UINT32(153, speed_to_duty(60));
    TEST_ASSERT_EQUAL_UINT32(178, speed_to_duty(70));
    TEST_ASSERT_EQUAL_UINT32(204, speed_to_duty(80));
    TEST_ASSERT_EQUAL_UINT32(229, speed_to_duty(90));
}

static void test_duty_applies_the_clamp(void)
{
    // A weak speed must come out as the floor's duty, never a stalling one.
    TEST_ASSERT_EQUAL_UINT32(speed_to_duty(SPEED_MIN_PCT), speed_to_duty(10));
    TEST_ASSERT_EQUAL_UINT32(speed_to_duty(SPEED_MIN_PCT), speed_to_duty(0));
}

static void test_duty_never_exceeds_full_scale(void)
{
    for (int pct = -20; pct <= 150; pct++) {
        const uint32_t d = speed_to_duty(pct);
        TEST_ASSERT_LESS_OR_EQUAL_UINT32(DUTY_FULL_SCALE, d);
        TEST_ASSERT_GREATER_THAN_UINT32(0, d);   // never a silent zero
    }
}

// ---------------------------------------------------------------------------
// U14-U16: URL decoding -- regression for the Step + button
// ---------------------------------------------------------------------------

static void decode_equals(const char *in, const char *expect)
{
    char out[32];
    const size_t n = command_url_decode(in, out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING(expect, out);
    TEST_ASSERT_EQUAL_size_t(strlen(expect), n);
}

static void test_decode_plus_reaches_the_parser(void)
{
    // THE bug: the web UI sends '+' as %2B, ESP-IDF does not decode it, and
    // the handler saw '%'. Every other button worked because e/r/s/h/t and
    // digits are unreserved and never get encoded.
    char out[8];
    command_url_decode("%2B", out, sizeof(out));
    TEST_ASSERT_EQUAL_CHAR('+', out[0]);
}

static void test_decode_handles_ordinary_values(void)
{
    decode_equals("e", "e");
    decode_equals("-", "-");                // unreserved: passes through
    decode_equals("%2D", "-");              // but also survives being encoded
    decode_equals("%41%42", "AB");
    decode_equals("a%2bb", "a+b");          // lowercase hex digits
    decode_equals("", "");
}

static void test_decode_is_robust_to_junk(void)
{
    decode_equals("+", " ");                // form encoding: '+' means space
    decode_equals("%", "%");                // truncated escape, passed through
    decode_equals("%A", "%A");              // one digit only
    decode_equals("%ZZ", "%ZZ");            // not hex at all

    // Must not overrun a short buffer.
    char small[4];
    const size_t n = command_url_decode("%41%42%43%44%45", small, sizeof(small));
    TEST_ASSERT_EQUAL_size_t(3, n);
    TEST_ASSERT_EQUAL_STRING("ABC", small);

    char none[1];
    TEST_ASSERT_EQUAL_size_t(0, command_url_decode("abc", none, 0));
}

// ---------------------------------------------------------------------------
// U20-U26: limit switches -- LimitSwitchMotor.ino parity and the latch (spec 002)
// ---------------------------------------------------------------------------

static motion_t motion_of(uint8_t c)
{
    return command_motion(command_parse(c));
}

static void test_motion_per_command(void)
{
    TEST_ASSERT_EQUAL_INT(MOTION_ACTUATOR_A,  motion_of('e'));
    TEST_ASSERT_EQUAL_INT(MOTION_ACTUATOR_B,  motion_of('r'));
    TEST_ASSERT_EQUAL_INT(MOTION_ACTUATOR_A,  motion_of('A'));
    TEST_ASSERT_EQUAL_INT(MOTION_ACTUATOR_B,  motion_of('B'));
    TEST_ASSERT_EQUAL_INT(MOTION_STEPPER_CW,  motion_of('c'));
    TEST_ASSERT_EQUAL_INT(MOTION_STEPPER_CCW, motion_of('w'));
    TEST_ASSERT_EQUAL_INT(MOTION_NONE, motion_of('s'));    // stop is never a motion
    TEST_ASSERT_EQUAL_INT(MOTION_NONE, motion_of('f'));
    TEST_ASSERT_EQUAL_INT(MOTION_NONE, motion_of('7'));    // speed key
    TEST_ASSERT_EQUAL_INT(MOTION_NONE, motion_of('d'));
}

static void test_motion_from_duties(void)
{
    TEST_ASSERT_EQUAL_INT(MOTION_ACTUATOR_A, actuator_motion_from_duties(256, 0));
    TEST_ASSERT_EQUAL_INT(MOTION_ACTUATOR_A, actuator_motion_from_duties(256, 127)); // fast decay
    TEST_ASSERT_EQUAL_INT(MOTION_ACTUATOR_B, actuator_motion_from_duties(0, 256));   // raw B
    TEST_ASSERT_EQUAL_INT(MOTION_NONE,       actuator_motion_from_duties(0, 0));
    TEST_ASSERT_EQUAL_INT(MOTION_NONE,       actuator_motion_from_duties(256, 256)); // brake
}

static void test_guard_follows_the_pin(void)
{
    TEST_ASSERT_EQUAL_INT(MOTION_ACTUATOR_A, limit_guarded_actuator_motion(4, 4, 5));
    TEST_ASSERT_EQUAL_INT(MOTION_ACTUATOR_B, limit_guarded_actuator_motion(4, 5, 4));
    TEST_ASSERT_EQUAL_INT(MOTION_NONE,       limit_guarded_actuator_motion(9, 5, 4));
    TEST_ASSERT_EQUAL_INT(MOTION_NONE,       limit_guarded_actuator_motion(4, 4, 4));
}

// In the sketch the GPIO9 switch stops PWM_DOWN, GPIO4. With this board's pins
// that is input B: 'r' and raw 'B'. 'e' backs off the switch and is never blocked.
static void test_board_switch_guards_the_gpio4_drive(void)
{
    const motion_t guarded = limit_guarded_actuator_motion(BOARD_LIMIT_ACTUATOR_GUARDS_PIN,
                                                           BOARD_ACTUATOR_PIN_A,
                                                           BOARD_ACTUATOR_PIN_B);
    TEST_ASSERT_EQUAL_INT(4, BOARD_LIMIT_ACTUATOR_GUARDS_PIN);
    TEST_ASSERT_EQUAL_INT(guarded, motion_of('r'));
    TEST_ASSERT_EQUAL_INT(guarded, motion_of('B'));
    TEST_ASSERT_NOT_EQUAL(guarded, motion_of('e'));
    TEST_ASSERT_NOT_EQUAL(guarded, motion_of('A'));
    TEST_ASSERT_EQUAL_INT(9,  BOARD_LIMIT_ACTUATOR_PIN);       // the sketch's LIMIT_PIN
    TEST_ASSERT_EQUAL_INT(10, BOARD_LIMIT_STEPPER_CCW_PIN);    // STEPPER_FWD_LIMIT_PIN
    TEST_ASSERT_EQUAL_INT(11, BOARD_LIMIT_STEPPER_CW_PIN);     // STEPPER_BWD_LIMIT_PIN
}

static void test_pressed_switch_blocks_only_its_motion(void)
{
    limit_latch_t l = {0};
    TEST_ASSERT_FALSE(limit_allows(&l, MOTION_ACTUATOR_B, true));
    TEST_ASSERT_TRUE(limit_allows(&l, MOTION_ACTUATOR_B, false));
    TEST_ASSERT_TRUE(limit_allows(&l, MOTION_NONE, true));          // stop always passes
}

// THE regression for "it must not go further even if the user forces it".
// The old rule blocked only while the switch read pressed, so once the
// mechanism eased off the switch the same key drove it further.
static void test_trip_stays_blocked_after_the_switch_releases(void)
{
    limit_latch_t l = {0};
    limit_latch_trip(&l, MOTION_ACTUATOR_B);
    for (int attempt = 0; attempt < 50; attempt++) {                // insisting changes nothing
        TEST_ASSERT_FALSE(limit_allows(&l, MOTION_ACTUATOR_B, false));
    }
    limit_latch_started(&l, MOTION_ACTUATOR_B);                     // same way: no release
    limit_latch_started(&l, MOTION_STEPPER_CW);                     // other motor: no release
    limit_latch_started(&l, MOTION_NONE);                           // stop: no release
    TEST_ASSERT_FALSE(limit_allows(&l, MOTION_ACTUATOR_B, false));
    TEST_ASSERT_TRUE(limit_allows(&l, MOTION_ACTUATOR_A, false));   // the way off is open
    TEST_ASSERT_TRUE(limit_allows(&l, MOTION_STEPPER_CCW, false));  // other switches untouched
}

static void test_moving_the_other_way_releases_the_trip(void)
{
    limit_latch_t l = {0};
    limit_latch_trip(&l, MOTION_ACTUATOR_B);
    limit_latch_trip(&l, MOTION_STEPPER_CCW);
    limit_latch_started(&l, MOTION_ACTUATOR_A);
    TEST_ASSERT_TRUE(limit_allows(&l, MOTION_ACTUATOR_B, false));
    TEST_ASSERT_FALSE(limit_allows(&l, MOTION_STEPPER_CCW, false)); // still its own
    limit_latch_started(&l, MOTION_STEPPER_CW);
    TEST_ASSERT_TRUE(limit_allows(&l, MOTION_STEPPER_CCW, false));
    TEST_ASSERT_FALSE(limit_allows(&l, MOTION_STEPPER_CCW, true));  // but not while pressed
}

// ---------------------------------------------------------------------------
// U27-U28: roof-up auto-stop timer (spec 003)
// ---------------------------------------------------------------------------

static void test_roof_up_timeout_scales_with_speed(void)
{
    TEST_ASSERT_EQUAL_UINT32(12000, roof_up_timeout_ms(10000, 100, 20));
    TEST_ASSERT_EQUAL_UINT32(24000, roof_up_timeout_ms(10000, 50, 20));   // half speed, twice as long
    TEST_ASSERT_EQUAL_UINT32(24000, roof_up_timeout_ms(10000, 10, 20));   // clamped up to the floor
    TEST_ASSERT_EQUAL_UINT32(10000, roof_up_timeout_ms(10000, 100, 0));
    TEST_ASSERT_EQUAL_UINT32(10000, roof_up_timeout_ms(10000, 100, -5));  // a margin never shortens it
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, roof_up_timeout_ms(UINT32_MAX, 50, 20));
    // Never shorter than the stroke at any usable speed.
    for (int pct = 0; pct <= 100; pct++) {
        TEST_ASSERT_GREATER_OR_EQUAL_UINT32(10000, roof_up_timeout_ms(10000, pct, 20));
    }
}

// The timer belongs on the end with no GPIO switch: the opposite of the GPIO9
// guard, by pin. On this board that is 'e' and raw 'A', never 'r' or 'B'.
static void test_roof_up_timer_is_on_the_unswitched_end(void)
{
    const motion_t timed = motion_opposite(
        limit_guarded_actuator_motion(BOARD_LIMIT_ACTUATOR_GUARDS_PIN,
                                      BOARD_ACTUATOR_PIN_A, BOARD_ACTUATOR_PIN_B));
    TEST_ASSERT_EQUAL_INT(motion_of('e'), timed);
    TEST_ASSERT_EQUAL_INT(motion_of('A'), timed);
    TEST_ASSERT_NOT_EQUAL(motion_of('r'), timed);
    TEST_ASSERT_NOT_EQUAL(motion_of('B'), timed);
}

// ---------------------------------------------------------------------------
// U29-U34: roof-up from current (spec 004)
// ---------------------------------------------------------------------------

static const roof_up_params_t P = {
    .blank_ms = 500, .run_ma = 600, .stop_ma = 250, .settle_ms = 300, .fault_mv = 2000,
};

// Feed `n` readings of `ma`, 32 ms apart; return the last event.
static roof_up_event_t feed_n(roof_up_detector_t *d, int n, uint32_t ma)
{
    roof_up_event_t e = ROOF_UP_NONE;
    for (int i = 0; i < n; i++) {
        e = roof_up_detector_feed(d, 32, ma, ma * 680 / 8500, &P);
    }
    return e;
}

static void test_is_voltage_to_motor_current(void)
{
    TEST_ASSERT_EQUAL_UINT32(1000,  is_mv_to_motor_ma(80, 680, 8500));    // 1 A -> 80 mV
    TEST_ASSERT_EQUAL_UINT32(12500, is_mv_to_motor_ma(1000, 680, 8500));
    TEST_ASSERT_EQUAL_UINT32(0,     is_mv_to_motor_ma(0, 680, 8500));
    TEST_ASSERT_EQUAL_UINT32(0,     is_mv_to_motor_ma(500, 0, 8500));     // no divide by zero
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, is_mv_to_motor_ma(UINT32_MAX, 1, 8500));
}

// The roof reaches the top: running current, then it collapses and stays low.
static void test_current_drop_after_running_is_roof_up(void)
{
    roof_up_detector_t d; roof_up_detector_reset(&d);
    TEST_ASSERT_EQUAL_INT(ROOF_UP_NONE,    feed_n(&d, 40, 2000));   // ~1.3 s running at 2 A
    TEST_ASSERT_EQUAL_INT(ROOF_UP_NONE,    feed_n(&d, 9, 20));      // 288 ms low: not yet
    TEST_ASSERT_EQUAL_INT(ROOF_UP_REACHED, feed_n(&d, 1, 20));      // 320 ms low: up
}

// THE false-stop guard: a loose IS wire reads 0 from the start. Never "up".
static void test_no_running_current_never_claims_roof_up(void)
{
    roof_up_detector_t d; roof_up_detector_reset(&d);
    TEST_ASSERT_EQUAL_INT(ROOF_UP_NONE, feed_n(&d, 500, 0));        // 16 s of nothing
}

static void test_blanking_ignores_low_start(void)
{
    roof_up_detector_t d; roof_up_detector_reset(&d);
    feed_n(&d, 1, 3000);                                            // inrush, inside blanking
    TEST_ASSERT_EQUAL_INT(ROOF_UP_NONE, feed_n(&d, 14, 20));        // low, but all inside 500 ms
    TEST_ASSERT_EQUAL_INT(ROOF_UP_NONE, feed_n(&d, 9, 20));         // settle starts after blanking
    TEST_ASSERT_EQUAL_INT(ROOF_UP_REACHED, feed_n(&d, 1, 20));
}

static void test_short_dip_or_mid_current_is_not_roof_up(void)
{
    roof_up_detector_t d; roof_up_detector_reset(&d);
    feed_n(&d, 40, 2000);
    feed_n(&d, 5, 20);                                              // 160 ms dip
    TEST_ASSERT_EQUAL_INT(ROOF_UP_NONE, feed_n(&d, 1, 2000));       // back up: settle restarts
    TEST_ASSERT_EQUAL_INT(ROOF_UP_NONE, feed_n(&d, 9, 20));
    TEST_ASSERT_EQUAL_INT(ROOF_UP_NONE, feed_n(&d, 100, 400));      // between thresholds: never
}

static void test_fault_level_is_a_fault_at_any_time(void)
{
    roof_up_detector_t d; roof_up_detector_reset(&d);
    TEST_ASSERT_EQUAL_INT(ROOF_UP_FAULT, roof_up_detector_feed(&d, 32, 0, 2500, &P));
    TEST_ASSERT_EQUAL_INT(ROOF_UP_NONE,  roof_up_detector_feed(&d, 32, 0, 1999, &P));
}

// U35 (spec 005): the key read is one-shot per long read. At MTU 23 the
// 32-byte key is a Read plus a Read Blob; the blob must not be refused.
static void test_pairing_key_read_survives_a_read_blob(void)
{
    TEST_ASSERT_EQUAL_INT(BLE_PAIR_HANDOVER, ble_pairing_read(0, true, false));
    // The handover closed the window; the same connection continues.
    TEST_ASSERT_EQUAL_INT(BLE_PAIR_CONTINUE, ble_pairing_read(22, false, true));
    // Nobody else gets it: not a fresh read, not a blob on another connection.
    TEST_ASSERT_EQUAL_INT(BLE_PAIR_REFUSE, ble_pairing_read(0, false, true));
    TEST_ASSERT_EQUAL_INT(BLE_PAIR_REFUSE, ble_pairing_read(22, false, false));
    TEST_ASSERT_EQUAL_INT(BLE_PAIR_REFUSE, ble_pairing_read(22, true, false));
}

// U36 (spec 005): one status read is one moment. And the app's heartbeat
// byte, 0x00, is still a command the controller ignores.
static void test_status_long_read_serves_one_snapshot(void)
{
    TEST_ASSERT_TRUE(ble_status_render_fresh(0, true));      // each new read renders
    TEST_ASSERT_TRUE(ble_status_render_fresh(0, false));
    TEST_ASSERT_FALSE(ble_status_render_fresh(255, true));   // its blobs do not
    TEST_ASSERT_TRUE(ble_status_render_fresh(255, false));   // nothing kept: render
    TEST_ASSERT_EQUAL_INT(CMD_IGNORE, command_parse(0x00).kind);
}

// U37 (spec 005 G8, spec 006 FR-3): a phone asking to pair again on a link
// already encrypted with its bond keeps the bond, window or not. One that
// forgot the dock gets a new bond only through the pairing window.
static void test_repeat_pairing_keeps_a_bond_in_use(void)
{
    TEST_ASSERT_EQUAL_INT(BLE_REPAIR_KEEP,    ble_repeat_pairing(true, false));
    TEST_ASSERT_EQUAL_INT(BLE_REPAIR_KEEP,    ble_repeat_pairing(true, true));
    TEST_ASSERT_EQUAL_INT(BLE_REPAIR_REFUSE,  ble_repeat_pairing(false, false));
    TEST_ASSERT_EQUAL_INT(BLE_REPAIR_REPLACE, ble_repeat_pairing(false, true));
}

// U38 (spec 006 FR-4): an idle link is dropped at the limit, never while the
// pairing window is open.
static void test_idle_link_is_dropped_outside_the_window(void)
{
    TEST_ASSERT_FALSE(ble_idle_drop(9999, 10000, false));
    TEST_ASSERT_TRUE(ble_idle_drop(10000, 10000, false));
    TEST_ASSERT_TRUE(ble_idle_drop(60000, 10000, false));
    TEST_ASSERT_FALSE(ble_idle_drop(60000, 10000, true));
}

// U39 (spec 006 FR-5): key rotation needs a second 'N' inside the window.
static void test_key_rotation_needs_a_second_press_in_time(void)
{
    TEST_ASSERT_FALSE(key_rotation_confirmed(1000, -1, 5000));    // first press
    TEST_ASSERT_TRUE(key_rotation_confirmed(3000, 1000, 5000));
    TEST_ASSERT_TRUE(key_rotation_confirmed(6000, 1000, 5000));   // at the edge
    TEST_ASSERT_FALSE(key_rotation_confirmed(6001, 1000, 5000));  // too late
    TEST_ASSERT_EQUAL_INT(CMD_ROTATE_KEY, command_parse('N').kind);
    TEST_ASSERT_EQUAL_INT(CMD_IGNORE, command_parse('n').kind);   // case matters
}

// U40 (spec 007 FR-1..FR-3): the stepper only with the roof up; closing only
// with the stepper parked. Every motion against every combination.
static void test_open_close_interlock(void)
{
    const motion_t closing = MOTION_ACTUATOR_B;     // the GPIO9-guarded drive today
    const motion_t opening = MOTION_ACTUATOR_A;
    for (int up = 0; up <= 1; up++) {
        for (int parked = 0; parked <= 1; parked++) {
            // Opening, stop, speed and 'f' are never held back.
            TEST_ASSERT_EQUAL_INT(INTERLOCK_ALLOW, open_close_interlock(opening, closing, up, parked));
            TEST_ASSERT_EQUAL_INT(INTERLOCK_ALLOW, open_close_interlock(MOTION_NONE, closing, up, parked));
            // The stepper: by the roof alone, either direction, parked or not.
            const interlock_t turn = up ? INTERLOCK_ALLOW : INTERLOCK_ROOF_NOT_UP;
            TEST_ASSERT_EQUAL_INT(turn, open_close_interlock(MOTION_STEPPER_CW, closing, up, parked));
            TEST_ASSERT_EQUAL_INT(turn, open_close_interlock(MOTION_STEPPER_CCW, closing, up, parked));
            // Closing: by the park switch alone, wherever the roof is.
            const interlock_t close = parked ? INTERLOCK_ALLOW : INTERLOCK_STEPPER_NOT_PARKED;
            TEST_ASSERT_EQUAL_INT(close, open_close_interlock(closing, closing, up, parked));
        }
    }
    // The rule follows the closing motion, not a key: swap the actuator pins
    // and 'e' becomes the closing drive.
    TEST_ASSERT_EQUAL_INT(INTERLOCK_STEPPER_NOT_PARKED,
                          open_close_interlock(MOTION_ACTUATOR_A, MOTION_ACTUATOR_A, true, false));
    TEST_ASSERT_EQUAL_INT(INTERLOCK_ALLOW,
                          open_close_interlock(MOTION_ACTUATOR_B, MOTION_ACTUATOR_A, true, false));
    // Raw 'B' is the same motion as 'r', so it is held back the same way.
    TEST_ASSERT_EQUAL_INT(command_motion(command_parse('r')), command_motion(command_parse('B')));
}

// U41 (spec 007 FR-6): roof-up comes back after a reboot, unless the roof is
// plainly at the bottom.
static void test_roof_up_is_restored_unless_the_roof_is_down(void)
{
    TEST_ASSERT_TRUE(roof_up_restore(true, false));
    TEST_ASSERT_FALSE(roof_up_restore(true, true));     // stale: GPIO9 pressed
    TEST_ASSERT_FALSE(roof_up_restore(false, false));
    TEST_ASSERT_FALSE(roof_up_restore(false, true));
}

// U42: a switch edge counts only if the switch then stays pressed. Bench
// 2026-12-15: `w` stopped at once, GPIO10 untouched, the pin released after.
static void test_a_switch_edge_counts_only_if_it_stays_pressed(void)
{
    const bool spike[]   = {true, false, false, false, false};
    const bool late[]    = {true, true, true, true, false};
    const bool pressed[] = {true, true, true, true, true};
    TEST_ASSERT_FALSE(limit_press_confirmed(spike, 5));
    TEST_ASSERT_FALSE(limit_press_confirmed(late, 5));
    TEST_ASSERT_TRUE(limit_press_confirmed(pressed, 5));
    TEST_ASSERT_FALSE(limit_press_confirmed(pressed, 0));
}

// ---------------------------------------------------------------------------
// U43-U46: pinch / obstruction stop (spec 008)
// ---------------------------------------------------------------------------

static const pinch_params_t PINCH = {
    .blank_ms = 300, .inrush_ma = 4000, .trip_ma = 1200, .hold_ms = 100,
};

// Feed `frames` readings of `ma`, 32 ms apart. True as soon as one trips.
static bool pinch_run(pinch_detector_t *d, int frames, uint32_t ma)
{
    for (int i = 0; i < frames; i++) {
        if (pinch_detector_feed(d, 32, ma, &PINCH)) {
            return true;
        }
    }
    return false;
}

// U43: a hand in the way -- current held above the trip -- stops the motor,
// and only once it has been there for the hold time.
static void test_held_overcurrent_is_a_pinch(void)
{
    pinch_detector_t d;
    pinch_detector_reset(&d);
    TEST_ASSERT_FALSE(pinch_run(&d, 20, 800));          // normal running, past blanking
    TEST_ASSERT_FALSE(pinch_run(&d, 3, 1500));          // 96 ms: not yet
    TEST_ASSERT_TRUE(pinch_run(&d, 1, 1500));           // 128 ms: stop
}

// U44: one noisy frame, or spikes with dips between, never add up to a stop.
static void test_short_spikes_are_not_a_pinch(void)
{
    pinch_detector_t d;
    pinch_detector_reset(&d);
    TEST_ASSERT_FALSE(pinch_run(&d, 20, 800));
    for (int i = 0; i < 10; i++) {
        TEST_ASSERT_FALSE(pinch_run(&d, 3, 1500));      // 96 ms high...
        TEST_ASSERT_FALSE(pinch_run(&d, 1, 800));       // ...then a dip resets it
    }
}

// U45: the motor's inrush after a start is not a pinch...
static void test_inrush_during_blanking_is_allowed(void)
{
    pinch_detector_t d;
    pinch_detector_reset(&d);
    TEST_ASSERT_FALSE(pinch_run(&d, 9, 3000));          // 288 ms of inrush, under 4000
    TEST_ASSERT_FALSE(pinch_run(&d, 10, 800));          // then it settles
}

// U46: ...but starting against something already trapped still stops: above
// the inrush ceiling inside blanking, and at the trip level as soon as
// blanking ends.
static void test_start_against_an_obstruction_still_stops(void)
{
    pinch_detector_t d;
    pinch_detector_reset(&d);
    TEST_ASSERT_TRUE(pinch_run(&d, 4, 5000));           // stall at once: 128 ms
    pinch_detector_reset(&d);
    // 3000 mA throughout: allowed for the 300 ms blanking, then tripped by
    // the time the hold has run on top of it.
    TEST_ASSERT_FALSE(pinch_run(&d, 9, 3000));
    TEST_ASSERT_TRUE(pinch_run(&d, 4, 3000));
}

// U47: the buzzer follows the roof: it starts (or restarts) when the roof
// starts opening or closing or reverses, stops when the roof stops, and
// ignores everything else -- a repeat, a refused command, the stepper.
static void test_buzzer_follows_the_roof(void)
{
    const motion_t A = MOTION_ACTUATOR_A, B = MOTION_ACTUATOR_B, N = MOTION_NONE;

    TEST_ASSERT_EQUAL(BUZZ_START, buzz_on_motion(N, A));                   // open
    TEST_ASSERT_EQUAL(BUZZ_START, buzz_on_motion(N, B));                   // close
    TEST_ASSERT_EQUAL(BUZZ_START, buzz_on_motion(A, B));                   // reverse
    TEST_ASSERT_EQUAL(BUZZ_START, buzz_on_motion(B, A));
    TEST_ASSERT_EQUAL(BUZZ_START, buzz_on_motion(MOTION_STEPPER_CW, A));

    TEST_ASSERT_EQUAL(BUZZ_STOP, buzz_on_motion(A, N));                    // top, s, pinch
    TEST_ASSERT_EQUAL(BUZZ_STOP, buzz_on_motion(B, N));                    // bottom
    TEST_ASSERT_EQUAL(BUZZ_STOP, buzz_on_motion(A, MOTION_STEPPER_CW));

    TEST_ASSERT_EQUAL(BUZZ_KEEP, buzz_on_motion(A, A));                    // repeat, speed
    TEST_ASSERT_EQUAL(BUZZ_KEEP, buzz_on_motion(B, B));
    TEST_ASSERT_EQUAL(BUZZ_KEEP, buzz_on_motion(N, N));                    // refused, idle frame
    TEST_ASSERT_EQUAL(BUZZ_KEEP, buzz_on_motion(N, MOTION_STEPPER_CW));    // stepper
    TEST_ASSERT_EQUAL(BUZZ_KEEP, buzz_on_motion(N, MOTION_STEPPER_CCW));
    TEST_ASSERT_EQUAL(BUZZ_KEEP, buzz_on_motion(MOTION_STEPPER_CW, N));
}

// U48: the cycle is beep, gap, beep, pause -- and round again, for as long as
// it is asked to play.
static void test_beep_cycle_repeats_beeps_gaps_and_a_pause(void)
{
    bool on = false;
    uint32_t ms = 0;
    const uint32_t want_on[4] = { 1, 0, 1, 0 };
    const uint32_t want_ms[4] = { 120, 100, 120, 640 };

    for (uint32_t i = 0; i < 12; i++) {                             // three cycles
        TEST_ASSERT_TRUE(buzz_step(i, 2, 120, 100, 640, &on, &ms));
        TEST_ASSERT_EQUAL(want_on[i % 4], on);
        TEST_ASSERT_EQUAL_UINT32(want_ms[i % 4], ms);
    }

    TEST_ASSERT_TRUE(buzz_step(0, 1, 50, 100, 300, &on, &ms));      // one beep: no gap
    TEST_ASSERT_TRUE(on);  TEST_ASSERT_EQUAL_UINT32(50, ms);
    TEST_ASSERT_TRUE(buzz_step(1, 1, 50, 100, 300, &on, &ms));
    TEST_ASSERT_FALSE(on); TEST_ASSERT_EQUAL_UINT32(300, ms);
    TEST_ASSERT_TRUE(buzz_step(2, 1, 50, 100, 300, &on, &ms));
    TEST_ASSERT_TRUE(on);

    TEST_ASSERT_FALSE(buzz_step(0, 0, 50, 100, 300, &on, &ms));     // no beeps at all
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_parse_directions);
    RUN_TEST(test_parse_modes);
    RUN_TEST(test_parse_digits);
    RUN_TEST(test_parse_ignores_noise);

    RUN_TEST(test_actuator_commands_are_recognised);
    RUN_TEST(test_stop_and_queries_are_never_blocked);
    RUN_TEST(test_the_two_sides_never_overlap);

    RUN_TEST(test_speed_clamp_raises_weak_speeds);
    RUN_TEST(test_speed_clamp_passes_usable_speeds);
    RUN_TEST(test_speed_is_clamped_reports_accurately);

    RUN_TEST(test_full_speed_is_full_scale_not_255);
    RUN_TEST(test_duty_matches_arduino_map);
    RUN_TEST(test_duty_applies_the_clamp);
    RUN_TEST(test_duty_never_exceeds_full_scale);


    RUN_TEST(test_decode_plus_reaches_the_parser);
    RUN_TEST(test_decode_handles_ordinary_values);
    RUN_TEST(test_decode_is_robust_to_junk);

    RUN_TEST(test_motion_per_command);
    RUN_TEST(test_motion_from_duties);
    RUN_TEST(test_guard_follows_the_pin);
    RUN_TEST(test_board_switch_guards_the_gpio4_drive);
    RUN_TEST(test_pressed_switch_blocks_only_its_motion);
    RUN_TEST(test_trip_stays_blocked_after_the_switch_releases);
    RUN_TEST(test_moving_the_other_way_releases_the_trip);
    RUN_TEST(test_roof_up_timeout_scales_with_speed);
    RUN_TEST(test_roof_up_timer_is_on_the_unswitched_end);
    RUN_TEST(test_is_voltage_to_motor_current);
    RUN_TEST(test_current_drop_after_running_is_roof_up);
    RUN_TEST(test_no_running_current_never_claims_roof_up);
    RUN_TEST(test_blanking_ignores_low_start);
    RUN_TEST(test_short_dip_or_mid_current_is_not_roof_up);
    RUN_TEST(test_fault_level_is_a_fault_at_any_time);
    RUN_TEST(test_pairing_key_read_survives_a_read_blob);
    RUN_TEST(test_status_long_read_serves_one_snapshot);
    RUN_TEST(test_repeat_pairing_keeps_a_bond_in_use);
    RUN_TEST(test_idle_link_is_dropped_outside_the_window);
    RUN_TEST(test_key_rotation_needs_a_second_press_in_time);
    RUN_TEST(test_open_close_interlock);
    RUN_TEST(test_roof_up_is_restored_unless_the_roof_is_down);
    RUN_TEST(test_a_switch_edge_counts_only_if_it_stays_pressed);
    RUN_TEST(test_held_overcurrent_is_a_pinch);
    RUN_TEST(test_short_spikes_are_not_a_pinch);
    RUN_TEST(test_inrush_during_blanking_is_allowed);
    RUN_TEST(test_start_against_an_obstruction_still_stops);
    RUN_TEST(test_buzzer_follows_the_roof);
    RUN_TEST(test_beep_cycle_repeats_beeps_gaps_and_a_pause);

    return UNITY_END();
}
