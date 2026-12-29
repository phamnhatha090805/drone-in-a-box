// Every pin, radio name and tunable timing for this board, in one place.
//
// Change the dock's wiring, its Wi-Fi identity, its BLE identity or the
// mechanical numbers here and nowhere else. The components below own the
// behaviour; this header owns the values they run on.
//
// Two rules keep it that way:
//
//   1. Plain integers and string literals only -- no #include, and no ESP-IDF
//      enums such as GPIO_NUM_4 or LEDC_TIMER_0. That is what lets `command`
//      and `auth` include it and still build with the host compiler in
//      test/host, with no board and no IDF. Driver-enum choices stay in the
//      .c file that makes them.
//   2. Nothing derived from a measurement of *software* belongs here. Buffer
//      sizes, canonical-form limits and protocol constants live with the code
//      that has to agree with the clients about them.
//
// Anything a second unit built from this repository would need changed is a
// candidate for this file. Anything that would break the wire format is not.
#pragma once

// ===========================================================================
// Actuator: BTS7960 (IBT-2) driver inputs
// ===========================================================================
// Wiring: BOARD_ACTUATOR_PIN_A -> RPWM, BOARD_ACTUATOR_PIN_B -> LPWM, R_EN and
// L_EN tied high, ESP32 GND -> driver GND. (Earlier builds drove a ZK-5AD on
// D3/D2 with the same two pins.) (A is "extend", B is "retract"; the wires are the
// same as they always were, but the mechanism turned out to be built the other
// way round, so the two pin numbers below were swapped rather than the wires.) Both pins are driven by LEDC; which direction is
// "extend" is decided by which one carries the duty, in actuator.c.
//
// TODO: GPIO4/5 are ADC1_CH3/CH4. Wi-Fi owns ADC2 on the S3, so ADC1 is the
// only ADC left for actuator position feedback -- move these to GPIO38+ once
// the potentiometer goes in, and re-check them against the DevKitC pinout.
#define BOARD_ACTUATOR_PIN_A       5
#define BOARD_ACTUATOR_PIN_B       4

// Above hearing, so the actuator does not whine. Raising this past ~40 kHz
// starts to cost duty resolution at BOARD_ACTUATOR_PWM_BITS.
#define BOARD_ACTUATOR_PWM_FREQ_HZ 20000

// LEDC duty resolution. Must stay equal to DUTY_BITS in command.h, which does
// the duty arithmetic on the host where LEDC's enums do not exist. Changing
// one without the other silently rescales every speed.
#define BOARD_ACTUATOR_PWM_BITS    8

// ===========================================================================
// Stepper: four-wire driver inputs
// ===========================================================================
// Wiring: IN1..IN4 to the driver (ULN2003, or an H-bridge pair), grounds
// common with the ESP32 and the driver supply. All four are plain GPIO
// outputs; the phase sequence they are walked through is in stepper_motor.c.
//
// GPIO15/16 double as XTAL_32K_P/N, so they move if a 32 kHz crystal is ever
// fitted for deep-sleep timekeeping. GPIO19/20 (native USB) and GPIO26-37
// (flash/PSRAM) are unavailable, which is what pushed the choice up here.
#define BOARD_STEPPER_IN1          15
#define BOARD_STEPPER_IN2          16
#define BOARD_STEPPER_IN3          17
#define BOARD_STEPPER_IN4          18

// Which way is "clockwise" is not configured here: it is whichever way the
// phase sequence turns your motor, which depends on the coil wiring and on
// which end of the shaft you are looking at. If c and w come out swapped,
// swap one coil pair at the driver rather than editing the sequence.
//
// From the motor's nameplate: a 1.8-degree stepper is 200. Full-step only --
// stepper_motor.c walks a four-phase sequence, so this is whole steps per
// revolution, not microsteps.
#define BOARD_STEPPER_STEPS_PER_REV  200

// Rotation speed while the stepper is on. Together with the line above this
// sets the step interval (60 s / steps / rpm), so raising either shortens the
// timer period: at 200 and 200 that is 1500 us (it was 3000 us at 100 rpm;
// ../StepperMotorTest.ino ran at 100). Push it
// far enough and the motor loses torque and then skips steps -- there is no
// feedback to notice, so increase it only against a motor you can watch.
#define BOARD_STEPPER_RPM            200

