// Pin and peripheral test for an ESP32-S3 that drives a pump and two valves.
// GPIO36 makes flow pulses and is wired to the pulse input GPIO38.
#include <stdio.h>
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/pulse_cnt.h"
#include "esp_attr.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define PIN_PUMP 47
#define PIN_VALVE1 41
#define PIN_VALVE2 42
#define PIN_PWR_FAIL 13
#define PIN_FLOW 38
#define PIN_FLOW_SIM 36
#define TARGET_PULSES 500
#define FLOW_HZ 500

static TaskHandle_t main_task;
static volatile bool power_failed;

static void outputs_off(void) {
    gpio_set_level(PIN_VALVE1, 0);
    gpio_set_level(PIN_VALVE2, 0);
    ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0);
}

static bool on_target(pcnt_unit_handle_t unit, const pcnt_watch_event_data_t *event, void *ctx) {
    (void)unit; (void)event; (void)ctx;
    outputs_off();
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(main_task, &woken);
    return woken == pdTRUE;
}

static void on_power_fail(void *arg) {
    (void)arg;
    outputs_off();
    power_failed = true;
}

static void pwm(ledc_timer_t timer, ledc_channel_t channel, int pin, uint32_t hz, uint32_t duty) {
    const ledc_timer_config_t t = {.speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_10_BIT,
                                   .timer_num = timer, .freq_hz = hz, .clk_cfg = LEDC_AUTO_CLK};
    ESP_ERROR_CHECK(ledc_timer_config(&t));
    const ledc_channel_config_t c = {.gpio_num = pin, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = channel,
                                     .timer_sel = timer, .duty = duty};
    ESP_ERROR_CHECK(ledc_channel_config(&c));
}

void app_main(void) {
    // Safe start: all three outputs low before anything else
    gpio_set_level(PIN_PUMP, 0);
    gpio_set_level(PIN_VALVE1, 0);
    gpio_set_level(PIN_VALVE2, 0);
    const gpio_config_t out = {.pin_bit_mask = (1ULL << PIN_PUMP) | (1ULL << PIN_VALVE1) | (1ULL << PIN_VALVE2),
                               .mode = GPIO_MODE_INPUT_OUTPUT};
    ESP_ERROR_CHECK(gpio_config(&out));
    main_task = xTaskGetCurrentTaskHandle();
    printf("\nSTART reset reason %d (1 = power-on, 3 = software, 6 = task watchdog)\n", (int)esp_reset_reason());
    printf("%s safe start: outputs low\n",
           gpio_get_level(PIN_PUMP) + gpio_get_level(PIN_VALVE1) + gpio_get_level(PIN_VALVE2) == 0 ? "PASS" : "FAIL");

    const gpio_config_t in = {.pin_bit_mask = 1ULL << PIN_PWR_FAIL, .mode = GPIO_MODE_INPUT, .intr_type = GPIO_INTR_NEGEDGE};
    ESP_ERROR_CHECK(gpio_config(&in));
    ESP_ERROR_CHECK(gpio_install_isr_service(0));

    pcnt_unit_handle_t unit;
    pcnt_channel_handle_t channel;
    const pcnt_unit_config_t ucfg = {.low_limit = -1, .high_limit = 30000};
    const pcnt_chan_config_t ccfg = {.edge_gpio_num = PIN_FLOW, .level_gpio_num = -1};
    const pcnt_event_callbacks_t cbs = {.on_reach = on_target};
    ESP_ERROR_CHECK(pcnt_new_unit(&ucfg, &unit));
    ESP_ERROR_CHECK(pcnt_new_channel(unit, &ccfg, &channel));
    ESP_ERROR_CHECK(pcnt_channel_set_edge_action(channel, PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_HOLD));
    ESP_ERROR_CHECK(pcnt_unit_add_watch_point(unit, TARGET_PULSES));
    ESP_ERROR_CHECK(pcnt_unit_register_event_callbacks(unit, &cbs, NULL));
    ESP_ERROR_CHECK(pcnt_unit_enable(unit));
    ESP_ERROR_CHECK(pcnt_unit_clear_count(unit));
    ESP_ERROR_CHECK(pcnt_unit_start(unit));

    // Pour: pump at 50 %, both valves open, until the pulse counter reaches the target
    pwm(LEDC_TIMER_0, LEDC_CHANNEL_0, PIN_PUMP, 20000, 512);
    ESP_ERROR_CHECK(gpio_isr_handler_add(PIN_PWR_FAIL, on_power_fail, NULL));
    gpio_set_level(PIN_VALVE1, 1);
    gpio_set_level(PIN_VALVE2, 1);
    printf("POUR started, target %d pulses\n", TARGET_PULSES);
    pwm(LEDC_TIMER_1, LEDC_CHANNEL_1, PIN_FLOW_SIM, FLOW_HZ, 512);
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));

    bool done = false;
    for (int ticks = 0;; ticks++) {
        esp_task_wdt_reset();
        if (power_failed) {
            printf("POWER FAIL: valves %d %d, restarting\n", gpio_get_level(PIN_VALVE1), gpio_get_level(PIN_VALVE2));
            fflush(stdout);
            esp_restart();
        }
        if (!done && ulTaskNotifyTake(pdTRUE, 0) > 0) {
            int count = 0;
            pcnt_unit_get_count(unit, &count);
            ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 0);
            done = true;
            const bool off = gpio_get_level(PIN_PUMP) + gpio_get_level(PIN_VALVE1) + gpio_get_level(PIN_VALVE2) == 0;
            printf("%s pour stopped at %d pulses, outputs %s\n", off ? "PASS" : "FAIL", count, off ? "low" : "NOT low");
            printf("READY: type h to hang the program (watchdog must restart it)\n");
        }
        if (!done && ticks == 500) {
            outputs_off();
            done = true;
            printf("FAIL no stop after 5 s: pulse counter did not reach the target\n");
        }
        if (getchar() == 'h') {
            printf("HANG: waiting for the watchdog\n");
            for (;;) { }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
