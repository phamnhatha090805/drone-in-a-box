#include "buzzer.h"

#include <stdbool.h>
#include <stdint.h>

#include "command.h"
#include "driver/gpio.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define BUZZER_PIN     ((gpio_num_t)BOARD_BUZZER_PIN)
#define TASK_STACK     2048
#define TASK_PRIORITY  4

enum { REQ_START = 1, REQ_STOP = 2 };

static TaskHandle_t s_task;

// Blocks on a notification (start or stop) with a timeout (the current step's
// end). No polling, and no timer callback that could race a restart: the
// cycle's state lives in this one task. The latest request overwrites an
// unread one, so a quick start-then-stop ends silent.
static void buzzer_task(void *arg)
{
    (void)arg;
    uint32_t   step    = 0;
    bool       playing = false;
    TickType_t wait    = portMAX_DELAY;

    for (;;) {
        uint32_t req = 0;
        if (xTaskNotifyWait(0, UINT32_MAX, &req, wait) == pdTRUE) {
            if (req == REQ_STOP) {
                playing = false;
            } else {
                playing = true;
                step    = 0;                // start, or restart from the first beep
            }
        } else if (playing) {
            step++;                         // this step's time is up
        } else {
            continue;
        }

        bool on = false;
        uint32_t ms = 0;
        if (playing) {
            playing = buzz_step(step, BOARD_BUZZER_BEEPS, BOARD_BUZZER_BEEP_MS,
                                BOARD_BUZZER_GAP_MS, BOARD_BUZZER_PAUSE_MS, &on, &ms);
        }
        gpio_set_level(BUZZER_PIN, playing && on);
        if (playing) {
            const TickType_t ticks = pdMS_TO_TICKS(ms);
            wait = ticks > 0 ? ticks : 1;
        } else {
            wait = portMAX_DELAY;           // silent until the next start
        }
    }
}

void buzzer_init(void)
{
    // Low before output, so the pin never drives high on the way.
    ESP_ERROR_CHECK(gpio_set_level(BUZZER_PIN, 0));
    const gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << BOARD_BUZZER_PIN,
        .mode         = GPIO_MODE_OUTPUT,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&cfg));
    ESP_ERROR_CHECK(gpio_set_level(BUZZER_PIN, 0));
    // Wired straight to the pin, the buzzer's current comes from the GPIO:
    // give it the strongest drive (about 40 mA). See board_config.h.
    ESP_ERROR_CHECK(gpio_set_drive_capability(BUZZER_PIN, GPIO_DRIVE_CAP_3));

    const BaseType_t ok = xTaskCreate(buzzer_task, "buzzer", TASK_STACK, NULL,
                                      TASK_PRIORITY, &s_task);
    configASSERT(ok == pdPASS);
}

static void request(uint32_t req)
{
    if (s_task) {
        xTaskNotify(s_task, req, eSetValueWithOverwrite);
    }
}

void buzzer_start(void) { request(REQ_START); }
void buzzer_stop(void)  { request(REQ_STOP); }
