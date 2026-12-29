# Plan: Beep while the roof opens or closes (buzzer on GPIO12)

**Spec:** ./spec.md

## Approach

A new `buzzer` driver component owns GPIO12 and plays a repeating beep cycle
from its own task until told to stop. `command` decides, from the actuator
motion before and after, whether to start, stop or keep beeping, and what the
cycle is, so both are host tested. The controller follows the motion read from
the duties after every command and on every current-sense frame.

Ruled out: beeping in the key handling (`e`/`r`). A refused or repeated key would
then beep, and raw `A`/`B` would need separate cases.

## Config (`board_config.h`)

| Name | Value | Meaning |
| --- | --- | --- |
| `BOARD_BUZZER_PIN` | 12 | Active buzzer, high = sound |
| `BOARD_BUZZER_BEEPS` | 2 | Beeps per open or close |
| `BOARD_BUZZER_BEEP_MS` | 120 | Length of one beep |
| `BOARD_BUZZER_GAP_MS` | 120 | Silence between beeps |
| `BOARD_BUZZER_PAUSE_MS` | 640 | Silence after the last beep, before the cycle repeats |

FreeRTOS ticks at 100 Hz here, so the times are kept to multiples of 10 ms.

## Rule (`command`, host tested)

- `buzz_action_t buzz_on_motion(motion_t before, motion_t after)`:
  - `BUZZ_START` when `after` is `MOTION_ACTUATOR_A` or `_B` and differs from
    `before` (a start or a reversal);
  - `BUZZ_STOP` when `before` is A or B and `after` is neither;
  - `BUZZ_KEEP` otherwise.
- `bool buzz_step(uint32_t i, uint32_t beeps, uint32_t beep_ms, uint32_t gap_ms,
  uint32_t pause_ms, bool *on, uint32_t *ms)`: step `i` of the endless cycle.
  The cycle is `2 × beeps` steps: even steps a beep, odd steps a gap, the last
  odd step the pause. `i` wraps. False only for zero beeps.

## Driver (`buzzer`)

- `buzzer_init()`: GPIO12 output, low, `GPIO_DRIVE_CAP_3`. Starts the task.
- `buzzer_start()` / `buzzer_stop()`: `xTaskNotify(..., eSetValueWithOverwrite)`
  with START or STOP. Callable from any task; the latest request wins.
- The task blocks in `xTaskNotifyWait(..., wait)`:
  - START → step 0 (start or restart, FR-4);
  - STOP → low, wait forever;
  - timed out while playing → next step; set the level from `buzz_step`, wait `ms`.
- That is one task blocked on a notification with a timeout: no polling, and no
  timer callback racing a restart.

## Controller

- `controller_init()` calls `buzzer_init()` next to `actuator_init()`, before
  anything can command a motion (FR-6).
- `s_buzz_motion` (under the lock): the actuator motion the buzzer last followed.
- `buzz_follow()` (under the lock): reads the motion from the duties, applies
  `buzz_on_motion(s_buzz_motion, now)` (start, stop or nothing), stores it.
- Called at the end of `controller_handle()` (a start is heard at once) and at the
  top of `on_current()`, every 32 ms frame. Every stop path (`s`, limit switch,
  roof-up timer and current, pinch, fault, dead-man) ends in the duties going to
  zero, so the frame catches it without a hook in each path.

## Docs

- Boot banner: `Buzz:  GPIO12, beep beep until the roof has opened or closed`.
- README: GPIO12 in the wiring, a Buzzer section, U47–U48, bench rows Z01–Z06.

## Constitution check

- 1: the firmware decides when to beep, whatever the client. ✓
- 3: one task blocked on a notification; it wakes only for a step. No polling. ✓
- 4: the rules are in `command`, with no ESP-IDF headers. ✓
- 6: `-Werror` unchanged. ✓
- Testing, "fail first": U47–U48 are run against stubs before the real code.
- Pins: GPIO12 is outside GPIO1–10 (ADC1, reserved), GPIO19/20 and GPIO26–37. ✓

## Risks & tradeoffs

- **Direct drive.** A buzzer that draws more than the pin can source will be quiet
  and stress the pin. Strongest drive is set; the spec gives the transistor wiring.
- **Tick resolution.** 10 ms. A beep of 120 ms can be up to 10 ms off. Not audible.
- **Stop latency** is up to one frame (32 ms) for stops made outside
  `controller_handle()`. Hooking each stop path would save that, at the cost of
  a hook to forget in the next stop path.
- **Silent ADC.** If current sensing ever stopped delivering frames, a stop made
  outside `controller_handle()` would leave the buzzer on until the next command.
  `current_sense_init()` aborts at boot on any ADC error, so this would be a
  crash, not a silent failure.