// ===========================================================================
// Limit switches
// ===========================================================================
// Three normally-closed switches, each wired C -> GND and NC -> the GPIO below,
// with the ESP32's internal pull-up on the pin. Closed (not at the end) reads
// LOW; pressed reads HIGH. NC on purpose: a cut or unplugged wire reads the
// same as a pressed switch, so a broken switch stops the motor instead of
// letting it run into the end of its travel.
//
// The reference is ../LimitSwitchMotor/LimitSwitchMotor.ino, tested on the
// dock, and it is defined by pins -- key names have changed meaning during the
// project, pins have not. See specs/002-limit-switch-parity.
//
//   ACTUATOR  GPIO9. Stops the actuator while it is driven on the output named
//             by BOARD_LIMIT_ACTUATOR_GUARDS_PIN -- GPIO4, the sketch's
//             PWM_DOWN. The firmware works out from the two
//             BOARD_ACTUATOR_PIN_* values which key that is (today 'r' and the
//             'B' raw hold), so swapping those pins moves the guard with the
//             pin. The GPIO5 end has no GPIO switch, as in the sketch.
//   STEPPER_CCW / STEPPER_CW  GPIO10 / GPIO11. Stop the stepper while it turns
//             that way. The sketch's "forward" (-1) walks the phase table
//             backwards, which is counter-clockwise ('w') in stepper_motor.h;
//             "backward" (+1) is clockwise ('c'). Check on the bench: press
//             'w', press the GPIO10 switch, the stepper must stop.
//
// Once a switch has stopped a motion, that motion stays refused -- even after
// the switch releases, however often it is asked -- until the motor has
// started the other way. A reboot clears that; a still-pressed switch is then
// refused by its level.
//
// GPIO9-11 are free on the DevKitC and clear of the flash/PSRAM and USB pins.
#define BOARD_LIMIT_ACTUATOR_PIN         9
#define BOARD_LIMIT_ACTUATOR_GUARDS_PIN  4
#define BOARD_LIMIT_STEPPER_CCW_PIN  10
#define BOARD_LIMIT_STEPPER_CW_PIN   11

// Switches are caught by a rising-edge interrupt (released -> pressed), like
// the sketch's attachInterrupt(..., RISING), so there is no poll interval.
//
// An edge is then confirmed: the pin is read BOARD_LIMIT_CONFIRM_READS times,
// BOARD_LIMIT_CONFIRM_GAP_US apart, and the motor stops only if every read
// says pressed. A spike on a switch wire (bench 2026-12-15: the stepper
// starting up "pressed" GPIO10 with the switch untouched) is ignored and
// reported. About 1 ms: under one step at 200 rpm. A bouncing real press
// ends in another rising edge, which is confirmed in turn.
#define BOARD_LIMIT_CONFIRM_READS   5
#define BOARD_LIMIT_CONFIRM_GAP_US  200

// ===========================================================================
// Pairing button
// ===========================================================================
// GPIO0 is the BOOT button on the ESP32-S3-DevKitC. It is a strapping pin, so
// it is only read after boot has finished -- holding it at reset puts the chip
// in download mode, which is unrelated and harmless here.
//
// Pairing is gated on this press because it is the one thing an attacker in
// radio range cannot do. See pair_button.h.
#define BOARD_PAIR_BUTTON_GPIO      0
#define BOARD_PAIR_BUTTON_DEBOUNCE_MS  250

// ===========================================================================
// Wi-Fi: the dock's own access point
// ===========================================================================
// This AP is always up, on every unit. Local control must never depend on
// infrastructure -- a field has no SSID to join -- so station mode is strictly
// additive and never affects these.
#define BOARD_WIFI_AP_SSID      "drone-in-a-box"

// SECURITY: a compile-time constant, shared by every unit built from this
// repository, and public in git. It keeps casual neighbours off the AP and
// proves nothing about who is connected -- which is why every control request
// is signed with the per-device key, and why pairing is gated on the BOOT
// button rather than on AP membership. Spec acceptance criterion 5 is still
// open against this value; see specs/001-secure-control-interface/spec.md.
//
// Must be >= 8 characters, or the AP comes up open.
#define BOARD_WIFI_AP_PASSWORD  "liftmotor"

#define BOARD_WIFI_AP_CHANNEL   1
#define BOARD_WIFI_AP_MAX_CONN  4

