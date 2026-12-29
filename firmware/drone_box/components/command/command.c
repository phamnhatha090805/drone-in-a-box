#include "command.h"

command_t command_parse(uint8_t c)
{
    switch (c) {
    case 'e': case 'r': case 's':
        return (command_t){ CMD_DIRECTION, (int)c };
    case 'A': case 'B':
        return (command_t){ CMD_RAW_HOLD, (int)c };
    case 'c': case 'w': case 'f':
        // Clockwise, counter-clockWise, oFf.
        //
        // Not 'o' for on: on a console 'o' and '0' are one keystroke apart and
        // '0' means full speed, which is the last thing a mistyped stepper
        // command should do. Not 'n'/'m' for the two directions either -- they
        // are keyboard neighbours, and the typo that reverses a running motor
        // is the one worth designing out. 'c' and 'w' are three keys apart and
        // read the way CW/CCW does.
        return (command_t){ CMD_STEPPER, (int)c };
    case 'd':
        return (command_t){ CMD_DECAY_TOGGLE, 0 };
    case 'K':
        return (command_t){ CMD_REVEAL_KEY, 0 };
    case 'W':
        return (command_t){ CMD_PROVISION, 0 };
    case 'X':
        return (command_t){ CMD_FORGET_WIFI, 0 };
    case 'P':
        return (command_t){ CMD_PAIR, 0 };
    case 'N':
        return (command_t){ CMD_ROTATE_KEY, 0 };
    default:
        break;
    }

    if (c >= '0' && c <= '9') {
        // '0' means full speed, not zero -- same as the Arduino sketch.
        return (command_t){ CMD_SPEED, (c == '0') ? 100 : (c - '0') * 10 };
    }
    return (command_t){ CMD_IGNORE, 0 };
}

bool command_energises_actuator(command_t cmd)
{
    switch (cmd.kind) {
    case CMD_DIRECTION:
        return cmd.value != 's';            // stopping is always allowed
    case CMD_RAW_HOLD:                      // holds one input at full scale
        return true;
    default:
        // CMD_SPEED only writes a duty the current direction already implies,
        // so at a standstill it drives nothing -- and the stepper can only be
        // running if the actuator was already stopped.
        return false;
    }
}

bool command_energises_stepper(command_t cmd)
{
    // Either direction energises it; 'f' is the only CMD_STEPPER that does not.
    return cmd.kind == CMD_STEPPER && (cmd.value == 'c' || cmd.value == 'w');
}

motion_t command_motion(command_t cmd)
{
    switch (cmd.kind) {
    case CMD_DIRECTION:
        return cmd.value == 'e' ? MOTION_ACTUATOR_A
             : cmd.value == 'r' ? MOTION_ACTUATOR_B
             : MOTION_NONE;                 // 's' drives nothing
    case CMD_RAW_HOLD:
        return cmd.value == 'A' ? MOTION_ACTUATOR_A : MOTION_ACTUATOR_B;
    case CMD_STEPPER:
        return cmd.value == 'c' ? MOTION_STEPPER_CW
             : cmd.value == 'w' ? MOTION_STEPPER_CCW
             : MOTION_NONE;                 // 'f' drives nothing
    default:
        return MOTION_NONE;
    }
}

motion_t motion_opposite(motion_t m)
{
    switch (m) {
    case MOTION_ACTUATOR_A:  return MOTION_ACTUATOR_B;
    case MOTION_ACTUATOR_B:  return MOTION_ACTUATOR_A;
    case MOTION_STEPPER_CW:  return MOTION_STEPPER_CCW;
    case MOTION_STEPPER_CCW: return MOTION_STEPPER_CW;
    default:                 return MOTION_NONE;
    }
}

motion_t actuator_motion_from_duties(uint32_t duty_a, uint32_t duty_b)
{
    if (duty_a > duty_b) return MOTION_ACTUATOR_A;
    if (duty_b > duty_a) return MOTION_ACTUATOR_B;
    return MOTION_NONE;
}

motion_t limit_guarded_actuator_motion(int guard_pin, int pin_a, int pin_b)
{
    if (pin_a == pin_b)     return MOTION_NONE;     // nonsense wiring: refuse to choose
    if (guard_pin == pin_a) return MOTION_ACTUATOR_A;
    if (guard_pin == pin_b) return MOTION_ACTUATOR_B;
    return MOTION_NONE;
}

