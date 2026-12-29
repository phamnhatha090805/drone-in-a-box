# Tasks: Beep when the roof opens or closes (buzzer on GPIO12)

**Plan:** ./plan.md  **Spec:** ./spec.md

- [x] **T1: Rules under host test** (FR-1, FR-2, FR-3, AC-1)
      `buzz_on_motion_change` and `buzz_step` in `command`; U47–U48. Show each
      failing against a stub, then passing.
- [x] **T2: `buzzer` component** (FR-4, FR-5, FR-6)
      GPIO12 low at init, strongest drive, task with notify-and-timeout. See plan
      "Driver".
- [x] **T3: Controller hook and config** (FR-1, FR-2)
      `BOARD_BUZZER_*`; `buzzer_init()` in `controller_init()`; the before/after
      check in `controller_handle()`.
- [x] **T4: Banner and README**
      `Buzz:` line; Buzzer section; GPIO12 in the wiring; U47–U48; Z01–Z05.
- [ ] **T5: Validate**
      `idf.py build` clean (AC-2). Flash, then bench Z01–Z06 (AC-3). Update the
      spec's status and boxes.

### Amendment 2026-12-15: beep until the roof stops

- [x] **T6: Rules under host test** (FR-1, FR-3, FR-4)
      `buzz_on_motion` (start / stop / keep) and the repeating `buzz_step`;
      rewrite U47–U48; show them failing against stubs.
- [x] **T7: Driver and controller** (FR-2, FR-4)
      `buzzer_start` / `buzzer_stop`; `buzz_follow()` in `controller_handle()` and
      `on_current()`; `BOARD_BUZZER_PAUSE_MS`.
- [ ] **T8: Banner, README, build** — then T5's bench with Z01–Z06.

## Notes

T1–T4 done 2026-12-15. U47 and U48 failed against stubs (2 failures), then
passed; U47 also fails when the stepper is allowed to beep. Only T5's bench
part needs the dock.
