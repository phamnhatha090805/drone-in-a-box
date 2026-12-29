// Command parsing and the arithmetic behind it.
//
// This component contains NO hardware access and NO ESP-IDF headers on
// purpose: it is plain C17 and can be compiled and unit tested on a host with
// nothing but a C compiler. Everything that can be got wrong by reasoning --
// the duty full-scale correction, the stall-floor clamp, the limit-switch
// latch -- lives
// here rather than in the driver layer.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// board_config.h is deliberately include-free and ESP-IDF-free, so taking the
// tunables from it costs this component nothing: it still builds on the host.
#include "board_config.h"

// Below this the actuator stalls under load instead of moving, and commanding
// a stall is how half-bridges die. Slower speed keys clamp up to it.
#define SPEED_MIN_PCT    BOARD_SPEED_MIN_PCT

// LEDC duty at 8-bit resolution spans 0..256, NOT 0..255. 255 is 99.6% -- the
// pin dips low for ~195 ns every period, which the ZK-5AD's forward input
// ignores entirely. Only 256 holds the pin solidly high. Arduino's ledcWrite()
// applies the same correction internally, which is why the original sketch
// worked and a literal port did not.
#define DUTY_BITS        BOARD_ACTUATOR_PWM_BITS
#define DUTY_FULL_SCALE  (1u << DUTY_BITS)

typedef enum {
    CMD_IGNORE,         // unrecognised byte, CR, LF
    CMD_DIRECTION,      // value: 'e', 'r' or 's'
    CMD_SPEED,          // value: requested percent, before clamping
    CMD_DECAY_TOGGLE,
    CMD_RAW_HOLD,       // value: 'A' or 'B'
    CMD_STEPPER,        // value: 'c' on clockwise, 'w' on counter-clockwise, 'f' off
    CMD_REVEAL_KEY,     // 'K' -- bench affordance, see controller_reveal_key()
    CMD_PROVISION,      // 'W' -- interactive, serial only
    CMD_FORGET_WIFI,    // 'X'
    CMD_PAIR,           // 'P' -- opens the BLE pairing window, serial only
    CMD_ROTATE_KEY,     // 'N' -- replaces the device key, serial only, confirmed (spec 006)
} cmd_kind_t;

typedef struct {
    cmd_kind_t kind;
    int        value;
} command_t;

// One input byte to one command. Never fails; unknown bytes yield CMD_IGNORE.
command_t command_parse(uint8_t c);

// The interlock, as two predicates.
//
// The actuator and the stepper drive one mechanism from one supply, so exactly
// one of them may be energised at a time. Someone has to decide which side a
// given command would energise, and that is a reasoning question rather than a
// hardware one -- so it lives here, under host test, and `controller` enforces
// it in a single place using these two.
//
// "Energise" is the test, not "is about the motor": stop ('s') and the speed
// keys are about the actuator and neither one drives it, so neither is blocked
// by a running stepper.
bool command_energises_actuator(command_t cmd);
bool command_energises_stepper(command_t cmd);

// ---------------------------------------------------------------------------
// Limit switches: what a switch blocks, and for how long (spec 002)
// ---------------------------------------------------------------------------
//
// The rule, from LimitSwitchMotor.ino plus one addition:
//   * a switch stops the one motion that runs into it, never the other way;
//   * a start of that motion is refused while the switch reads pressed;
//   * and -- the addition -- once a switch has stopped a motion, that motion
//     stays refused even after the switch releases, from every client and
//     however often it is asked, until the motor has started the other way.
//     Without it, a mechanism that rolls back a hair off the switch could be
//     driven further into the end stop by pressing the same key again.
//
// Hardware-free on purpose, so the rule is under host test.

// The four motions a limit switch can guard.
typedef enum {
    MOTION_NONE = -1,
    MOTION_ACTUATOR_A,      // actuator driven on input A: 'e', raw 'A'
    MOTION_ACTUATOR_B,      // actuator driven on input B: 'r', raw 'B'
    MOTION_STEPPER_CW,      // 'c'
    MOTION_STEPPER_CCW,     // 'w'
    MOTION_COUNT,
} motion_t;

// The motion a command would start. MOTION_NONE for stop, speed, 'f' and
// everything else that cannot drive a motor into a switch.
motion_t command_motion(command_t cmd);

// The other way on the same motor. MOTION_NONE in, MOTION_NONE out.
motion_t motion_opposite(motion_t m);

// The actuator motion under way, judged from the two duties: the driven input
// always carries the larger duty, in both decay modes and in a raw hold, while
// a raw hold leaves the direction reading 's'. MOTION_NONE when equal.
motion_t actuator_motion_from_duties(uint32_t duty_a, uint32_t duty_b);

// Which actuator motion runs into a switch, given the actuator output pin the
// switch guards. The sketch binds its switch to a pin (PWM_DOWN, GPIO4), not
// to a key, so this does too: swap the two actuator pins and the guard moves
// with the pin. MOTION_NONE when the guard pin is neither input -- a wiring
// mistake the firmware refuses to build with.
motion_t limit_guarded_actuator_motion(int guard_pin, int pin_a, int pin_b);