static bool motion_valid(motion_t m)
{
    return m > MOTION_NONE && m < MOTION_COUNT;
}

void limit_latch_trip(limit_latch_t *latch, motion_t m)
{
    if (motion_valid(m)) {
        latch->tripped |= (uint8_t)(1u << m);
    }
}

void limit_latch_started(limit_latch_t *latch, motion_t m)
{
    const motion_t other = motion_opposite(m);
    if (motion_valid(other)) {
        latch->tripped &= (uint8_t)~(1u << other);
    }
}

bool limit_latch_is_tripped(const limit_latch_t *latch, motion_t m)
{
    return motion_valid(m) && (latch->tripped & (1u << m)) != 0;
}

bool limit_allows(const limit_latch_t *latch, motion_t m, bool guard_pressed)
{
    if (!motion_valid(m)) {
        return true;                        // stop, speed, queries: never blocked
    }
    return !guard_pressed && !limit_latch_is_tripped(latch, m);
}

uint32_t roof_up_timeout_ms(uint32_t full_ms, int speed_pct, int margin_pct)
{
    const uint64_t at_speed = (uint64_t)full_ms * 100u / (uint64_t)speed_clamp(speed_pct);
    const uint64_t ms = at_speed * (uint64_t)(100 + (margin_pct > 0 ? margin_pct : 0)) / 100u;
    return ms > UINT32_MAX ? UINT32_MAX : (uint32_t)ms;
}

interlock_t open_close_interlock(motion_t m, motion_t closing, bool roof_up, bool stepper_parked)
{
    if ((m == MOTION_STEPPER_CW || m == MOTION_STEPPER_CCW) && !roof_up) {
        return INTERLOCK_ROOF_NOT_UP;
    }
    if (m != MOTION_NONE && m == closing && !stepper_parked) {
        return INTERLOCK_STEPPER_NOT_PARKED;
    }
    return INTERLOCK_ALLOW;
}

bool roof_up_restore(bool stored, bool down_switch_pressed)
{
    return stored && !down_switch_pressed;
}

bool limit_press_confirmed(const bool *reads, size_t n)
{
    if (n == 0) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        if (!reads[i]) {
            return false;
        }
    }
    return true;
}


uint32_t is_mv_to_motor_ma(uint32_t mv, uint32_t ohms, uint32_t k_ilis)
{
    if (ohms == 0) {
        return 0;
    }
    const uint64_t ma = (uint64_t)mv * k_ilis / ohms;
    return ma > UINT32_MAX ? UINT32_MAX : (uint32_t)ma;
}

void roof_up_detector_reset(roof_up_detector_t *d)
{
    d->driving_ms   = 0;
    d->low_ms       = 0;
    d->seen_running = false;
}

roof_up_event_t roof_up_detector_feed(roof_up_detector_t *d, uint32_t dt_ms,
                                      uint32_t motor_ma, uint32_t is_mv,
                                      const roof_up_params_t *p)
{
    if (is_mv >= p->fault_mv) {
        return ROOF_UP_FAULT;               // at any time, blanking or not
    }
    d->driving_ms += dt_ms;
    if (motor_ma >= p->run_ma) {
        d->seen_running = true;             // real current proves the wire, even in blanking
        d->low_ms = 0;
        return ROOF_UP_NONE;
    }
    if (d->driving_ms < p->blank_ms) {
        d->low_ms = 0;                      // nothing low counts yet
        return ROOF_UP_NONE;
    }
    if (motor_ma < p->stop_ma && d->seen_running) {
        d->low_ms += dt_ms;
        return d->low_ms >= p->settle_ms ? ROOF_UP_REACHED : ROOF_UP_NONE;
    }
    d->low_ms = 0;                          // between the thresholds, or never ran
    return ROOF_UP_NONE;
}

static uint32_t add_sat(uint32_t a, uint32_t b)
{
    return a > UINT32_MAX - b ? UINT32_MAX : a + b;
}

void pinch_detector_reset(pinch_detector_t *d)
{
    d->driving_ms = 0;
    d->high_ms    = 0;
}

