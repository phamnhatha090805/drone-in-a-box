// Dock lift firmware: one linear actuator on a BTS7960 (IBT-2) driver plus a
// four-wire stepper, ESP32-S3. Pins and tunables are in board_config.h.
// Wiring: GPIO5 -> RPWM (extend), GPIO4 -> LPWM (retract), R_IS -> GPIO1 and L_IS -> GPIO2 (current), GPIO15-18 -> stepper IN1-IN4, GPIO12 -> active buzzer +, grounds common.
// Limit switches (NC, C -> GND), as LimitSwitchMotor.ino: GPIO9 stops the actuator
// drive on GPIO4 (r), GPIO10 stepper CCW (w), GPIO11 stepper CW (c). A stopped
// direction stays refused until the motor has moved the other way.
// The roof-up end (e) has no GPIO switch: the drive stops itself after
// BOARD_ROOF_UP_MS (scaled by speed, plus a margin) so the stepper is freed --
// unless current sensing on R_IS sees the built-in switch open first (spec 004).
//
// One mechanism, one supply, so one motor at a time: the firmware refuses the
// second while the first is energised. See `controller` and the README.
//
// Two clients, one command set:
//   serial console at 115200
//   Wi-Fi: join the AP "drone-in-a-box", open http://192.168.4.1/
//
//   e = extend, r = retract, s = stop (both motors)
//   5..9 = speed 50%..90%, 0 = full speed (100%); 1..4 clamp to 50%
//   c = stepper clockwise, w = stepper counter-clockwise, f = stepper off
//   d = toggle slow/fast decay, A/B = hold one pin high (diagnostic)
//
// This file is wiring only. The work lives in the components:
//   board_config/ every pin, radio name and tunable timing. Header only.
//   command/     byte -> command, duty and clamp arithmetic.
//                No ESP-IDF headers: unit tested on the host.
//   actuator/    the two PWM pins, LEDC, decay modes.
//   stepper_motor/ the four stepper GPIOs, stepped by timer, never blocking.
//   limit_switch/ three NC limit switch inputs, rising-edge interrupts.
//   controller/  the single command path both clients share.
//   auth/        request signing and replay window. No ESP-IDF headers.
//   secrets/     device key, replay high-water mark, Wi-Fi credentials in NVS.
//   session/     the dead-man switch, shared by every remote transport.
//   serial_io/   UART0 or native USB, whichever menuconfig selects.
//   wifi_link/   APSTA: own AP always up, joins a stored network too, mDNS.
//   ble_link/    NimBLE: pairing and Wi-Fi provisioning.
//   pair_button/ BOOT button: the physical gate on handing out the key.
//   webserver/   signed REST endpoints and the diagnostic page.
//
// See README.md. There is no position control: e and r run until s or a limit
// switch stops them.

#include <stdio.h>

#include "esp_timer.h"

#include "esp_err.h"

#include "auth.h"
#include "ble_link.h"
#include "command.h"
#include "controller.h"
#include "actuator.h"
#include "pair_button.h"
#include "secrets.h"
#include "serial_io.h"
#include "session.h"
#include "stepper_motor.h"
#include "webserver.h"
#include "wifi_link.h"

// Serial-only: reads an SSID and password and rejoins without a reboot.
// Implements task T11; BLE provisioning (T15) replaces it as the user-facing
// path, but this stays for service.
#define KEY_ROTATE_CONFIRM_MS  5000

static void provision_wifi(void)
{
    char ssid[SECRETS_SSID_MAX], pass[SECRETS_PASS_MAX];

    printf("\nSSID (blank to cancel): ");
    fflush(stdout);
    if (serial_io_read_line(ssid, sizeof(ssid), false) <= 0) {
        printf("cancelled\n");
        return;
    }

    printf("Password (blank for an open network): ");
    fflush(stdout);
    if (serial_io_read_line(pass, sizeof(pass), true) < 0) {
        printf("cancelled\n");
        return;
    }

    if (secrets_set_wifi(ssid, pass) == ESP_OK) {
        printf("stored -- joining \"%s\"\n", ssid);
        wifi_link_reprovision();
    } else {
        printf("could not store credentials\n");
    }
    fflush(stdout);
}