// One bit per motion: set when a switch stopped it.
typedef struct {
    uint8_t tripped;
} limit_latch_t;

// A switch has just stopped motion `m`: block it until the motor goes the other way.
void limit_latch_trip(limit_latch_t *latch, motion_t m);

// Motion `m` has started: the opposite motion is moving off its switch, so
// that switch's block is lifted. Starting `m` itself never lifts `m`'s block.
void limit_latch_started(limit_latch_t *latch, motion_t m);

bool limit_latch_is_tripped(const limit_latch_t *latch, motion_t m);

// The one question every start asks: may motion `m` begin? Not while the
// switch guarding it reads pressed, and not after that switch has stopped it.
// `guard_pressed` is false for a motion no switch guards.
bool limit_allows(const limit_latch_t *latch, motion_t m, bool guard_pressed);

// How long the roof-up drive may run before the firmware stops it (spec 003):
// full_ms is the stroke time at 100 %, the speed goes through speed_clamp(),
// and margin_pct is added on top. 64-bit inside, so it cannot overflow.
uint32_t roof_up_timeout_ms(uint32_t full_ms, int speed_pct, int margin_pct);

// The open/close interlock (spec 007): the stepper turns only with the roof at
// the top, and the roof closes only with the stepper parked.
//   m               the motion a command would start (command_motion())
//   closing         the roof-closing motion (the GPIO9-guarded drive)
//   roof_up         current sensing latched the top (spec 004), or it was
//                   restored from NVS after a reboot
//   stepper_parked  the park switch (GPIO10, the CCW end) reads pressed now
// Stop, speed, 'f' (MOTION_NONE) and opening are always allowed.
typedef enum {
    INTERLOCK_ALLOW,
    INTERLOCK_ROOF_NOT_UP,          // a stepper turn before the roof is at the top
    INTERLOCK_STEPPER_NOT_PARKED,   // closing with the stepper off its park switch
} interlock_t;
interlock_t open_close_interlock(motion_t m, motion_t closing, bool roof_up, bool stepper_parked);

// At boot: restore the roof-up latch saved before the reboot? Only when one was
// saved and the down switch (GPIO9) is not pressed -- a roof at the bottom
// cannot be at the top, so that flag is stale (spec 007 FR-6).
bool roof_up_restore(bool stored, bool down_switch_pressed);

// After a switch's rising edge: is it really pressed? Only if every read
// taken after the edge says so. A spike on the wire gives a high read or two,
// then low (bench 2026-12-15: `w` stopped at once with GPIO10 untouched, and
// the pin read released right after). No reads proves nothing.
bool limit_press_confirmed(const bool *reads, size_t n);

// ---------------------------------------------------------------------------
// Roof-up from current (spec 004)
// ---------------------------------------------------------------------------

// BTS7960 IS voltage across `ohms` to the motor current it reports, in mA:
// I_motor = (mv / ohms) * k_ilis. 64-bit inside. 0 if ohms is 0.
uint32_t is_mv_to_motor_ma(uint32_t mv, uint32_t ohms, uint32_t k_ilis);

typedef struct {
    uint32_t blank_ms;      // ignore this long after a start or speed change
    uint32_t run_ma;        // at or above: the motor is really running
    uint32_t stop_ma;       // below: the motor has stopped
    uint32_t settle_ms;     // stopped for this long = the roof is up
    uint32_t fault_mv;      // IS at or above: driver fault
} roof_up_params_t;

typedef struct {
    uint32_t driving_ms;    // since the last reset
    uint32_t low_ms;        // continuous time below stop_ma
    bool     seen_running;  // run_ma has been seen since the last reset
} roof_up_detector_t;

typedef enum {
    ROOF_UP_NONE,
    ROOF_UP_REACHED,        // the built-in switch has cut the motor
    ROOF_UP_FAULT,          // the BTS7960 is signalling a fault
} roof_up_event_t;

// Start of a roof-up drive, or a speed change: blanking starts again.
void roof_up_detector_reset(roof_up_detector_t *d);

// One reading, `dt_ms` after the previous one, while the roof-up drive is on.
// "Reached" needs running current first, so a loose IS wire (reads 0) never
// claims the roof is up -- the spec-003 timer covers that case.
roof_up_event_t roof_up_detector_feed(roof_up_detector_t *d, uint32_t dt_ms,
                                      uint32_t motor_ma, uint32_t is_mv,
                                      const roof_up_params_t *p);

// ---------------------------------------------------------------------------
// Pinch / obstruction stop (spec 008)
// ---------------------------------------------------------------------------

typedef struct {
    uint32_t blank_ms;      // after a start or speed change: inrush allowed this long
    uint32_t inrush_ma;     // inside blanking, only this trips
    uint32_t trip_ma;       // after blanking: at or above this is an obstruction
    uint32_t hold_ms;       // ...for this long, so one noisy frame is not a stop
} pinch_params_t;

