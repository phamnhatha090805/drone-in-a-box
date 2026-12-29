# drone_box

Bench firmware for a single linear actuator driven through a **BTS7960**
(IBT-2) H-bridge, plus a four-wire stepper, controlled over the serial console, a web
page or BLE. It is the first firmware step towards the dock controller: it
proves the actuator, the stepper, the driver modules and the ESP32-S3 PWM path
all work together before any state machine is built on top.

The two motors drive one mechanism from one supply, so the firmware runs
**one at a time** and refuses the second — see [The interlock](#the-interlock).

Target: **ESP32-S3**, **ESP-IDF v6.0.2**.

> Ported from [`../actuator_test/actuator_test.ino`](../actuator_test/actuator_test.ino)
> and [`../StepperMotorTest/StepperMotorTest.ino`](../StepperMotorTest/StepperMotorTest.ino).
> Behaviour is deliberately identical; see [Arduino parity](#arduino-parity).

## Hardware

### Actuator — BTS7960 (IBT-2)

| ESP32-S3 | BTS7960 | Notes |
| --- | --- | --- |
| GPIO5 | RPWM | Input A — "extend", roof up |
| GPIO4 | LPWM | Input B — "retract", roof down |
| — | R_EN, L_EN | Tied high (enabled) |
| GPIO1 | R_IS | Current sense, through 680 Ω to GND and 10 kΩ / 1 µF — see [Roof-up from current](#roof-up-from-current) |
| GPIO2 | L_IS | Same network — see [Pinch stop](#pinch-stop) |
| GND | GND | Must be common, or nothing works |

The BTS7960 takes its motor supply separately. With both inputs low it turns
both low-side switches on, so **stop brakes** rather than coasts. Earlier
builds used a ZK-5AD on the same two pins (D3/D2); some sections below still
describe what was found on it.

> **Pin caveat:** GPIO4/5 are `ADC1_CH3`/`ADC1_CH4`. Wi-Fi owns ADC2 on the S3,
> so ADC1 (GPIO1–10) is the only ADC available once SoftAP is running, and
> actuator position feedback will need those channels. Move the PWM outputs to
> GPIO38+ when the wiring is redone. Avoid GPIO19/20 (native USB) and
> GPIO26–37 (flash/PSRAM).

### Stepper

A four-wire stepper on its own driver (ULN2003, or an H-bridge pair), wired as
the `StepperMotorTest` sketch had it.

| ESP32-S3 | Driver | Notes |
| --- | --- | --- |
| GPIO15 | IN1 | Also `XTAL_32K_P` — moves if a 32 kHz crystal is ever fitted |
| GPIO16 | IN2 | Also `XTAL_32K_N` |
| GPIO17 | IN3 | |
| GPIO18 | IN4 | |
| GND | GND | Common with the ESP32 and the driver supply |

**200 steps/rev at 200 RPM**, full-step, either direction, both coils energised
in every phase —
the Arduino `Stepper` library's four-pin sequence, unchanged. Stopping
**releases all four pins** rather than holding the last phase: full-step would
otherwise sit at rated current indefinitely, heating the windings and the
driver for a holding torque this mechanism does not need. The shaft is
therefore free to be turned by hand when the stepper is off.

### Buzzer wiring

| ESP32-S3 | Buzzer | Notes |
| --- | --- | --- |
| GPIO12 | + | **Active** buzzer, high = sound — see [Buzzer](#buzzer) |
| GND | − | |

### Limit switches

Three normally-closed switches, ported from
[`../LimitSwitchMotor/LimitSwitchMotor.ino`](../LimitSwitchMotor/LimitSwitchMotor.ino).
Each is wired **C → GND, NC → the GPIO**, with the internal pull-up.

| ESP32-S3 | Switch | Stops |
| --- | --- | --- |
| GPIO9 | Actuator | The actuator while it is driven on **GPIO4** — `r` and the `B` raw hold (the sketch's `PWM_DOWN`) |
| GPIO10 | Stepper CCW | The stepper while it turns counter-clockwise (the sketch's "forward") |
| GPIO11 | Stepper CW | The stepper while it turns clockwise (the sketch's "backward") |

Closed reads low; pressed reads high. NC is deliberate: a cut or unplugged wire
reads as pressed, so a broken switch stops the motor instead of letting it run
into the end of travel.

> **Check the stepper mapping on the bench.** The sketch's "forward" walked the
> phase table backwards, which is counter-clockwise here — but only if the coils
> are wired as they were for the sketch. Press `w`, then hold the GPIO10 switch:
> the stepper must stop. If it is the GPIO11 switch that stops it, swap
> `BOARD_LIMIT_STEPPER_CCW_PIN` and `BOARD_LIMIT_STEPPER_CW_PIN`.

## Configuration

Every pin, radio name and tunable timing lives in one header:

```
components/board_config/include/board_config.h
```

Nothing else holds a value you are meant to change. The component headers keep
their own names — `WIFI_AP_SSID`, `STEPPER_RPM`, `SPEED_MIN_PCT` — but each is
defined from the `BOARD_*` value in `board_config.h`, so there is exactly one
place to edit and the components keep documenting their own contracts.

| Setting | What it is |
| --- | --- |
| `BOARD_ACTUATOR_PIN_A`, `BOARD_ACTUATOR_PIN_B` | The two PWM outputs to the driver |
| `BOARD_ACTUATOR_PWM_FREQ_HZ`, `BOARD_ACTUATOR_PWM_BITS` | Carrier frequency and duty resolution |
| `BOARD_STEPPER_IN1`…`IN4` | The four stepper driver inputs |
| `BOARD_STEPPER_STEPS_PER_REV`, `BOARD_STEPPER_RPM` | Stepper nameplate and run speed; together they set the step interval |
| `BOARD_LIMIT_ACTUATOR_PIN`, `BOARD_LIMIT_STEPPER_CCW_PIN`, `..._CW_PIN` | The three limit switch inputs (GPIO9, 10, 11) |
| `BOARD_LIMIT_ACTUATOR_GUARDS_PIN` | The actuator output (GPIO4) whose drive runs into the GPIO9 switch; the key it maps to is worked out from the two actuator pins |
| `BOARD_PAIR_BUTTON_GPIO`, `..._DEBOUNCE_MS` | The BOOT button that gates pairing |
| `BOARD_WIFI_AP_SSID`, `BOARD_WIFI_AP_PASSWORD` | The dock's own access point |
| `BOARD_WIFI_AP_CHANNEL`, `BOARD_WIFI_AP_MAX_CONN` | SoftAP radio settings |
| `BOARD_WIFI_HOSTNAME` | mDNS name, so the app can reach `dock.local` |
| `BOARD_WIFI_RETRY_MIN_MS`, `..._MAX_MS` | Station reconnect backoff |
| `BOARD_BLE_NAME_PREFIX` | Advertised name stem, e.g. `dock-3f8a` |
| `BOARD_BLE_PAIRING_WINDOW_S` | How long the pairing window stays open |
| `BOARD_BLE_UUID_BASE` | The 15 shared bytes of the five service UUIDs |
| `BOARD_SPEED_MIN_PCT` | Stall floor; slower requests clamp up to it |
| `BOARD_CURRENT_SENSE_PIN`, `..._OHMS`, `BOARD_BTS7960_K_ILIS` | R_IS input (GPIO1), its resistor to GND, and the driver's sense ratio |
| `BOARD_ROOF_UP_BLANK_MS`, `..._RUN_MA`, `..._STOP_MA`, `..._SETTLE_MS` | Roof-up from current: blanking, "running", "stopped" and how long stopped (**set RUN/STOP from the web reading**) |
| `BOARD_IS_FAULT_MV` | IS voltage that means a driver fault, not load |
| `BOARD_ROOF_UP_MS`, `BOARD_ROOF_UP_MARGIN_PCT` | Roof-up stroke time at 100 % (**measure it**; 10 s is a placeholder) and the margin added before the auto-stop |
| `BOARD_SESSION_TIMEOUT_MS` | Dead-man switch window |

Two rules keep the file usable:

* **Plain integers and string literals only — no `#include`, no ESP-IDF enums
  such as `GPIO_NUM_4` or `LEDC_TIMER_0`.** That is what lets `command` and
  `auth` include it and still build with the host compiler in `test/host`, with
  no board and no IDF. Where a configured number has to become a driver enum —
  `BOARD_ACTUATOR_PWM_BITS` → `LEDC_TIMER_8_BIT` — the `#if` ladder that does
  it lives in `actuator.c`, and an unhandled value is a compile error rather than a
  silent fallback.
* **Buffer sizes and protocol constants do not belong here.** `AUTH_SIG_LEN`,
  `WIFI_SSID_TEXT_MAX`, `CONTROLLER_REPLY_MAX` and the canonical-form limits
  stay with the code that has to agree with the clients about them. Changing a
  value in `board_config.h` must never change the wire format.

There are deliberately **no station credentials** in the file. The network the
dock joins is provisioned at runtime — over the serial console, or over an
encrypted BLE link — and kept in NVS by `secrets`, so a Wi-Fi password never
enters this repository and differs per unit.

## Build, flash, monitor

```bash
. ~/.espressif/tools/activate_idf_v6.0.2.sh
idf.py -p /dev/cu.usbmodem5B8E1411611 flash monitor
```

VS Code, once per laptop: copy the shared settings, then pick your own port
and ESP-IDF in the ESP-IDF extension. It writes them into `settings.json`,
which git ignores, so every laptop (macOS, Windows, Linux) keeps its own.

```bash
cp .vscode/settings.example.json .vscode/settings.json
```

Change a setting for everyone in `settings.example.json`, not in `settings.json`.

In VS Code, use **Build, Flash and Monitor** (🔥) — it sequences the port
handoff. A separate Serial Monitor holding the port makes flashing fail with
`Resource busy`; stop it first.

### Console transport

The console follows `menuconfig` → *Component config* → *ESP System Settings* →
*Channel for console output*:

| Setting | Use when the cable is in | Transport |
| --- | --- | --- |
| `UART` (default) | the board's UART-bridge port (CH343/CP2102) | UART0, 115200 |
| `USB Serial/JTAG` | the S3's native USB port | native USB |

`main.c` compiles against whichever is selected — no source edits needed.
The default lives in [`sdkconfig.defaults`](sdkconfig.defaults).

> `sdkconfig.defaults` is only read when `sdkconfig` does not exist. After
> changing it, **delete `sdkconfig`** and rebuild, or the change is ignored.

## Commands

| Key | Action |
| --- | --- |
| `e` | Extend — PWM on GPIO5, GPIO4 low |
| `r` | Retract — PWM on GPIO4, GPIO5 low |
| `s` | Stop — both pins low (brakes on the BTS7960), **and the stepper off** |
| `5`–`9` | Speed 50 %–90 % |
| `0` | Full speed (100 %) |
| `1`–`4` | Clamped to 50 % — below that the actuator stalls under load |
| `c` | Stepper on, **clockwise** — turns continuously until stopped |
| `w` | Stepper on, **counter-clockwise** |
| `f` | Stepper **off** — stops and releases the coils |
| `d` | Toggle decay mode (slow ⇄ fast) |
| `A` | Diagnostic: hold GPIO5 at full scale, GPIO4 low |
| `B` | Diagnostic: hold GPIO4 at full scale, GPIO5 low |

Anything else is ignored, including CR and LF. Each accepted command echoes the
duty LEDC actually holds, e.g. `Direction: e, speed: 100%  [A=256 B=0]`.

`c`, `w`, `f` are clockwise, counter-clockWise, oFf. Pressing the direction it
is already turning reports its state (`Stepper: on clockwise, 200 rpm, 4521
steps`), so it doubles as the query key; pressing the **other** direction
reverses it where it stands.

Two letters that were rejected, because the typo matters more than the
mnemonic. Not `o` for "on": `o` and `0` are one keystroke apart and `0` means
full speed. Not `n`/`m` for the two directions: they are keyboard neighbours,
and the slip that reverses a running motor is the one worth designing out.
`c` and `w` are three keys apart.

### Reversing

Either direction command starts the stepper from idle. Pressing the opposite
one while it runs **reverses it in place**: the phase sequence is simply walked
the other way from whatever phase it is on, so there is no timer to restart and
no re-energising.

There is no ramp, which is the honest cost — an abrupt reversal under load can
slip steps, and being open-loop, nothing here detects that. The step counter
keeps counting up through a reversal rather than winding back, because what it
answers is "how long has this been turning"; with no feedback there is nothing
to call a position.

Which way the shaft actually goes depends on the coil wiring and which end you
look at. If `c` and `w` come out swapped, **swap one coil pair at the driver**
(IN1 with IN2, say) rather than editing the phase table — the table is the
Arduino library's and is the one thing in there that should not drift.

## The interlock

The actuator and the stepper drive one mechanism from one supply, so **exactly
one of them may be energised at a time**. The firmware enforces that itself
rather than trusting a client to:

| State | Then | Result |
| --- | --- | --- |
| Stepper running | `e`, `r`, `A`, `B` | `Stepper is running -- press f to stop it first` |
| Actuator energised | `c`, `w` | `Actuator is energised (e, A=256 B=129) -- press s first` |
| Either | `s` | Stops **both** |
| Either | `f`, `d`, speed keys | Allowed — none of them energises anything |

Three decisions worth keeping:

**It refuses rather than taking over.** A command that stopped the other motor
to get its turn would mean one mistyped key could halt a lift mid-travel. The
operator is told what is in the way
and stops it deliberately.

**`s` is never blocked, and it stops everything.** An operator reaching for
STOP does not care which motor is turning, and `s` is the byte every client's
STOP button sends — including the one the dead-man fires. Blocking it to
protect the interlock would be the one failure that matters.

**The rule lives in one place.** `controller_handle()` is the single path for
serial, HTTP and BLE, so the gate sits at the top of it and covers all three at
once. Which side a command falls on is decided by
`command_energises_actuator()` and `command_energises_stepper()` in the
hardware-free `command` component, so the rule itself is under host test
(U17–U19) rather than only on the bench.

> The actuator half of the test is `actuator_is_driving()`, not
> `actuator_direction() != 's'`. `actuator_hold_raw()` (the `A`/`B` diagnostic)
> holds one input at full scale while leaving the direction reading `'s'`, so
> the direction alone calls a raw hold "stopped" — and the interlock has to be
> true to the pins, not to the label.

The dead-man switch covers both motors for the same reason it covers one: a
browser tab closed mid-cycle leaves whichever motor is turning unwatched, so
`session/`'s tick watches the stepper too and `controller_emergency_stop()`
stops both. `/api/scan` likewise refuses while *either* motor runs.

### Open and close (spec 007)

On top of "one at a time", two rules keep the stepper and the roof out of each
other's way ([spec](../../specs/007-open-close-interlock/spec.md); the state
diagram is in the app's `specs/004-open-close-interlock`):

| Rule | Refused | Reply |
| --- | --- | --- |
| The stepper turns only with the roof at the top | `c`, `w` while the roof-up latch is clear | `Blocked: roof not up -- extend until current sensing sees the top` |
| The roof closes only with the stepper parked (GPIO10, its CCW end, pressed) | `r`, raw `B` | `Blocked: stepper not parked -- turn CCW (w) until the GPIO10 switch stops it` |

"At the top" is the roof-up latch that current sensing sets (spec 004). The
up-timer stop does not set it, so after a timer stop the stepper stays refused:
retract a little and extend again. `s`, `f`, `e`, speed and decay are never
refused by these rules. The decision is `open_close_interlock()` in `command`
(U40).

**The latch survives a reboot.** It is saved in NVS (`controller:roof_up`)
whenever it changes -- once per open, once per close, from a task of its own
so no motor path waits for flash -- and restored at boot unless GPIO9, the down
switch, is pressed (U41). Without that, a reboot with the roof up and the
stepper out would lock the box: no stepper without the roof up, no closing
without the stepper parked, and Extend at the top draws no current for
current sensing to see.

> GPIO10 is normally closed: a cut wire reads "pressed", which stops a CCW turn
> (safe) but also allows closing with the stepper anywhere. Check that wire on
> the bench (S25).

## Limit switches

The switches behave as in
[`../LimitSwitchMotor/LimitSwitchMotor.ino`](../LimitSwitchMotor/LimitSwitchMotor.ino),
the sketch tested on the dock, with one addition: **once a switch has stopped a
motion, that motion stays blocked until the motor has moved the other way.**
The requirements are in
[`specs/002-limit-switch-parity`](../../specs/002-limit-switch-parity/spec.md).

| Switch | Stops and blocks | Released by | A blocked start says |
| --- | --- | --- | --- |
| GPIO9 actuator | `r`, `B` — the drive on GPIO4 | `e` or `A` | `Blocked: actuator limit reached -- extend (e) to move off it` |
| GPIO10 stepper CCW | `w` | `c` | `Blocked: stepper-ccw limit reached -- turn the other way to move off it` |
| GPIO11 stepper CW | `c` | `w` | `Blocked: stepper-cw limit reached -- turn the other way to move off it` |

**There is no position control.** `e` and `r` run until you press `s` or a
switch stops them; `h`, `t`, `+`, `-` and `p` are gone. The GPIO5 end of the
actuator has no GPIO switch, as in the sketch: the actuator's own built-in end
switch ends that travel. See [Roof-up auto-stop](#roof-up-auto-stop) for how the
stepper is freed there.

Three layers, all in `controller`, so serial, web and BLE are covered alike:

**Stop the run** — the sketch's `attachInterrupt(..., RISING)` and the check in
`loop()`. Each switch has a rising-edge interrupt; the ISR only sets a bit for
the limit task, as the sketch's ISR only sets a flag. The task takes the
controller's lock and stops the motor if the guarded motion is under way. A
press of any length is caught, and nothing polls.

**Refuse the start while pressed** — the sketch's `digitalRead(...) == HIGH`
check in `actuatorDown()`, `stepperForward()` and `stepperBackward()`.

**Keep refusing after the switch releases** — the addition. A mechanism that
eases back a hair off its switch would otherwise let the same key drive it
further into the end stop. The block survives any number of retries from any
client and lifts only when the motor actually starts the other way. A reboot
clears it; a switch still pressed at boot is then refused by its level.

**Bound to the pin, not the key.** The sketch stops `PWM_DOWN`, GPIO4.
`BOARD_LIMIT_ACTUATOR_GUARDS_PIN` says the same here, and the firmware works
out from `BOARD_ACTUATOR_PIN_A`/`_B` which keys that is. Swap the two actuator
pins and the guard follows the pin; a guard pin on neither does not compile.

The rule itself — which command is which motion, what blocks it, what releases
it — is in the hardware-free `command` component under host test (U20–U26).
The status JSON carries `limitActuator`/`limitCcw`/`limitCw` (pressed now) and
`blockedActuator`/`blockedCcw`/`blockedCw` (stopped by its switch, not yet
released); the web page shows both in its **Limits** row.

## Roof-up auto-stop

The roof-up end (`e`, GPIO5) has no switch the ESP32 can read: the actuator's
built-in switch cuts the motor, but the firmware would keep driving GPIO5 and
the interlock would keep refusing the stepper until someone pressed STOP. So
the firmware stops that drive by itself after a full stroke's time:

    BOARD_ROOF_UP_MS × 100 / speed % × (100 + BOARD_ROOF_UP_MARGIN_PCT) / 100

12 s at 100 %, 24 s at 50 % with the shipped values. Then it prints
`Up: auto-stop after N ms -- roof assumed up, actuator stopped`, and `c`/`w`
start without STOP. The web Direction row counts down (`extending · auto-stop in 7 s`).

- Every `e`, raw `A` or speed key while going up restarts the timer at full
  length; `s`, `r`, raw `B` and the dead-man cancel it.
- Nothing is latched: `e` again just drives up for another full time, and the
  built-in switch holds it at the top.
- **It is a timer, not a sensor.** If the roof is slower than the time plus
  margin, the drive stops short and the stepper is allowed. **Measure
  `BOARD_ROOF_UP_MS`**: time the roof from fully down to fully up at 100 %,
  put the figure in `board_config.h`, rebuild, then check at 50 % (R03).

With current sensing working (next section) the roof normally stops on current
first, and this timer is only the fallback. The design and options are in
[`specs/003-roof-up-end-signal`](../../specs/003-roof-up-end-signal/spec.md).

## Roof-up from current

The BTS7960's **R_IS** pin reports the current of the roof-up drive (RPWM).
When the actuator's built-in switch opens at the top, that current collapses
while the firmware is still driving. So, while the roof goes up:

1. The first `BOARD_ROOF_UP_BLANK_MS` after a start or speed change are ignored.
2. Running current (≥ `RUN_MA`) must have been seen — a loose R_IS wire reads 0
   and must never look like "roof up".
3. Current then below `STOP_MA` for `SETTLE_MS` → `Limit: roof up (current dropped) -- actuator stopped`.
   The stepper is free at once, and `e` is blocked
   (`Blocked: roof-up reached -- retract (r) to move off it`) until `r` has run.
4. An IS reading at `BOARD_IS_FAULT_MV` or above is the driver's own fault
   signal → `Driver fault (IS high) -- actuator stopped`.

The timer in [Roof-up auto-stop](#roof-up-auto-stop) stays as the fallback.

```
 R_IS ──┬── 680 Ω ── GND          V = I_motor / 8500 × 680  →  80 mV per amp
        └── 10 kΩ ──┬── GPIO1     RC averages the 20 kHz PWM; 10 kΩ limits pin current
                    1 µF
                    GND           L_IS: same network to GPIO2, see Pinch stop
```

ADC continuous mode (DMA) samples at 2 kHz; the frame interrupt wakes a task
every 32 ms, so nothing polls. The web Status table shows **Current** as
`mA (IS mV)` all the time. **`RUN_MA` (600) and `STOP_MA` (250) are
placeholders:** watch the Current row while the roof goes up and once it is at
the top, then set them between those two readings. If the reading is about
half what you expect, the IBT-2 may already have a resistor on R_IS — measure
R_IS → GND unpowered and fix `BOARD_CURRENT_SENSE_OHMS`.

The rule is host tested (U29–U34); the design is in
[`specs/004-roof-up-current-sense`](../../specs/004-roof-up-current-sense/spec.md).

## Pinch stop

If something (a hand, a jammed roof) blocks the actuator, its current climbs
towards stall. Whichever way it is driven, the firmware stops it when the
**driving side's** current stays at or above the trip level for
`BOARD_PINCH_HOLD_MS` (100 ms):
`Pinch: <mA> mA while driving B (down) -- actuator stopped`.

| Direction | Read on | Trip level |
| --- | --- | --- |
| `e` / `A` — roof up (RPWM) | R_IS → GPIO1 | `BOARD_PINCH_EXTEND_MA` |
| `r` / `B` — roof down (LPWM) | L_IS → GPIO2 | `BOARD_PINCH_RETRACT_MA` |

```
 L_IS ──┬── 680 Ω ── GND
        └── 10 kΩ ──┬── GPIO2 (ADC1_CH1)
                    1 µF
                    GND
```

Only the driving side is read: in slow decay the other high side conducts in
reverse, where the BTS7960 does not specify IS. For `BOARD_PINCH_BLANK_MS`
after a start, reversal or speed change, the motor's inrush is allowed and only
`BOARD_PINCH_INRUSH_MA` trips, so starting onto a trapped hand still stops.
Blanking restarts only when the duties change, so repeating a key does not
keep it lenient. Both IS pins also stop the actuator at the driver's fault
level. The stop is a plain stop (brake); the next `e`/`r` is allowed, so the
roof can be moved off whatever was caught.

**The trip levels are placeholders, set low on purpose.** Tune them with the
**Current** row on the web page (`R … · L …`): run a full open and close at the
slowest speed you use, note the highest running reading per direction, and set
each trip to about 1.5× that, below the stall current. Then run P01–P05.
At the bottom, if the roof seats hard before GPIO9 trips, the pinch stop can
fire there; set the switch to trip first.

Host tested (U43–U46); the design is in
[`specs/008-pinch-stop`](../../specs/008-pinch-stop/spec.md).

## Buzzer

Spec [009](../../specs/009-open-close-buzzer/spec.md). An active buzzer on
GPIO12 goes **beep beep, pause, beep beep, …** (2 × 120 ms, 120 ms apart, then
640 ms: one cycle a second) for as long as the roof is opening or closing, and
goes silent the moment it stops: at the top, at the bottom (GPIO9), on `s`, a
pinch stop, a driver fault or the dead-man. A reversal restarts the cycle.

The buzzer follows the actuator's duties, not the keys. They are checked after
every command — console, web page and app all go through `controller_handle()`,
so a start is heard at once — and on every current-sense frame, which catches
every stop within 32 ms without a hook in each stop path. So a refused command,
a repeated key, a speed change and the stepper make no sound of their own.

The beeps never hold up the roof: `buzzer_start()` / `buzzer_stop()` only
notify the buzzer task, which plays the cycle on its own. Count and timing are
`BOARD_BUZZER_*` in `board_config.h`.

Wired straight to the pin, the buzzer draws its current from GPIO12, which is
set to its strongest drive (about 40 mA). That suits a small 3.3 V active
buzzer. A 5 V or louder buzzer needs a transistor: GPIO12 → 1 kΩ → NPN base,
the buzzer between 5 V and the collector, the emitter to GND.

## Web UI

The board runs its **own access point**, so no network infrastructure is needed
— which matters because the dock lives on a moving vehicle, and because at a
demo the assessor just joins it from their own phone with nothing to install.

The dock runs **APSTA**: its own access point is always up, *and* it joins a
stored network when one is in range. Station mode is strictly additive —
losing the hotspot can never make the dock unreachable, which is the whole
reason the AP is unconditional.

| | |
| --- | --- |
| Own AP | `drone-in-a-box` / `liftmotor`, always at `http://192.168.4.1/` — both in `board_config.h` |
| Joined network | whatever you provision; the app finds it as `dock.local` |
| Hostname | `dock` (mDNS, advertised on both interfaces) |

Provision from the serial console:

| Key | Action |
| --- | --- |
| `W` | Set the Wi-Fi network — prompts for SSID then password (masked). **Needs the terminal's line ending set to LF**; with "None" the prompt never completes |
| `X` | Forget it and go back to AP only |
| `K` | Print the device key, for the bench client |
| `P` | Open the BLE pairing window for 60 s |
| `N` | Replace the device key — press twice within 5 s. Every app must pair again (BOOT, then Pair); bonds, Wi-Fi and the nonce are kept. Serial only |

Credentials live in NVS and survive power cycles. A failed join retries with
backoff from 1 s up to 30 s and never gives up, so a hotspot switched on later
is picked up without a reboot.

Joining your phone's hotspot is the useful case: the dock gets a network, and
**your phone keeps its cellular data** — the problem that made the dock's own
AP awkward to use from a phone in the first place.

The page has four control groups — **Position** (home, step, top), **Manual**
(retract, STOP, extend), **Stepper** (**↻ Clockwise** / **↺ Counter** /
**Turn off**) and **Speed** — plus a status table and the Wi-Fi setup card.

Only the direction the stepper is already turning greys out, so the other
button stays live and is how you reverse it.

The interlock is reflected in the buttons as well as enforced by the dock:
while the stepper runs, the actuator buttons grey out, and while the actuator
is energised, **Turn on** does. That is advisory only — the firmware is the
authority, a client that ignores it gets the refusal anyway, and the greying
uses the same set the dock blocks. **STOP is never disabled, by this or by
anything else on the page**, and it stops both motors.

| Endpoint | Method | Auth | Purpose |
| --- | --- | --- | --- |
| `/` | GET | no | The setup and control page (embedded in the binary, no filesystem) |
| `/api/pair` | GET | **window + AP** | Hands over the device key; see below |
| `/api/net` | GET | yes | Which network the dock is on |
| `/api/wifi?ssid=…&password=…` | POST | yes | Join a network, without a reboot |
| `/api/status` | GET | **yes** | Current state as JSON; an authorised poll is the heartbeat |
| `/api/cmd?c=X` | POST | **yes** | Apply one command byte, returns the new state |
| `/api/nonce` | GET | no | Current replay high-water mark, so a client can pick its next nonce |

### Authorisation

Every API request carries two headers:

```
X-Dock-Nonce: 1734
X-Dock-Sig:   <base64 HMAC-SHA256 over the canonical string>
```

The signature covers method, path, query and nonce, so none can be altered in
flight; the nonce must exceed everything already accepted, so a captured
request cannot be replayed. See `components/auth/` and spec FR1/FR2.

The device key is generated on first boot by `esp_fill_random()` and stored in
NVS. It is never in source and never in git. `/api/nonce` is deliberately open:
the high-water mark is not a secret, and a client needs it to choose a usable
nonce after reinstalling.

**Stop is not privileged.** An open stop endpoint would let anyone in range
block drone recovery; physical safety is a wired E-stop.

### Pairing, and why it is a button

Open the page, press **BOOT** on the board, tap **Pair**. The browser stores the
key and signs its own requests from then on — no key is ever typed.

`/api/pair` has two gates, and neither alone is sufficient:

| Gate | Why |
| --- | --- |
| A pairing window, opened only by the **BOOT button** | Something nobody in radio range can do remotely |
| The caller is on the dock's **own AP**, not a joined network | A device on your home Wi-Fi has no business taking the key |

Note what is deliberately *not* a gate: **knowing the Wi-Fi password**. It is a
compile-time constant in this repository, shared by every dock built from it, so
"is on our network" proves nothing. A physical button press does.

The window closes on the first successful handover, and the same window serves
BLE pairing — `secrets` owns it, because both transports hand the key over.

### The page signs its own requests

`crypto.subtle` is only exposed in **secure contexts**, and the dock serves plain
HTTP, so the page cannot use it. It carries its own HMAC-SHA256 instead, which
makes it the **fourth** implementation of the wire format — alongside `auth.c`,
`dock_cli.py` and `DockCrypto.kt`. All four are cross-checked against one set of
vectors by `tools/check-wire-format.sh`.

### Wi-Fi setup is in the page

The form posts to `/api/wifi`, signed. Credentials travel in the **signed query**
rather than a request body: the signature covers method, path and query, so a
body would be alterable in flight. They are never logged. `W` and `X` on the
serial console still work as the service path.

**The web client sends the same single-character commands as the serial
console.** Both land in `controller_handle()`, so there is exactly one place
where a command changes the machine's state, and `command_parse()` — the part
under host unit test — is shared by both. Adding a third client (the KMP app)
means writing a client, not reinterpreting what `e` means.

## BLE pairing and provisioning

The dock advertises the service UUID `…5e01` in its advert and its name,
**`dock-xxxx`** (last two bytes of its BLE address), in the scan response:
both together are 32 bytes, one more than an advert holds, and putting them in
one packet left the dock advertising with neither (spec 005). It keeps
advertising while a second connection is free, and keeps bonds in NVS, so a
paired phone reconnects after a reboot with no prompt. It has one custom GATT
service.

**Who gets what** (spec 006):

- **Bonds are made only while the pairing window is open** (BOOT or `P`). A
  phone that pairs with the window shut gets an encrypted link and no bond: it
  cannot read status, gets no notifications, and cannot push a bond out of the
  store (three at most).
- **Status goes only to bonded links.** Anything else is refused with `0x02`.
- **A phone that forgot the dock** pairs again only with the window open; then
  its old bond is replaced. With the window shut it is refused and the bond kept.
- **A link that makes no authorised write for 10 s is dropped**
  (`BOARD_BLE_IDLE_DROP_MS`), except while the window is open. The app writes a
  signed heartbeat every 400 ms while open, so only an idle phone is dropped and
  the two connection slots stay free for the operator.

| Characteristic | Access | Payload |
| --- | --- | --- |
| Pairing `…5e02` | read, encrypted | the 32-byte device key — only while the window is open |
| Provision `…5e03` | write, encrypted + **signed** | `ssid\0password` |
| Command `…5e04` | write, encrypted + **signed** | one command byte |
| Status `…5e05` | read + notify, encrypted + **bonded** | the same JSON as `/api/status` |

### Signed BLE writes

Writes are framed **`nonce (8 bytes, little-endian) ‖ signature (32) ‖ payload`**,
signed exactly like an HTTP request but over the raw payload bytes. A write that fails
the signature or the nonce window is refused with ATT **`0x80`**, an
application error. It used to be `0x05` "insufficient authentication", which
iOS answers by starting a pairing: on every refusal, so after every dock reboot
(spec 005, G9). The console line gives the nonce, the mark and which check failed.

**Link encryption is not enough on its own.** The dock pairs "just works", so
any device in range can obtain an encrypted link — `WRITE_ENC` means "any
encrypted link", not "my app". Only a client that received the device key
through the pairing window can sign, so the signature is what actually enforces
"only my app", on BLE exactly as on Wi-Fi.

The payload is signed as **bytes, not as a C string**: Wi-Fi credentials are
`ssid\0password`, and a `strlen`-based canonical form would sign the SSID and
leave the password unprotected — an attacker could swap it for a network they
control. Covered by host tests A13–A15.

A command write is answered by a **notify on the status characteristic** to
every subscribed connection. The notify is cut to MTU − 3 bytes, so the app
reads status instead. A status read longer than one packet is served from one
snapshot taken at offset 0, so its packets never mix two moments. The app's
heartbeat, a signed `0x00`, is accepted and printed nowhere. An authorised write also
pets the dead-man, so `session/` covers BLE identically to Wi-Fi: lose the
link mid-move and the actuator stops.

**Pairing is opened from the serial console with `P`, never remotely.** Opening
it over the network would let an attacker create their own way in. The window
is 60 s and **closes on the first successful read** — the app needs the key once,
and leaving it open afterwards widens the hole for nothing. "One read" is one
long read: at the default MTU the 32 bytes take a Read and a Read Blob, and the
blob is served to the same connection only.

Provisioning over BLE solves a chicken-and-egg problem: handing over
credentials for a network the dock has not joined yet. BLE needs no network,
and its link encryption keeps the Wi-Fi password off the air in the clear. The
dock rejoins immediately, without a reboot.

> **Pairing is "just works".** The dock has no display or keypad, so there is no
> passkey to confirm. The link is encrypted and bonded but **not authenticated**:
> an attacker in range *during the window* could man-in-the-middle it. That is
> why the window is short, operator-opened and one-shot. It is listed in the
> spec's non-goals rather than hidden.

### Bench client

Phase 1 cannot be tested with `curl` alone — valid requests need a signature.
[`tools/dock_cli.py`](tools/dock_cli.py) signs them. Stdlib only, no install.

```bash
# press 'K' on the serial console to print the device key, then:
export DOCK_KEY=<64 hex chars>
tools/dock_cli.py selftest          # W13-W17, moves nothing
tools/dock_cli.py cmd e --yes       # signed command, DOES move the actuator
tools/dock_cli.py deadman --yes     # starts a move, then goes silent
tools/dock_cli.py blesign cmd e     # hex for a signed BLE write
```

`blesign` prints the exact bytes to paste into a BLE app such as nRF Connect,
so the BLE cases are testable before the KMP app exists. It takes its nonce
from the dock over Wi-Fi — APSTA keeps the AP up even when BLE is the transport
under test.

`selftest` prints a PASS/FAIL line per case, so it drops straight into the test
report. Its `canonical()` mirrors `auth_canonical()` and is asserted against the
same vector as `test_canonical_is_length_prefixed` — if the firmware's canonical
form ever changes, the client fails loudly rather than silently mis-signing.

> `K` prints the device key over serial. It needs physical USB access, which the
> spec puts out of scope, but it is a deliberate hole that the BLE pairing
> window (task T14) replaces.

### The heartbeat is a dead-man switch

An authorised poll of `/api/status` **is** the heartbeat. If a client that has
been polling goes quiet for more than `SESSION_TIMEOUT_MS` (1500 ms) while the
actuator is energised, the firmware stops it itself.

This lives in `components/session/`, not in the webserver, because BLE needs the
identical guarantee — it moved before BLE arrived rather than being duplicated
afterwards. A link arms itself on its first authorised message; the stop fires
only when every armed link has gone quiet, so two clients watching at once
behave sensibly. **Only an authorised message pets it**, or a stranger could
hold the dead-man open after the operator walked away.

Serial deliberately does not arm it: a cable means someone is physically at the
bench, and a technician must not have the actuator stopped by a timer.

This is not optional for remote control of something that moves. A browser tab
*will* be closed mid-cycle, a laptop lid *will* be shut, a phone *will* walk out
of range — and without this the actuator keeps driving. The firmware is
authoritative; the client is never trusted to send the stop.

The watchdog stays disarmed until a web client has polled at least once, so a
serial-only session is unaffected.

> Credentials are compile-time constants in `components/webserver/include/webserver.h`.
> This is an open bench network with no authentication on the endpoints: anyone
> on the AP can drive the actuator. Fine for a bench and a demo, not fine for
> anything mounted on a vehicle in public.

## Code structure

```
main/main.c              wiring only: init the parts, pump the serial loop
components/
  board_config/          every pin, radio name and tunable timing (header only)
  command/               byte -> command, duty and clamp arithmetic
  actuator/              the two PWM pins, LEDC, decay modes
  stepper_motor/         the four stepper GPIOs, stepped by timer
  limit_switch/          three NC limit switch inputs, rising-edge interrupts
  controller/            the one command path every client shares
  auth/                  request signing, canonical forms, replay window
  secrets/               device key, replay high-water mark, Wi-Fi creds in NVS
  session/               the dead-man switch, shared by every remote transport
  serial_io/             UART0 or native USB, whichever menuconfig selects
  wifi_link/             APSTA: own AP always up, joins a stored network, mDNS
  ble_link/              NimBLE: pairing and Wi-Fi provisioning
  pair_button/           BOOT button: the physical gate on handing out the key
  webserver/             signed REST endpoints and the embedded control page
managed_components/
  espressif__mdns/       fetched by the component manager, for dock.local
```

`espressif/mdns` is the one external dependency, declared in
`components/wifi_link/idf_component.yml` and pinned in `dependencies.lock`.
`wifi_link.c` includes it behind `#if __has_include("mdns.h")`, so a build
without it still comes up — it just prints *"mDNS unavailable in this build —
use the IP address"* instead of answering to `dock.local`.

The split is along one line: **`command/` and `auth/` touch no hardware and
include no ESP-IDF headers.** They are plain C and compile with a bare `gcc`,
so everything that can be got wrong by reasoning — the duty full-scale
correction, the stall-floor clamp, the limit-switch latch, the parse table, the canonical
forms, the replay window — is unit tested on a host with no board attached. See
[Unit tests (host)](#unit-tests-host). Everything that needs a chip lives in
the other components.

That is the seam the dock controller will need for its unit-test deliverable,
and it exists now rather than being retrofitted later.

`board_config/` is a third kind: a header and nothing else. It includes
nothing, links nothing and declares no functions, which is what lets the two
host-testable components read their tunables from it without giving up the
property that makes them testable.

| Component | Public API | Depends on |
| --- | --- | --- |
| `board_config` | `BOARD_*` constants only; no code, no link dependency | nothing |
| `command` | `command_parse()`, `command_energises_actuator/stepper()`, `speed_clamp()`, `speed_is_clamped()`, `speed_to_duty()`, `command_motion()`, `limit_allows()` and the latch, `command_url_decode()` | `board_config` |
| `actuator` | `actuator_init/set/hold_raw/set_slow_decay/slow_decay/is_driving`, duty, frequency and pin-name getters | `command`, `board_config`, LEDC, GPIO |
| `stepper_motor` | `stepper_motor_init/start/stop/running/dir/dir_name/steps` | `board_config`, GPIO, `esp_timer` |
| `limit_switch` | `limit_switch_init/pressed/name` | `board_config`, GPIO |
| `controller` | `controller_init/handle/status_json/emergency_stop/reveal_key` | `command`, `actuator`, `stepper_motor`, `limit_switch`, `secrets` |
| `auth` | `auth_init()`, `auth_canonical()`, `auth_canonical_blob()`, `auth_verify()`, `auth_verify_blob()`, `auth_nonce_acceptable()`, `auth_equal_ct()` | nothing |
| `secrets` | `secrets_init/device_key/key_is_new/rotate_key`, nonce high-water, Wi-Fi get/set/clear, pairing window, `secrets_hmac_sha256()` | `auth`, `board_config`, NVS, mbedTLS |
| `session` | `session_init()`, `session_touch()`, `session_any_live()` | `controller`, `actuator`, `stepper_motor`, `board_config`, `esp_timer` |
| `serial_io` | `serial_io_init/read_byte/read_line/transport_name` | UART, USB-Serial-JTAG |
| `wifi_link` | `wifi_link_start/reprovision/station_joined/station_ip/scan/auth_name` | `secrets`, `board_config`, `esp_wifi`, `esp_netif` |
| `ble_link` | `ble_link_start/open_pairing/close_pairing/pairing_open` | `auth`, `command`, `controller`, `secrets`, `session`, `wifi_link`, `board_config`, NimBLE (`bt`) |
| `pair_button` | `pair_button_start()` | `secrets`, `board_config`, GPIO, `esp_timer` |
| `webserver` | `webserver_start()` | `auth`, `command`, `controller`, `actuator`, `stepper_motor`, `secrets`, `session`, `wifi_link`, `esp_http_server`, mbedTLS |
| `main` | `app_main()` | all of them |

Two components own a decision the rest defer to. `controller_handle()` is a
single switch over `cmd_kind_t` and **returns** its reply rather than printing
it, so the serial loop can print it, the HTTP handler can put it in a response
and `ble_link` can notify it on a characteristic. Adding a command means one
enum value, one line in `command_parse()`, and one case — and the parse half is
testable without hardware. Being the single path is also what makes the
actuator/stepper interlock enforceable in one `if`, at the top of that switch,
for every client at once. `session` holds the dead-man switch for every remote
transport at once, so a new transport inherits the guarantee by calling
`session_touch()` instead of reimplementing it.

`secrets` is the only component that touches the device key, and `auth` is the
only one that decides whether a request is authentic — which is why `auth`
takes its HMAC as a function pointer (`auth_init()`) rather than linking
mbedTLS itself. That indirection is what keeps it host-testable.

> **Component names are global in ESP-IDF.** This component set originally
> called `serial_io` "console", which shadowed IDF's own `console` component and
> broke `protocomm` with a `esp_console.h: No such file` error in an unrelated
> part of the tree. Prefix or pick distinctive names.

### No delays, no polling

`serial_read()` blocks on `portMAX_DELAY`. The RX interrupt fills the driver's
ring buffer and wakes the task; between commands the CPU is free and the idle
task runs.

The limit switches wake a task from a GPIO interrupt instead of being polled,
so the console stays responsive while a motor runs and there is no
`vTaskDelay()` and no busy-wait anywhere in the program.

The stepper is the same trick with a periodic timer. Arduino's `Stepper::step()`
busy-waits through `delayMicroseconds()` for the whole move, which would freeze
the console and the HTTP server for as long as the motor ran — and with the
dead-man watching, a frozen HTTP server means a stopped motor. Here one tick
every 3000 µs advances one phase, so "on" means "turning" rather than "the
firmware is inside a loop", and `f` is answered immediately.

`stepper_motor.c` holds a mutex across each tick for one specific race:
`esp_timer_stop()` does not wait for a callback that has already been
dispatched, so without it a tick could write a phase *after* `stop()` had
released the pins — leaving two coils energised on a motor the operator had
just switched off.

### PWM configuration

Both channels share `LEDC_TIMER_0` at **20 kHz, 8-bit**, in
`LEDC_LOW_SPEED_MODE` (the S3 has no high-speed channels). 20 kHz is above
hearing, so the actuator does not whine. One shared timer guarantees both
channels run at the same frequency — and on the S3 all low-speed timers share a
clock source, so using two timers invites cross-interaction for no benefit.

### Drive modes: slow vs fast decay

How you PWM an H-bridge matters as much as the duty, and the two modes are not
equivalent under load.

| | Off-phase | Pins (extend @ duty `d`) | Behaviour |
| --- | --- | --- | --- |
| **Fast decay** | both inputs low (ZK-5AD: coast; BTS7960: low-side brake) | `A = d`, `B = 0` | Torque collapses below full speed; through a gearbox the actuator does not move at all |
| **Slow decay** (default) | both inputs high → brake | `A = 256`, `B = 256 - d` | Current keeps circulating, low-speed torque holds up, speed tracks duty |

The original Arduino sketch used fast decay. It appeared to work only because
every test ran at 100 %, where both modes collapse to the same thing: one input
high, the other low. The first time a speed key was pressed, the actuator
stopped responding — which is how this was found.

Press `d` to toggle and compare on the bench. Stop (`s`) always drives both
inputs low in either mode — on the BTS7960 that brakes.

### Query values arrive encoded

`httpd_query_key_value()` returns the value **still percent-encoded**. `?c=%2B`
yields the three characters `%2B`, not `+`. Every command byte that is an
unreserved URL character survives untouched, which is why `e`, `r`, `s` and the
digits all worked while the old **Step +** button silently did nothing: the
handler was passing `'%'` to the parser, which correctly ignored it.

`command_url_decode()` lives in the `command` component rather than the web
handler, because it is pure string logic and belongs where it can be unit
tested (U14–U16).

### The full-scale gotcha

**At 8-bit resolution, LEDC's duty range is 0…256, not 0…255.** A duty of 255 is
99.6 %: the pin dips low for ~195 ns every 50 µs period. Only **256** holds the
pin solidly high.

Arduino's `ledcWrite()` hides this — it bumps a full-scale value to
`max_duty + 1` internally, so `analogWrite(pin, 255)` really programs 256. A
direct port that writes 255 produces a near-DC signal with a narrow notch, and
the ZK-5AD's forward input ignores it entirely while the reverse input tolerates
it. The result was "`r` works, `e` does not" with provably correct firmware.

`duty()` therefore returns `256` at 100 %. This is the single most important
line in the file and the one most likely to be "simplified" by mistake later.

### Arduino parity

The stepper keeps `StepperMotorTest.ino`'s pins, its 200 steps/rev
and its phase sequence, so the motion is the same (the sketch ran at 100 RPM;
this firmware runs at 200, set by `BOARD_STEPPER_RPM`). What changed is the control
shape: the sketch's `loop()` was one turn forward, one turn back, with blocking
`step()` calls and `delay(1000)` between them. Here it turns continuously while
on, because that is what a button can express — and nothing blocks, because
everything else on the board has to keep running while it does.

Identical: pins, 20 kHz, 8-bit duty scale, command set, output strings, and
actuator-off-at-boot. Different: the blocking interrupt-driven read instead of
`Serial.available()` polling, the explicit full-scale correction that Arduino
applies silently, and the duty readback added to each echo.

## Unit tests (host)

The `command` component is hardware-free, so it is tested on the development
machine — no board, no flashing, no serial port, runs in under a second.

```bash
. ~/.espressif/tools/activate_idf_v6.0.2.sh    # only to locate Unity
cmake -S test/host -B build-host
cmake --build build-host
ctest --test-dir build-host --output-on-failure
```

Two suites: `command` (19 tests) and `auth` (12 tests). Adding another
hardware-free component to the runner is one line — `host_test(<name>)` in
`test/host/CMakeLists.txt` — provided the component keeps ESP-IDF headers out.

Unity comes from the ESP-IDF install rather than a vendored copy, so host tests
and any future on-target tests use the same framework. `IDF_PATH` must be set;
the CMake file fails with a clear message if it is not.

| ID | Test | Asserts |
| --- | --- | --- |
| U01 | `test_parse_directions` | `e`/`r`/`s` map to `CMD_DIRECTION` with the right value |
| U02 | `test_parse_modes` | `d`,`A`,`B`,`c`,`w`,`f` map correctly |
| U03 | `test_parse_digits` | Digits map to percent; `0` is **100 %**, not 0 % |
| U04 | `test_parse_ignores_noise` | CR, LF, space, `z`, `E`, `o`, `n`, `m`, `0x00`, `0xFF` and the removed `h`,`t`,`+`,`-`,`p` are ignored — case matters |
| U05 | `test_speed_clamp_raises_weak_speeds` | 10 %, 30 %, 0 %, −5 % all come out at the floor |
| U06 | `test_speed_clamp_passes_usable_speeds` | 50/70/100 pass through; 150 caps to 100 |
| U07 | `test_speed_is_clamped_reports_accurately` | Boundary at exactly 50 % |
| U08 | `test_full_speed_is_full_scale_not_255` | **100 % → 256, never 255** — the full-scale regression |
| U09 | `test_duty_matches_arduino_map` | 50/60/70/80/90 % → 127/153/178/204/229 |
| U10 | `test_duty_applies_the_clamp` | A weak speed yields the floor's duty, not a stalling one |
| U11 | `test_duty_never_exceeds_full_scale` | Sweeps −20…150 %: never above 256, never a silent 0 |
| U14 | `test_decode_plus_reaches_the_parser` | **`%2B` decodes to `+`** — the old Step + regression |
| U15 | `test_decode_handles_ordinary_values` | Unreserved chars pass through; `%41%42`, lowercase hex |
| U16 | `test_decode_is_robust_to_junk` | `+`→space, truncated `%`, `%A`, `%ZZ`, short-buffer overrun, zero-length buffer |
| U17 | `test_actuator_commands_are_recognised` | `e`,`r`,`A`,`B` all count as energising the actuator |
| U18 | `test_stop_and_queries_are_never_blocked` | **`s` does not energise** — so the interlock can never block STOP; nor do `d`, speed keys or noise |
| U20 | `test_motion_per_command` | `e`/`A` are input A, `r`/`B` input B, `c` CW, `w` CCW; `s`, `f`, speed and `d` are no motion |
| U21 | `test_motion_from_duties` | The driven input is the one with the larger duty, in both decay modes and a raw hold |
| U22 | `test_guard_follows_the_pin` | The guard pin picks input A or B by pin; a pin on neither, or both inputs on one pin, gives none |
| U23 | `test_board_switch_guards_the_gpio4_drive` | **With this board's pins GPIO9 guards `r` and `B`, never `e` or `A`**; switches are GPIO9/10/11 as in the sketch |
| U24 | `test_pressed_switch_blocks_only_its_motion` | A pressed switch blocks its motion; stop is never blocked |
| U25 | `test_trip_stays_blocked_after_the_switch_releases` | **After a trip the motion stays blocked with the switch released, over 50 retries**, and is not released by the same direction, the other motor or stop |
| U26 | `test_moving_the_other_way_releases_the_trip` | Moving the other way releases only that switch's block; a pressed switch still blocks |
| U27 | `test_roof_up_timeout_scales_with_speed` | 12 s at 100 %, 24 s at 50 %, floor applied below 50 %, never shorter than the stroke, no overflow |
| U28 | `test_roof_up_timer_is_on_the_unswitched_end` | **The timer is on `e`/`A`, the end opposite the GPIO9 guard, never `r`/`B`** |
| U29 | `test_is_voltage_to_motor_current` | 80 mV across 680 Ω is 1 A; no divide by zero or overflow |
| U30 | `test_current_drop_after_running_is_roof_up` | Running, then low for the settle time → roof up; one frame short → not yet |
| U31 | `test_no_running_current_never_claims_roof_up` | **A dead R_IS wire (0 mA throughout) never reads as roof up** |
| U32 | `test_blanking_ignores_low_start` | Low current inside the blanking time does not count |
| U33 | `test_short_dip_or_mid_current_is_not_roof_up` | A dip shorter than the settle time, or current between the thresholds, is not roof up |
| U34 | `test_fault_level_is_a_fault_at_any_time` | IS at the fault level is a fault, even during blanking |
| U35 | `test_pairing_key_read_survives_a_read_blob` | **The key's Read Blob at MTU 23 is served to the connection that opened the read**, and to nobody else |
| U36 | `test_status_long_read_serves_one_snapshot` | A status read renders at offset 0; its blobs serve that snapshot. `0x00` (the heartbeat) is ignored |
| U37 | `test_repeat_pairing_keeps_a_bond_in_use` | **A repeat pairing on an encrypted link keeps the bond**; an unencrypted one is refused with the window shut and replaces the bond with it open |
| U38 | `test_idle_link_is_dropped_outside_the_window` | A link with no authorised write is dropped at 10 s, never while the pairing window is open |
| U39 | `test_key_rotation_needs_a_second_press_in_time` | `N` rotates the key only when pressed again within 5 s; `N` parses, `n` does not |
| U40 | `test_open_close_interlock` | **The stepper only with the roof up; closing only with GPIO10 pressed**, for every motion; opening, stop and `f` never refused; follows the closing motion, not a key; raw `B` = `r` |
| U41 | `test_roof_up_is_restored_unless_the_roof_is_down` | A saved roof-up comes back after a reboot, unless GPIO9 reads pressed |
| U43 | `test_held_overcurrent_is_a_pinch` | **Current held above the trip for the hold time stops the motor**; one frame short does not |
| U44 | `test_short_spikes_are_not_a_pinch` | Spikes shorter than the hold, with dips between, never add up to a stop |
| U45 | `test_inrush_during_blanking_is_allowed` | Inrush under the inrush ceiling during blanking is not a pinch |
| U46 | `test_start_against_an_obstruction_still_stops` | **Starting against an obstruction stops**: above the inrush ceiling at once, or at the trip level as soon as blanking ends |
| U47 | `test_buzzer_follows_the_roof` | **The buzzer starts when the roof starts or reverses and stops when it stops**; a repeat, an idle frame, a refused command and the stepper change nothing |
| U48 | `test_beep_cycle_repeats_beeps_gaps_and_a_pause` | The cycle is beep, gap, beep, pause, and repeats; zero beeps is silent |
| U42 | `test_a_switch_edge_counts_only_if_it_stays_pressed` | **A switch edge stops a motor only if every read after it says pressed**; a spike (one high read, then low) or no reads is ignored. Bench 2026-12-15: `w` stopped at once with GPIO10 untouched |
| U19 | `test_the_two_sides_never_overlap` | `c` and `w` are the stepper's energising commands, `f` is not, and over all 256 bytes no command is on both sides |

### `auth` suite — request authorisation (spec FR1, FR2)

| ID | Test | Asserts |
| --- | --- | --- |
| A01 | `test_canonical_is_length_prefixed` | Exact canonical bytes: `4:POST8:/api/cmd3:c=e1:7` |
| A02 | `test_canonical_resists_field_splicing` | Two different requests cannot produce the same bytes to sign |
| A03 | `test_canonical_refuses_to_truncate` | Oversized input returns 0 rather than a truncated string |
| A04 | `test_nonce_must_increase` | Equal, lower and zero nonces rejected — the replay case |
| A05 | `test_nonce_skip_is_capped` | `UINT64_MAX` rejected, so one request cannot lock the device out forever |
| A06 | `test_nonce_from_zero` | Fresh device accepts nonce 1, rejects 0 |
| A07 | `test_valid_request_is_accepted` | The happy path |
| A08 | `test_replayed_request_is_rejected` | **Valid signature, seen nonce → refused** |
| A09 | `test_any_tampering_invalidates` | Method, path, query, nonce, key, one flipped signature bit |
| A10 | `test_stop_is_not_privileged` | Unauthenticated stop refused, per the spec decision |
| A11 | `test_verify_without_init_fails_closed` | Missing HMAC primitive refuses rather than allows |
| A12 | `test_constant_time_compare_is_correct` | First-byte and last-byte differences both detected |

**A08 has teeth** — removing the nonce check from `auth_verify()` makes it fail
with `Expected FALSE Was TRUE`, verified by doing exactly that.

> When breaking code to check a test has teeth, make sure the build still
> succeeds. The first attempt here left a parameter unused, `-Werror` failed the
> compile, and the stale binary ran green — which looks identical to a test with
> no teeth.

**U08 has teeth** — reverting the `256` correction in `speed_to_duty()` makes it
fail, which was verified by doing exactly that. A regression test that cannot
fail is decoration.

**U18 has teeth** — making `command_energises_actuator()` return `true` for
`'s'`, i.e. letting the interlock block STOP, makes it fail with
`energises_actuator('s') is not false`. Verified by doing exactly that.

**U25 has teeth** — making `limit_allows()` ignore the latch, i.e. the old
blocked-only-while-pressed rule, makes it fail.

**U14 is honest about its limits.** It proves the decoder works; it cannot prove
the HTTP handler *calls* it, because that needs a chip. W11 covers that half.

The remaining components need a chip, so they are covered by the bench tests
below rather than unit tests.

## Test cases

Bench tests, run on hardware over the serial console; the host unit tests above
cover the arithmetic. `[A=.. B=..]` is the duty readback in
the echo line. Reset the board before each group.

### Boot and console

| ID | Purpose | Input | Expected output | Expected behaviour |
| --- | --- | --- | --- | --- |
| T01 | Boot banner | reset with monitor open | `Ready:`, `Diag:`, `Decay:`, `Limit:`, `Step:` lines | — |
| T02 | PWM frequency and transport | reset | `PWM: 20000 Hz on UART0` (or `USB-Serial-JTAG`) | — |
| T03 | Motors off at boot | reset | — | Actuator does not move; stepper coils released |
| T05 | Invalid char ignored | `z` | No output | No state change |
| T06 | Line endings ignored | send with CRLF | One echo line only | No spurious commands |
| T07 | Console survives reconnect | close/reopen monitor, `s` | Echo appears | Commands still accepted |

### Direction and speed

| ID | Purpose | Input | Expected output | Expected behaviour |
| --- | --- | --- | --- | --- |
| T08 | Extend, full speed | `0` `e` | `Direction: e, speed: 100%  [A=256 B=0]` | Extends |
| T09 | Retract, full speed | `r` | `Direction: r, speed: 100%  [A=0 B=256]` | Retracts |
| T10 | Stop | `s` | `Direction: s, speed: 100%  [A=0 B=0]` | Stops, both inputs low |
| T11 | Full scale is 256 | `0` `e` | `A=256`, **not** `A=255` | Regression test for the full-scale gotcha |
| T12 | Extend at 50 % | `5` `e` | `Direction: e, speed: 50%  [A=256 B=129]` | Extends, visibly slower |
| T13 | Retract at 50 % | `5` `r` | `Direction: r, speed: 50%  [A=129 B=256]` | Retracts, visibly slower |
| T14 | Speed change while moving | `e` then `7` | `speed: 70%  [A=256 B=78]` | Speeds up without stopping |
| T15 | Low speed clamped | `1` | `10% is below the 50% stall floor -- clamped`, then `speed: 50%` | Does not stall |
| T16 | Direction reversal | `e` then `r` | `[A=0 B=256]` | Reverses |

### Drive mode

| ID | Purpose | Input | Expected output | Expected behaviour |
| --- | --- | --- | --- | --- |
| T17 | Decay toggle | `d` | `Decay: fast (inputs low off-phase)` | Mode switches, re-applied immediately |
| T18 | Fast decay stalls at low speed | `d` `5` `e` | `[A=127 B=0]` | Actuator stalls — documents why slow decay is the default |
| T19 | Both modes agree at 100 % | `0` `e`, then `d` `e` | `[A=256 B=0]` both times | Identical behaviour |

### Limit switches

Press the switch by hand, or jumper the GPIO to 3.3 V, to simulate it. Pressed
reads high; an unplugged NC wire reads the same.

| ID | Purpose | Input | Expected output | Expected behaviour |
| --- | --- | --- | --- | --- |
| L01 | Actuator stops at its switch | `r`, then press GPIO9 | `Limit: actuator switch pressed -- actuator stopped` | Stops at once; `[A=0 B=0]` |
| L02 | **Insisting is refused** | after L01, release GPIO9, `r` ×5, web **Retract**, `B` | `Blocked: actuator limit reached -- extend (e) to move off it` every time | Never moves further |
| L03 | The way off is open | after L02, `e` | `Direction: e, ...` | Moves away from the switch |
| L04 | Released after moving off | after L03, `s`, `r` | `Direction: r, ...` | Retracts again, until GPIO9 stops it |
| L05 | Pressed blocks without a trip | idle, hold GPIO9, `r` | `Blocked: actuator limit reached ...` | No movement; `e` allowed |
| L06 | Short tap is caught | `r`, tap GPIO9 briefly | `Limit: actuator switch pressed ...` | Stops — the edge interrupt latches it |
| L07 | Stepper CCW stops and stays blocked | `w`, press GPIO10, release, `w` | `Limit: stepper-ccw ...`, then `Blocked: stepper-ccw limit reached ...` | Coils released; no further CCW |
| L08 | Stepper CW stops and stays blocked | `c`, press GPIO11, release, `c` | `Limit: stepper-cw ...`, then `Blocked: stepper-cw ...` | Coils released; no further CW |
| L09 | Stepper backs off | after L07, `c` | `Stepper: on clockwise ...` | Turns away; `w` then allowed again |
| L10 | Reversal into a pressed switch is refused | hold GPIO10, `c`, then `w` | `Blocked: stepper-ccw limit reached ...` | Keeps turning clockwise |
| L11 | Broken wire fails safe | unplug GPIO9 switch, `r` | `Blocked: actuator limit reached ...` | NC reads as pressed |
| L12 | **Stepper starts after the switch stop** | after L01, `c` | `Stepper: on clockwise ...` | No `press s first`: the switch stopped the drive |
| L13 | GPIO5 end has no switch | `e` to the end, `c` before the auto-stop | `Actuator is energised ... -- press s first` | Built-in switch ends travel; see R01 for the auto-stop |
| L14 | Web shows it | after L01, look at **Limits** | `up clear · actuator blocked · ccw clear · cw clear` | Matches the console |
| L15 | Direction mapping | `w`, press GPIO10 | Stepper stops | If GPIO11 stops it instead, swap the two stepper switch pins in `board_config.h` |
| L16 | **No false stop** | from the CW end (GPIO11), `w`; repeat 10 times | The stepper travels to GPIO10 every time. Any `Limit: stepper-ccw edge ignored -- …` line is noise the dock filtered out | Before U42 it sometimes stopped at once with `stepper-ccw switch pressed`. Many ignored-edge lines: shield or reroute the switch wires, or add an RC filter (e.g. 1 kΩ series, 100 nF to GND) |

### Roof-up auto-stop

| ID | Purpose | Input | Expected output | Expected behaviour |
| --- | --- | --- | --- | --- |
| R01 | **Stepper freed at the top** (timer) | unplug R_IS so only the timer acts, `0` `e`, wait 12 s, then `c` | `Up: auto-stop after 12000 ms -- roof assumed up, actuator stopped`, then `Stepper: on clockwise ...` | No STOP needed |
| R02 | Stop cancels it | `e`, then `s` within 12 s, wait | No `Up:` line | — |
| R03 | **Time is long enough** | from fully down, `5` `e` | `Up:` after 24000 ms | Roof is fully up **before** the message; raise `BOARD_ROOF_UP_MS` if not |
| R04 | Speed change restarts it | `0` `e`, after 5 s press `9` | `Up:` ~13.3 s after the `9` | Never sooner than a full time |
| R05 | Web countdown | `e` from the page | Direction shows `auto-stop in N s` counting down | Clears at the stop |
| R06 | Dead-man cancels it | `e` from the page, close the tab | `STOP: web client stopped responding`, no `Up:` later | — |

### Roof-up from current

| ID | Purpose | Input | Expected output | Expected behaviour |
| --- | --- | --- | --- | --- |
| C01 | Idle reading | reset, open the page | Current near 0 mA | Note the IS offset in mV; `STOP_MA` must sit above it |
| C02 | **Running current** | `0` `e`, watch Current | Steady reading while moving | Note it; `RUN_MA` must sit below it |
| C03 | **Roof up by current** | from fully down, `0` `e` | `Limit: roof up (current dropped) -- actuator stopped` | Well before the timer's `Up:` line; `c` then starts without STOP |
| C04 | Up is blocked after | after C03, `e` ×3 and web Extend | `Blocked: roof-up reached -- retract (r) to move off it` | No movement; `r` releases it |
| C05 | Slow speed | from fully down, `5` `e` | Same as C03 | Running current still above `RUN_MA` |
| C06 | No false stop | `e`, load or hold the roof mid-travel | No `roof up` line | Current rises, never falls below `STOP_MA` |
| C07 | **Loose sense wire** | unplug R_IS, `e` to the top | No `roof up` line; the timer's `Up:` line stops it | Fallback works |
| C08 | Pin voltage | meter on GPIO1 during C02 and at stall | Always < 3.3 V | — |

### Pinch stop

Test with a stick or a gloved hand first, never a bare hand until P02 and P03 pass.

| ID | Purpose | Input | Expected output | Expected behaviour |
| --- | --- | --- | --- | --- |
| P01 | Running current | `5` then full open `e` and close `r`, watch Current R / L | No `Pinch` line | Note the highest R while up and L while down; set the trips ~1.5× above |
| P02 | **Pinch closing** | `r`, block the roof mid-travel | `Pinch: … while driving B (down) -- actuator stopped` | Stops within ~0.2 s of the block |
| P03 | **Pinch opening** | `e`, hold the roof down mid-travel | `Pinch: … while driving A (up) -- actuator stopped` | Same |
| P04 | Start onto obstruction | roof blocked, then `r` | `Pinch` line | Stops; `e` then moves it away |
| P05 | No false stop | full open and close at `5` and at `0` | No `Pinch` line | Roof-up and GPIO9 stops behave as before |
| P06 | Pin voltage | meter on GPIO2 during P02 | Always < 3.3 V | — |

### Buzzer

| ID | Purpose | Input | Expected output | Expected behaviour |
| --- | --- | --- | --- | --- |
| Z01 | Silent at boot | reset the dock | `Buzz:  GPIO12, …` in the banner | No sound during or after reset |
| Z02 | **Open** | roof down, `e` | Roof rises, then `roof up` | Beep beep every second from the start until the roof stops at the top, then silent |
| Z03 | **Close** | stepper parked, `r` | Roof lowers until `actuator switch pressed` | Beep beep until the roof stops at the bottom, then silent |
| Z04 | Stopped early | `e`, then `s` mid-travel | Roof stops | Silent at once, even mid-beep |
| Z05 | Reverse | `e`, then `r` mid-travel | Direction changes | The cycle restarts on a beep and carries on |
| Z06 | No beep | `5` on a still roof, `c` / `w`, a refused `r` (`Blocked: …`); `e` twice | — | Silent; the second `e` does not restart the cycle |

### Stepper and the interlock

Since spec 007 the stepper runs only with the roof up: for S02–S21, first `e`
and wait for `Limit: roof up (current dropped)`. S22–S27 cover spec 007.

| ID | Purpose | Input | Expected output | Expected behaviour |
| --- | --- | --- | --- | --- |
| S01 | Stepper off at boot | reset | — | All four pins low; shaft turns freely by hand |
| S02 | Clockwise | `c` | `Stepper: on clockwise, 200 rpm (1500 us/step)` | Turns continuously, ~3.3 rev/s |
| S03 | Counter-clockwise | `f` then `w` | `Stepper: on counter-clockwise, …` | **Turns the opposite way to S02** — the direction test |
| S04 | **Reverse while running** | `c`, then `w` | `Stepper: reversed to counter-clockwise` | Reverses without stopping; no timer restart |
| S05 | Reverse back | then `c` | `Stepper: reversed to clockwise` | Reverses again, any number of times |
| S06 | Same direction twice reports state | `c` `c` | `Stepper: on clockwise, 200 rpm, N steps` | Second press changes nothing; N rises ~667/s |
| S07 | Step count does not unwind on reversal | `c`, note N, `w`, note N again | N keeps rising | Count is "how long turning", not a position |
| S08 | Stepper off releases the coils | `c` then `f` | `Stepper: off (coils released)` | Stops; no holding torque, no warm driver |
| S09 | `f` when already off | `f` | `Stepper: off` | No change |
| S10 | Direction is remembered | `w` `f` then poll the web status | `stepperDir` stays `ccw` while off | Next start without a direction key would use it |
| S11 | Console stays live while turning | `c`, then `d` | `Decay: …` immediately | Stepper still turning — proves non-blocking |
| S12 | **Actuator refused while stepping** | `c`, then `e` | `Stepper is running -- press f to stop it first` | Actuator does not move; stepper keeps turning |
| S13 | Every actuator key refused | `c`, then `e`,`r`,`A`,`B` | Same refusal each time | `[A=0 B=0]` throughout |
| S14 | **Stepper refused while driving** | `e`, then `c` — and again with `w` | `Actuator is energised (e, A=…) -- press s first` | Neither direction starts |
| S15 | Raw hold counts as energised | `s` `A`, then `c` | `Actuator is energised (s, A=256 B=0) …` | The `actuator_is_driving()` case, not `direction != 's'` |
| S16 | **STOP stops both** | `c`, then `s` | `Stepper off. Direction: s … [A=0 B=0]` | Both motors stop |
| S17 | Stop is never blocked | `c`, then `s` | Accepted, not refused | The interlock must never gate STOP |
| S18 | Queries pass the gate | `c`, then `d`, `5` | Normal replies | None of them energises anything |
| S19 | Handover works | `c` `f` `e` `s` `w` | Each accepted in turn | Alternating control, no reset needed |
| S20 | Restart resets the step count | `c` `f` `c` `c` | Second `c c` reports a small N | Count is per run, reset by a start from idle, not by a reversal |
| S21 | A revolution is 200 steps | `c`, mark the shaft, watch N | One turn per 200 steps | Confirms `BOARD_STEPPER_STEPS_PER_REV` against your motor |
| S22 | **Stepper refused before the top** | roof down (or stopped half way), `c`, then `w` | `Blocked: roof not up -- …`; for `w` with the stepper parked, `Blocked: stepper-ccw limit reached …` (the limit check runs first) | Stepper does not move (spec 007 FR-1) |
| S23 | **Closing refused with the stepper out** | roof up, `c`, `f`, then `r` (and `B`) | `Blocked: stepper not parked -- …` | Roof does not move (FR-2) |
| S24 | The full cycle | roof down, stepper parked: `e` … roof up, `c`, `f`, `w` until `Limit: stepper-ccw`, `r` | Each accepted | Roof closes to GPIO9 |
| S25 | GPIO10 wire | roof up, stepper out, unplug GPIO10, `r` | Accepted (reads pressed) | **Known risk**: the cut wire allows closing. Re-plug |
| S26 | **Reboot with the stepper out** | roof up, `c`, `f`, reset | `Roof:  up, remembered from before the reboot`; `w` accepted; `r` once GPIO10 stops it | FR-6 |
| S27 | Stale roof-up | roof up, reset while holding GPIO9 pressed | `Roof:  saved roof-up ignored -- …`; `c` refused | FR-6 |

### Web UI

| ID | Purpose | Input | Expected output | Expected behaviour |
| --- | --- | --- | --- | --- |
| W01 | AP comes up | reset, scan for Wi-Fi | SSID `drone-in-a-box` visible | Joinable with the password |
| W02 | Page serves | open `http://192.168.4.1/` | Control page renders | Works on a phone with nothing installed |
| W03 | Status poll | watch the page idle | Values refresh ~2.5×/s | No page reload, button state preserved |
| W04 | Command from web | tap **Extend** | Actuator extends | Serial log shows `web: e -> ...` |
| W05 | Both clients agree | tap **Extend**, then press `s` on serial | Page shows stopped within 400 ms | One state, two views |
| W07 | **Heartbeat stop** | tap **Extend**, then close the browser tab | Actuator stops within ~1.5 s | Serial prints `STOP: web client stopped responding` |
| W08 | Heartbeat ignores serial-only | never open the page, drive with `e` | Actuator keeps running | Watchdog stays disarmed |
| W09 | Out of range | tap **Extend**, walk the phone out of range | Actuator stops | Same path as W07 |
| W10 | Bad request | `curl -X POST "http://192.168.4.1/api/cmd"` | HTTP 400 | No state change |
| W11 | **Encoded command** | signed request with `c=%2B` | `web: ignored byte 0x2b` | Decoded to `+` before parsing (U14); `+` is no longer a command |
| W12 | Unknown command logged | authorised request with `c=z` | `web: ignored byte 0x7a` in serial | No state change |
| W13 | **Unsigned request refused** | `curl -X POST "http://192.168.4.1/api/cmd?c=e"` | HTTP 401, `AUTH: refused /api/cmd -- missing X-Dock-Nonce` | Actuator does not move |
| W14 | Bad signature refused | valid nonce, wrong signature | 401, `-- bad signature` | No movement |
| W15 | Replay refused | capture a valid request, resend it | 401, `-- replayed or out-of-window nonce` | No movement |
| W16 | Unauthenticated status refused | `curl http://192.168.4.1/api/status` | 401 | Watchdog not petted |
| W17 | Nonce endpoint is open | `curl http://192.168.4.1/api/nonce` | `{"nonce":N}` | Readable without auth, by design |
| W18 | Page shows locked state | open `http://192.168.4.1/` | "locked" plus the explanation | Browser cannot command |
| W19 | Key survives reboot | note nonce, power cycle, reuse an old nonce | 401 | High-water mark persisted |
| W20 | Serial keeps control | send `e` over serial with no app | Actuator moves | Service access unaffected |
| W21 | Dead-man covers authorised clients | `tools/dock_cli.py deadman --yes` | `STOP: web client stopped responding` | Stops ~1.5 s after the last poll |
| W22 | Unauthorised poll cannot pet the dead-man | start a move, then poll unsigned | Stop still fires | 401s do not count as liveness |
| W23 | Serial does not arm the dead-man | drive with `e` over serial only, wait | No stop | Technician is not interrupted |
| W24 | Stepper from the web | tap **↻ Clockwise** | Stepper turns; status row reads `↻ clockwise · 200 rpm · N steps` | Serial log shows `web: c -> Stepper: on clockwise…` |
| W25 | Both directions from the web | tap **↺ Counter** | Turns the other way; row reads `↺ counter-clockwise` | Same path as `w` on serial |
| W26 | **Reverse from the web** | while turning CW, tap **↺ Counter** | Reverses; the CW button becomes live and CCW greys out | Only the running direction is disabled |
| W27 | Interlock shown in the page | tap either direction | Position and Manual buttons grey out, STOP does not | Advisory only; the dock refuses regardless |
| W28 | **Dead-man covers the stepper** | tap a direction, then close the browser tab | Stepper stops within ~1.5 s | `STOP: web client stopped responding` |
| W29 | Web STOP stops both | tap a direction, then **STOP** | Both motors stop | Same `s` byte as serial |
| W30 | Scan refused while stepping | tap a direction, then **Scan for networks** | `Scan refused: stop the motors before scanning…` | 409; no sweep started |

### Networking (Phase 2)

| ID | Purpose | Input | Expected output | Expected behaviour |
| --- | --- | --- | --- | --- |
| N01 | AP up with no stored network | erase-flash, boot | `AP "drone-in-a-box" up`, `no stored network -- AP only` | Reachable at 192.168.4.1 |
| N02 | Provision over serial | `W`, enter hotspot SSID + password | `station configured`, then `station joined, address …` | Password echoes as asterisks, never in plaintext |
| N03 | Reachable by name | `tools/dock_cli.py --host dock.local status` | Signed status returned | No IP address needed |
| N04 | Phone keeps cellular | dock on phone hotspot, app controls it | Commands work | Phone still has internet — the point of station mode |
| N05 | Credentials survive reboot | power cycle after N02 | Rejoins automatically | Stored in NVS |
| N06 | Wrong password does not brick it | provision a bad password | Retries with backoff, AP stays up | Dock never becomes unreachable (FR12) |
| N07 | Hotspot appears later | provision, switch the hotspot off, boot, switch it on | Joins within ~30 s | Backoff caps rather than giving up |
| N08 | Forget network | `X` | `credentials cleared -- AP only` | Station stops, AP unaffected |
| N09 | AP survives station loss | join, then kill the hotspot mid-session | AP client stays connected | Local control is never infrastructure-dependent |
| N10 | Both interfaces at once | connect one device to the AP and one via the hotspot | Both see the same state | APSTA working |

### BLE (Phase 3)

| ID | Purpose | Input | Expected output | Expected behaviour |
| --- | --- | --- | --- | --- |
| B01 | Advertising | boot, scan with a BLE app | `dock-xxxx` visible, no `advertising failed` in the log | Service UUID `…5e01` in the advert, name in the scan response; a scan filtered by the service finds it |
| B02 | Key read refused when closed | read pairing characteristic without `P` | `key read refused -- pairing window is closed` | Read denied |
| B03 | Pairing window opens | press `P` | `*** BLE PAIRING OPEN for 60 s ***` | Window announced loudly |
| B04 | Key handover | bond, then read the pairing characteristic | 32 bytes returned, `pairing closed (key handed over)` | Matches what `K` prints |
| B05 | Window is one-shot | read a second time after B04 | Refused | Closed on first read |
| B06 | Window expires | press `P`, wait 60 s | `pairing closed (window expired)` | No read needed |
| B07 | Unencrypted access refused | read/write without bonding | Insufficient authentication | Encryption required by the characteristic |
| B08 | Provision over BLE | write `ssid\0password` | `provisioned "…" -- joining` | Station joins; password never logged |
| B09 | Malformed provision rejected | write with no NUL separator | Invalid length error | No credentials stored |
| B10 | Credentials survive reboot | power cycle after B08 | Rejoins automatically | Stored in NVS |
| B11 | Pairing cannot be opened remotely | authorised `P` over HTTP | `pairing is opened from the serial console only` | Window stays shut |
| B12 | BLE and Wi-Fi coexist | provision over BLE while an app polls over Wi-Fi | Both work | One 2.4 GHz radio shared |
| B13 | Signed command over BLE | `dock_cli.py blesign cmd e`, write the hex to `…5e04` | `BLE: e -> Direction: e…` | Actuator extends |
| B14 | **Bonded but unsigned is refused** | write a raw `e` byte to `…5e04` | `refused /ble/cmd -- bad signature`, ATT error `0x80` | Proves encryption alone is not authorisation |
| B15 | BLE replay refused | write the same signed frame twice | Second refused | Shared nonce window with HTTP |
| B16 | Status notifies on command | subscribe to `…5e05`, send B13 | Notification with fresh JSON | No polling needed |
| B17 | **Dead-man covers BLE** | signed extend, then disconnect | Stops ~1.5 s later | `session/` is transport-agnostic |
| B19 | **Bond survives a reboot** | bond and read status; power-cycle the dock; reconnect | Status read, no pairing prompt | Bonds in NVS (spec 005) |
| B20 | **Forgotten phone pairs again** | forget the dock on the phone, `P`, pair again | `known phone is pairing again -- old bond replaced` | No erase needed; without `P`: `refused, press BOOT to let it` (spec 006) |
| B21 | Key read at MTU 23 | `P`, read the key before any MTU exchange | All 32 bytes | The Read Blob is served to the same connection |
| B22 | Second connection | connect one central, scan with another | Dock still listed; `connected (2 of 2)` | Advertising restarts after a connect |
| B24 | **Refused write keeps the bond** | reboot the dock, reconnect the app (its first write is refused), reboot again, reconnect | `bond kept`, then `1 bond(s) loaded`, no pop-up | iOS re-pairs on ATT 0x05; the dock ignores that on an encrypted link (spec 005 G8) |
| B25 | **Dock reboot with the app open** | app Live over BLE, reboot the dock | One `refused … nonce outside the window`, no `asked to pair again`, the app back to Live | Refusals are ATT 0x80, not 0x05 (spec 005 FR-8) |
| B23 | Quiet heartbeat | the app connected, idle | No `ignored byte 0x00` lines | Dead-man still petted (B17 still passes) |
| B26 | **No bond outside the window** | window shut; pair a phone that never paired (nRF Connect) and read status | `pairing complete`, bonds stored unchanged; status read refused (`0x02`) | Spec 006 FR-1, FR-2 |
| B27 | **Idle link dropped** | the B26 connection, or the app sent to the background | `dropping a connection -- no authorised write in 10… ms` ~10 s later | Spec 006 FR-4; never while the window is open |
| B28 | **New device key** | `N`, then `N` within 5 s | `new device key -- every app must pair again`; the app's writes refused until BOOT + Pair | Bonds, Wi-Fi and nonce kept (spec 006 FR-5) |
| B29 | Rotation needs the second press | `N`, wait 6 s, `N` | Two `press N again…` lines, no new key | Spec 006 FR-5 |
| B18 | Control with Wi-Fi off | forget network, power the AP down in menuconfig or move out of range | BLE control still works | Phase 4 goal |

### Pairing and setup UI

| ID | Purpose | Input | Expected output | Expected behaviour |
| --- | --- | --- | --- | --- |
| P01 | Pairing refused when closed | `curl http://192.168.4.1/api/pair` | HTTP 403, `press the BOOT button on the dock` | No key handed over |
| P02 | **Button opens the window** | press BOOT | `PAIR: BOOT button pressed`, `*** PAIRING OPEN for 60 s ***` | Window announced |
| P03 | Pair from the page | press BOOT, tap **Pair** | Controls appear; `PAIR: key handed over via web` | No key typed anywhere |
| P04 | Window is one-shot | tap Pair twice | Second attempt 403 | Closes on first handover |
| P05 | Window expires | press BOOT, wait 60 s | `PAIR: closed (window expired)` | No handover needed |
| P06 | **Not from a joined network** | pair while on the dock's station network | 403, `join the dock's own Wi-Fi to pair` | AP-only gate holds |
| P07 | Key persists in the browser | reload the page | Controls still shown | Stored in localStorage |
| P08 | Unpair | tap **Unpair browser**, reload | Pair card returns | Key removed |
| P09 | Wi-Fi setup from the page | enter SSID + password, **Join network** | `WiFi: provisioned "…" from the web UI` | Station joins; AP stays up |
| P10 | Credentials not logged | watch the console during P09 | SSID shown, password never | Password stays out of scrollback |
| P11 | Signed page requests | tap any control after pairing | Command executes | Page is a real authorised client |
| T32 | Stop mid-run | during `e`, press `s` | `Direction: s ... [A=0 B=0]` | Stops at once |

### Duty mapping reference

`d` is the commanded duty from `duty()`. In slow decay the direction input sits
at 256 and the other carries `256 - d`, so the readback does not show `d`
directly. Keys `1`–`4` clamp to 50 %.

| Key | Speed | `d` | Extend `[A B]` | Retract `[A B]` |
| --- | --- | --- | --- | --- |
| `5` | 50 % | 127 | `[256 129]` | `[129 256]` |
| `7` | 70 % | 178 | `[256 78]` | `[78 256]` |
| `9` | 90 % | 229 | `[256 27]` | `[27 256]` |
| `0` | 100 % | **256** | `[256 0]` | `[0 256]` |

Integer truncation is intentional — it matches Arduino's `map()`.

## Known limitations

This is bench firmware, not the dock controller. It deliberately does **not**
have:

- **Position control or feedback.** The actuator only extends, retracts and
  stops; the switches are the only thing that knows an end was reached. The
  real controller wants a potentiometer or encoder on ADC1.
- **A limit switch at every end.** The actuator's GPIO5 (`e`) end has none, as
  in the sketch: an unattended `e` runs until `s`, the dead-man, or the
  actuator's own built-in switch, and a stall at full duty there is a plausible
  way to damage a half-bridge.
- **Stall or current detection.** No feedback of any kind.
- **A state machine.** Commands act immediately and there is no notion of a
  safe position. The one interlock that exists — actuator *or* stepper, never
  both — is a guard on a single pair of resources, not a sequencer.
- **Stepper position.** The stepper turns either way, but open-loop, with no
  calibration and no step target. The step count is a progress readout, not a
  position: it counts steps taken rather than net rotation, nothing detects a
  missed step, and the coils are released on stop, so the shaft can be moved by
  hand between runs.
- **Stepper ramping.** Start, stop and reversal are all abrupt. At 200 RPM with
  a light load that is fine; under load, or faster, a reversal can slip steps
  and nothing notices. A real axis wants acceleration ramps and feedback.
- **Unit tests beyond `command` and `auth`.** `actuator`, `stepper_motor` and
  `limit_switch` talk to hardware directly, so they are only covered by bench
  tests. The limit-switch *rule* is in `command` and is host tested.
- **Calibrated speed.** Duty is not linear in rod speed. The 50 % clamp is a
  measured-by-hand floor, not a characterised one.

All of these belong in the dock controller, with the logic in a hardware-free
component so it can be unit tested on the host.
