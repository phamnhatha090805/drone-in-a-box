// The buzzer driver layer: owns BOARD_BUZZER_PIN and nothing else.
//
// An active buzzer (it sounds by itself when powered): pin high = sound. When
// to beep is decided by `controller` with a rule from `command` (host tested);
// the cycle's timing also comes from `command`. See specs/009-open-close-buzzer.
#pragma once

#include "board_config.h"

// Drives the pin low and starts the buzzer task. Call before anything can
// command a motion, so the buzzer is silent from reset.
void buzzer_init(void);

// Beep beep, pause, beep beep, ... until buzzer_stop(). A call while playing
// restarts the cycle from the first beep. From any task; never blocks.
void buzzer_start(void);

// Silent now, even mid-beep. From any task; never blocks.
void buzzer_stop(void);