typedef struct {
    uint32_t driving_ms;    // since the last reset (saturates)
    uint32_t high_ms;       // continuous time at or above the active limit
} pinch_detector_t;

// Start of a drive, a direction change or a speed change: blanking starts again.
void pinch_detector_reset(pinch_detector_t *d);

// One reading of the *driving* side's current, `dt_ms` after the previous one.
// True = obstruction: stop the actuator now.
bool pinch_detector_feed(pinch_detector_t *d, uint32_t dt_ms, uint32_t motor_ma,
                         const pinch_params_t *p);

// ---------------------------------------------------------------------------
// Open/close buzzer (spec 009)
// ---------------------------------------------------------------------------

typedef enum {
    BUZZ_KEEP,      // carry on as before: beeping or silent
    BUZZ_START,     // the roof started opening or closing, or reversed: (re)start
    BUZZ_STOP,      // the roof stopped: silent now
} buzz_action_t;

// What the buzzer does when the actuator's motion goes from `before` to
// `after`. It beeps for as long as the roof moves; the stepper never counts.
buzz_action_t buzz_on_motion(motion_t before, motion_t after);

// Step `i` of the endless beep cycle: `beeps` beeps of `beep_ms`, `gap_ms`
// apart, then `pause_ms` of silence, and round again (`i` wraps). Writes the
// level and how long it lasts. False only when `beeps` is zero.
bool buzz_step(uint32_t i, uint32_t beeps, uint32_t beep_ms, uint32_t gap_ms,
               uint32_t pause_ms, bool *on, uint32_t *ms);

// Raise a speed below the stall floor up to it. Returns the usable percent.
int speed_clamp(int pct);

// True when speed_clamp() would change the value, so the caller can say so.
bool speed_is_clamped(int pct);

// Speed percent to LEDC duty, including the full-scale correction above.
uint32_t speed_to_duty(int pct);

// Percent-decode a query-string value in place of copying it out raw.
//
// ESP-IDF's httpd_query_key_value() hands back the value still encoded, so
// "?c=%2B" yields the three characters "%2B" rather than '+'. Any command that
// is not an unreserved URL character therefore arrives mangled -- which is why
// every button worked except Step +.
//
// Decodes %XX escapes and '+' as space, per application/x-www-form-urlencoded.
// Writes at most out_len-1 characters plus a NUL. Returns the decoded length.
size_t command_url_decode(const char *in, char *out, size_t out_len);

// ---------------------------------------------------------------------------
// BLE long reads (spec 005)
//
// NimBLE calls a characteristic's access callback once per ATT Read or Read
// Blob, with the offset, and strips `offset` bytes from what the callback
// appended. So the callback always appends the whole value; these rules pick
// which whole value.
// ---------------------------------------------------------------------------
typedef enum {
    BLE_PAIR_REFUSE,        // window shut, or a Read Blob from another connection
    BLE_PAIR_HANDOVER,      // serve the key and close the window
    BLE_PAIR_CONTINUE,      // the rest of a key read this connection started
} ble_pair_read_t;

// One-shot per long read, not per ATT request: a 32-byte key at the default
// MTU (23) is a Read plus a Read Blob, and closing the window on the first
// would refuse the second.
ble_pair_read_t ble_pairing_read(uint16_t offset, bool window_open, bool conn_got_key);

// True: render the status JSON now (a new read, or nothing kept for this
// connection). False: serve this connection's snapshot, so every packet of
// one long read comes from the same moment.
bool ble_status_render_fresh(uint16_t offset, bool have_snapshot);

// A phone the dock holds a bond for asks to pair again.
//   KEEP:    the link is already encrypted with that bond -- the phone has not
//            lost its keys (iOS did this on ATT 0x05, spec 005 G8).
//   REFUSE:  the phone forgot the dock, but the pairing window is shut: a new
//            bond needs BOOT or 'P', like any other (spec 006 FR-1, FR-3).
//   REPLACE: the phone forgot the dock and the window is open.
// KEEP and REFUSE both keep the bond and ignore the pairing.
typedef enum { BLE_REPAIR_KEEP, BLE_REPAIR_REFUSE, BLE_REPAIR_REPLACE } ble_repair_t;
ble_repair_t ble_repeat_pairing(bool link_encrypted, bool window_open);

// Drop a connection that has made no authorised write for `limit_ms`, so an
// idle phone -- a stranger's, or the app in the background -- cannot hold one
// of the dock's two connection slots. Never while the pairing window is open:
// pairing and the key read come before any signed write (spec 006 FR-4).
bool ble_idle_drop(uint32_t idle_ms, uint32_t limit_ms, bool window_open);

// Key rotation needs 'N' twice: the second within `window_ms` of the first.
// `armed_ms` < 0 means no first press (spec 006 FR-5).
bool key_rotation_confirmed(int64_t now_ms, int64_t armed_ms, uint32_t window_ms);