// Advertised over mDNS, so the app can reach the dock as dock.local. Also the
// stem of the BLE advertised name below.
#define BOARD_WIFI_HOSTNAME     "dock"

// ===========================================================================
// Wi-Fi: joining an existing network (station mode)
// ===========================================================================
// There is deliberately no SSID or password here. Station credentials are
// provisioned at runtime -- over the serial console, or over an encrypted BLE
// link -- and kept in NVS by `secrets`, so a Wi-Fi password never enters this
// repository and differs per unit. See secrets_set_wifi().
//
// Reconnect backoff: fast at first so a brief glitch recovers quickly, then
// slow, so a hotspot that is simply switched off does not cost power forever.
#define BOARD_WIFI_RETRY_MIN_MS 1000
#define BOARD_WIFI_RETRY_MAX_MS 30000

// ===========================================================================
// BLE
// ===========================================================================
// The advertised name is BOARD_BLE_NAME_PREFIX plus the last two bytes of the
// MAC, e.g. "dock-3f8a", so two docks on a bench are tellable apart without
// configuring either. Keep the prefix short: the name shares the 31-byte
// advertising payload with the 128-bit service UUID.
#define BOARD_BLE_NAME_PREFIX   BOARD_WIFI_HOSTNAME

// How long the pairing window stays open. Short on purpose: while it is open,
// anyone in range who bonds can read the device key. It is a deliberate hole,
// opened by a physical act at the console, and it closes on first read.
//
// One value, two readers: `ble_link` advertises connectably for this long and
// `secrets` will not hand the key out past it. They must agree, or the window
// either shuts early or stays open with nothing listening.
#define BOARD_BLE_PAIRING_WINDOW_S  60

// A BLE connection that makes no authorised (signed) write for this long is
// dropped, so an idle phone cannot hold one of the dock's two connection slots
// (spec 006 FR-4). The app writes a signed heartbeat every 400 ms while open;
// this also covers connect, service discovery and a nonce probe. Never applied
// while the pairing window is open.
#define BOARD_BLE_IDLE_DROP_MS  10000

// Base of the five custom 128-bit UUIDs (service, pairing, provision,
// command, status), which differ only in their first byte. Change this and
// every paired app stops finding the dock, so change it only to fork the
// protocol deliberately. The byte order NimBLE wants is handled in ble_link.c.
#define BOARD_BLE_UUID_BASE                                                   \
    0x5e, 0x4d, 0x3c, 0x2b, 0x1a, 0x3f, 0x8d,                                 \
    0x7c, 0x4b, 0x1e, 0x9a, 0x20, 0x8c, 0x6d, 0x5f

// ===========================================================================
// Actuator speed
// ===========================================================================
// There is no position control: the actuator runs in the direction commanded
// until STOP or until a limit switch stops it (see "Limit switches" above).
//
// Below this the actuator stalls and buzzes instead of moving, so the command
// layer clamps every requested speed up to it. Measure it the same way: jog
// down until the motion stops being reliable.
#define BOARD_SPEED_MIN_PCT     50

// Roof-up auto-stop (specs/003-roof-up-end-signal). The roof-up end has no GPIO
// switch: the actuator's built-in switch cuts the motor there, but the firmware
// would keep driving the pin and the interlock would refuse the stepper. So
// after a full stroke's time (scaled by speed, plus a margin) the firmware
// stops driving by itself.
//
// MEASURE BOARD_ROOF_UP_MS ON THE DOCK: time the roof from fully down to fully
// up at 100 % speed. 10000 is a placeholder. Too short stops the roof below the
// top and frees the stepper early; too long only delays the handover.
#define BOARD_ROOF_UP_MS          10000
#define BOARD_ROOF_UP_MARGIN_PCT  20