static void banner(void)
{
    printf("Ready: e/r/s, speed 5-9 (50-90%%), 0 = 100%%; 1-4 clamp to %d%%\n",
           SPEED_MIN_PCT);
    printf("Diag:  A = hold GPIO%d high (no PWM), B = hold GPIO%d high\n",
           BOARD_ACTUATOR_PIN_A, BOARD_ACTUATOR_PIN_B);
    printf("Decay: slow (brake off-phase). Press d to toggle fast/slow.\n");
    printf("Limit: GPIO%d stops the actuator on GPIO%d; GPIO%d stops w, GPIO%d stops c\n",
           BOARD_LIMIT_ACTUATOR_PIN, BOARD_LIMIT_ACTUATOR_GUARDS_PIN,
           BOARD_LIMIT_STEPPER_CCW_PIN, BOARD_LIMIT_STEPPER_CW_PIN);
    printf("       a stopped direction stays blocked until the motor moves the other way\n");
    printf("Up:    e stops when R_IS (GPIO%d) drops below %d mA for %d ms,\n",
           BOARD_CURRENT_SENSE_PIN, BOARD_ROOF_UP_STOP_MA, BOARD_ROOF_UP_SETTLE_MS);
    printf("       or after %d ms at 100%% (+%d%%) as a fallback\n",
           BOARD_ROOF_UP_MS, BOARD_ROOF_UP_MARGIN_PCT);
    printf("Pinch: stops at %d mA up (R_IS, GPIO%d) / %d mA down (L_IS, GPIO%d) for %d ms\n",
           BOARD_PINCH_EXTEND_MA, BOARD_CURRENT_SENSE_PIN,
           BOARD_PINCH_RETRACT_MA, BOARD_CURRENT_SENSE_L_PIN, BOARD_PINCH_HOLD_MS);
    printf("Buzz:  GPIO%d, beep beep until the roof has opened or closed\n", BOARD_BUZZER_PIN);
    printf("Step:  c = clockwise, w = counter-clockwise, f = off"
           " -- %d steps/rev at %d rpm\n", STEPPER_STEPS_PER_REV, STEPPER_RPM);
    printf("       pressing the other direction reverses it where it stands, no ramp\n");
    printf("       one motor at a time: the dock refuses either while the other runs\n");
    printf("PWM:   %lu Hz on %s\n",
           (unsigned long)actuator_pwm_freq(), serial_io_transport_name());
    printf("Web:   join \"%s\" then open http://192.168.4.1/\n", WIFI_AP_SSID);
    printf("Net:   W = set wifi, X = forget wifi, K = reveal device key\n");
    printf("Pair:  P = open the BLE pairing window for %d s, N N = new device key\n",
           BLE_PAIRING_WINDOW_S);
    printf("Auth:  API requires X-Dock-Nonce + X-Dock-Sig%s\n",
           secrets_key_is_new() ? " -- NEW KEY, dock has never been paired" : "");
    fflush(stdout);
}

void app_main(void)
{
    controller_init();                      // actuator off before anything can command it

    // Identity first: NVS, the device key, and the replay high-water mark. The
    // HTTP gate and the pairing flow are both meaningless without it.
    ESP_ERROR_CHECK(secrets_init());
    auth_init(secrets_hmac_sha256);
    controller_restore();                   // roof-up from before a reboot (spec 007)

    session_init();                         // dead-man, armed by any remote link
    serial_io_init();
    wifi_link_start();                      // AP always up; joins a stored net too
    webserver_start();
    ble_link_start();                       // pairing + provisioning over BLE
    pair_button_start();                    // BOOT button opens the pairing window
    banner();

    int64_t rotate_armed_ms = -1;           // first 'N' of a key rotation
    for (;;) {
        uint8_t c;
        char reply[CONTROLLER_REPLY_MAX];

        // Blocks until the RX interrupt delivers a byte. No polling, no delay.
        if (!serial_io_read_byte(&c)) {
            continue;
        }

        // Provisioning is interactive and serial-only, so it is handled here
        // rather than in the shared command path. The parse is still shared.
        const command_t cmd = command_parse(c);
        if (cmd.kind == CMD_PROVISION) {
            provision_wifi();
            continue;
        }
        if (cmd.kind == CMD_PAIR) {
            ble_link_open_pairing(BLE_PAIRING_WINDOW_S);
            continue;
        }
        // Key rotation locks every paired app out, so it takes 'N' twice
        // within KEY_ROTATE_CONFIRM_MS; any other byte disarms it (spec 006).
        const int64_t now_ms = esp_timer_get_time() / 1000;
        if (cmd.kind == CMD_ROTATE_KEY) {
            if (key_rotation_confirmed(now_ms, rotate_armed_ms, KEY_ROTATE_CONFIRM_MS)) {
                rotate_armed_ms = -1;
                const esp_err_t err = secrets_rotate_key();
                printf(err == ESP_OK
                       ? "new device key -- every app must pair again (BOOT, then Pair)\n"
                       : "key rotation FAILED -- the old key is still in use\n");
            } else {
                rotate_armed_ms = now_ms;
                printf("press N again within %d s to replace the device key\n",
                       KEY_ROTATE_CONFIRM_MS / 1000);
            }
            fflush(stdout);
            continue;
        }
        if (cmd.kind != CMD_IGNORE) {
            rotate_armed_ms = -1;
        }
        if (cmd.kind == CMD_FORGET_WIFI) {
            secrets_clear_wifi();
            wifi_link_reprovision();
            printf("wifi credentials cleared -- AP only\n");
            fflush(stdout);
            continue;
        }

        if (controller_handle(c, reply, sizeof(reply))) {
            printf("%s\n", reply);
            fflush(stdout);
        }
    }
}