bool pinch_detector_feed(pinch_detector_t *d, uint32_t dt_ms, uint32_t motor_ma,
                         const pinch_params_t *p)
{
    d->driving_ms = add_sat(d->driving_ms, dt_ms);
    // Inside blanking the motor's inrush is normal: only a far higher current
    // counts, so a start against a trapped hand still stops.
    const uint32_t limit = d->driving_ms <= p->blank_ms ? p->inrush_ma : p->trip_ma;
    if (motor_ma < limit) {
        d->high_ms = 0;                     // must be continuous
        return false;
    }
    d->high_ms = add_sat(d->high_ms, dt_ms);
    return d->high_ms >= p->hold_ms;
}

static bool roof_moving(motion_t m)
{
    return m == MOTION_ACTUATOR_A || m == MOTION_ACTUATOR_B;
}

buzz_action_t buzz_on_motion(motion_t before, motion_t after)
{
    if (roof_moving(after)) {
        return after != before ? BUZZ_START : BUZZ_KEEP;
    }
    return roof_moving(before) ? BUZZ_STOP : BUZZ_KEEP;
}

bool buzz_step(uint32_t i, uint32_t beeps, uint32_t beep_ms, uint32_t gap_ms,
               uint32_t pause_ms, bool *on, uint32_t *ms)
{
    if (beeps == 0) {
        return false;
    }
    const uint32_t steps = 2 * beeps;       // beep, gap, ..., beep, pause
    const uint32_t k = i % steps;
    *on = (k % 2) == 0;
    *ms = *on ? beep_ms : (k == steps - 1 ? pause_ms : gap_ms);
    return true;
}

int speed_clamp(int pct)
{
    if (pct > 100)            return 100;
    if (pct < SPEED_MIN_PCT)  return SPEED_MIN_PCT;
    return pct;
}

bool speed_is_clamped(int pct)
{
    return pct < SPEED_MIN_PCT || pct > 100;
}

uint32_t speed_to_duty(int pct)
{
    const uint32_t d = (uint32_t)speed_clamp(pct) * (DUTY_FULL_SCALE - 1) / 100;
    return (d >= DUTY_FULL_SCALE - 1) ? DUTY_FULL_SCALE : d;
}

static int hex_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

size_t command_url_decode(const char *in, char *out, size_t out_len)
{
    size_t w = 0;

    if (out_len == 0) return 0;

    for (size_t r = 0; in[r] != '\0' && w + 1 < out_len; r++) {
        if (in[r] == '%') {
            const int hi = hex_value(in[r + 1]);
            // Only read the second digit once the first proved valid, so a
            // trailing "%" or "%A" cannot walk off the end of the string.
            const int lo = (hi >= 0) ? hex_value(in[r + 2]) : -1;
            if (lo >= 0) {
                out[w++] = (char)((hi << 4) | lo);
                r += 2;
                continue;
            }
            out[w++] = in[r];               // malformed escape: pass it through
        } else if (in[r] == '+') {
            out[w++] = ' ';                 // form encoding: '+' means space
        } else {
            out[w++] = in[r];
        }
    }

    out[w] = '\0';
    return w;
}

ble_pair_read_t ble_pairing_read(uint16_t offset, bool window_open, bool conn_got_key)
{
    if (offset == 0) {
        return window_open ? BLE_PAIR_HANDOVER : BLE_PAIR_REFUSE;
    }
    return conn_got_key ? BLE_PAIR_CONTINUE : BLE_PAIR_REFUSE;
}

bool ble_status_render_fresh(uint16_t offset, bool have_snapshot)
{
    return offset == 0 || !have_snapshot;
}

ble_repair_t ble_repeat_pairing(bool link_encrypted, bool window_open)
{
    if (link_encrypted) {
        return BLE_REPAIR_KEEP;
    }
    return window_open ? BLE_REPAIR_REPLACE : BLE_REPAIR_REFUSE;
}

bool ble_idle_drop(uint32_t idle_ms, uint32_t limit_ms, bool window_open)
{
    return !window_open && idle_ms >= limit_ms;
}

bool key_rotation_confirmed(int64_t now_ms, int64_t armed_ms, uint32_t window_ms)
{
    return armed_ms >= 0 && now_ms >= armed_ms && now_ms - armed_ms <= (int64_t)window_ms;
}