// Roof-up detection from current (specs/004-roof-up-current-sense). The driver
// is a BTS7960: its R_IS pin sources the R high side's current / K_ILIS. The
// roof-up drive is on RPWM (GPIO5), so R_IS carries it. Wiring:
//   R_IS -- 680R -- GND, and R_IS -- 10k -- GPIO1, with 1uF from GPIO1 to GND.
// L_IS goes to GPIO2 for the pinch stop (below). GPIO1 is ADC1_CH0: ADC2 is
// unusable while Wi-Fi runs.
//
// The roof is "up" when, after the blanking time, real running current has been
// seen and the current then stays below STOP_MA for SETTLE_MS: the actuator's
// built-in switch has opened. The spec-003 timer above stays as the fallback.
//
// RUN_MA and STOP_MA are PLACEHOLDERS: read the Current row on the web page
// while the roof goes up, and at the top, then set them between those. If the
// reading looks about half of what you expect, the IBT-2 may already have a
// resistor on R_IS: measure R_IS -> GND unpowered and fix SENSE_OHMS.
#define BOARD_CURRENT_SENSE_PIN    1
#define BOARD_CURRENT_SENSE_OHMS   680
#define BOARD_BTS7960_K_ILIS       8500
#define BOARD_ROOF_UP_BLANK_MS     500
#define BOARD_ROOF_UP_RUN_MA       600
#define BOARD_ROOF_UP_STOP_MA      250
#define BOARD_ROOF_UP_SETTLE_MS    300
// Above this the IS pin is signalling a BTS7960 fault (overtemperature, short),
// not load: normal current keeps it under 1 V with 680R.
#define BOARD_IS_FAULT_MV          2000

// Pinch / obstruction stop (specs/008-pinch-stop). L_IS reports the roof-down
// drive (LPWM, GPIO4) the way R_IS reports roof-up. Wiring, same network:
//   L_IS -- 680R -- GND, and L_IS -- 10k -- GPIO2, with 1uF from GPIO2 to GND.
// GPIO2 is ADC1_CH1. Each IS pin is read only while its own side drives: in
// slow decay the other high side conducts in reverse, where IS is unspecified.
//
// While the actuator is driven, current at or above PINCH_*_MA for HOLD_MS
// means something is in the way (a hand, the roof jammed): stop at once. For
// the first BLANK_MS after a start or speed change the motor's inrush is
// allowed, and only INRUSH_MA trips -- so a start onto a trapped hand still stops.
//
// The *_MA values are PLACEHOLDERS, on the low (safe) side: a false stop is a
// nuisance, a missed pinch is an injury. Tune on the dock: read Current R / L
// on the web page through a whole open and close at the speed you use, then
// set each trip about 1.5x the highest running reading, and check that
// holding the roof by hand (gloved, with a stick first) stops it.
// Lower speed draws less stall current: tune at the slowest speed used.
#define BOARD_CURRENT_SENSE_L_PIN  2
#define BOARD_PINCH_BLANK_MS       300
#define BOARD_PINCH_INRUSH_MA      4000
#define BOARD_PINCH_EXTEND_MA      1500   // roof up, R_IS: lifting the roof
#define BOARD_PINCH_RETRACT_MA     1200   // roof down, L_IS: the hand-trap direction
#define BOARD_PINCH_HOLD_MS        100

// Open/close buzzer (specs/009-open-close-buzzer). An ACTIVE buzzer -- it
// sounds by itself when powered -- wired straight to the pin:
//   GPIO12 -- buzzer +, buzzer - -- GND. Pin high = sound.
// GPIO12 is not a strapping pin and is clear of flash/PSRAM and USB.
//
// "beep beep", pause, "beep beep", ... for as long as the roof is opening or
// closing; silent the moment it stops, for any reason. The pin is
// set to its strongest drive, about 40 mA: enough for a small 3.3 V active
// buzzer (most draw 20-30 mA). A louder or 5 V buzzer needs a transistor:
//   GPIO12 -- 1k -- NPN base, buzzer between 5 V and the collector, emitter to GND.
// FreeRTOS ticks at 100 Hz here: keep the times in multiples of 10 ms.
#define BOARD_BUZZER_PIN       12
#define BOARD_BUZZER_BEEPS     2
#define BOARD_BUZZER_BEEP_MS   120
#define BOARD_BUZZER_GAP_MS    120
#define BOARD_BUZZER_PAUSE_MS  640    // after the last beep: one cycle a second

// ===========================================================================
// Safety: the dead-man switch
// ===========================================================================
// A remote client must refresh its hold inside this window or the actuator stops.
// It bounds how far the actuator travels after a dropped Wi-Fi link, a closed
// laptop or a crashed app, so it is a mechanical-clearance number, not a
// networking one: raise it only if you have the travel to spare.
//
// Must stay well above the slowest client's refresh interval, and above
// BOARD_WIFI_SCAN_BUDGET_MS is not possible -- which is why wifi_link.h warns
// never to scan while the actuator is energised.
#define BOARD_SESSION_TIMEOUT_MS  1500
