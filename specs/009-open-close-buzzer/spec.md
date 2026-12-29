# Spec: Beep when the roof opens or closes (buzzer on GPIO12)

**Status:** Amended 2026-12-15 (beep until the roof stops). Bench Z01–Z06 pending
**Created:** 2026-12-15
**Plan:** ./plan.md  **Tasks:** ./tasks.md

## Problem statement

The roof moves without any sound. Someone standing next to the dock gets no
warning that it is opening or closing. Like a car's "beep beep", the dock
should beep from the moment the roof starts until it has finished: open at the
top, closed at the bottom, or stopped.

## Hardware

An **active** buzzer (it sounds by itself when powered) wired **directly**:

```
GPIO12 ── buzzer + 
GND    ── buzzer −
```

GPIO12 high = sound, low = silent. GPIO12 is free, is not a strapping pin, and
is clear of the flash/PSRAM and USB pins. It is ADC2, which this project does
not use.

## User scenarios

### Scenario 1: Opening
- **Given** the roof is still
- **When** any client (serial, web page, app) starts the roof opening (`e`, or raw `A`)
- **Then** the buzzer goes beep beep, pause, beep beep, ... for as long as the roof moves
- **And** it goes silent when the roof stops at the top (roof-up current or timer)

### Scenario 2: Closing
- **Given** the roof is still
- **When** any client starts the roof closing (`r`, or raw `B`)
- **Then** beep beep, pause, ... until the roof stops at the bottom (GPIO9)

### Scenario 3: Reversing
- **Given** the roof is opening
- **When** `r` reverses it
- **Then** the pattern starts again from a beep, and carries on for the new direction

### Scenario 4: Stopped early
- **Given** the roof is moving and beeping
- **When** it stops for any reason: `s`, a pinch stop, a driver fault, the dead-man
- **Then** the buzzer is silent within one current-sense frame (32 ms)

### Scenario 5: No beep without the roof moving
- A refused command (interlock, limit switch), a speed change on a still roof,
  and the stepper (`c`, `w`, `f`) make no sound. A repeated key or a speed
  change while moving does not restart the pattern.

## Functional requirements

1. **FR-1** While the roof is opening or closing, the buzzer repeats a cycle of
   `BOARD_BUZZER_BEEPS` beeps of `BOARD_BUZZER_BEEP_MS`, `BOARD_BUZZER_GAP_MS`
   apart, then `BOARD_BUZZER_PAUSE_MS` of silence (default 2 × 120 ms, 120 ms gap,
   640 ms pause: one "beep beep" a second). It starts on the first beep.
2. **FR-2** "Moving" is judged from the actuator's duties, not from keys. They are
   checked after every command and on every current-sense frame, so every client
   and every way of stopping (`s`, top, bottom, pinch, fault, dead-man) is covered
   by one rule. A stop is heard within 32 ms.
3. **FR-3** The decision (start, stop or keep, from the motion before and after)
   and the beep timing are pure functions in `command`, under host test.
4. **FR-4** A reversal restarts the cycle from the first beep. When the roof stops,
   the buzzer goes silent at once, even mid-beep.
5. **FR-5** The beep never delays or blocks the motion: the roof starts at once,
   and the buzzer plays alongside it. No `vTaskDelay` loop, no polling.
6. **FR-6** GPIO12 is driven low at boot before anything can command a motion,
   so the buzzer does not sound on reset.

## Acceptance criteria

- [x] AC-1 Host tests U47–U48 pass, and each is shown to fail against a stub first. *Amended tests: 46/46 on 2026-12-15; against stubs: 2 failures. The first version's one-shot cycle fails U48.*
- [ ] AC-2 `idf.py build` clean with `-Werror`; the boot banner shows a `Buzz:` line.
- [ ] AC-3 Bench Z01–Z06 in the README: beeps for the whole open and the whole
      close, silent the moment the roof stops; restarts on reversal; silent on a
      refused command and the stepper; silent at boot.

AC-1 and AC-2 were met by the first version (one "beep beep" per start). The
amendment re-runs them: AC-1 with the rewritten U47–U48.

## Edge cases

- Stop mid-beep: silent at once, not at the end of the beep.
- The roof-up timer fallback (10 s) ends a stuck open, so the beeping ends with it.
- Reversal inside a cycle: restarts it (FR-4).

## Non-goals

- Alarm sounds for faults, pinch stops or the dead-man.
- A passive buzzer or different tones. An active buzzer has one tone.
- Beeping on the stepper.

## Known limits

- Wired directly, the buzzer's current comes from the GPIO. The pin is set to
  its strongest drive (about 40 mA). That suits a small 3.3 V active buzzer (most
  draw 20–30 mA). A 5 V buzzer will be quiet at 3.3 V, and a bigger one needs an
  NPN transistor or MOSFET (GPIO12 → 1 kΩ → base, buzzer between 5 V and the
  collector, a diode across a magnetic buzzer).
