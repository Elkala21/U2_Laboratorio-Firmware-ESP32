/**
 * @file    main.c
 * @brief   Demo application of the Board Support Package (BSP).
 *
 * @details The program has two parts:
 *
 *          1. Startup test (runs once, about 8 seconds):
 *             - Each LED turns on and off, one by one.
 *             - Bar graph from 0 to 5 LEDs.
 *             - Binary counter from 0 to 31 on the 5 LEDs.
 *             - The RGB LED shows its 8 colors.
 *
 *          2. Interactive mode (forever), updated every 10 ms:
 *             | Button | Click                      | Long press (1 s)    |
 *             |--------|----------------------------|---------------------|
 *             | SW1    | Next RGB color             | RGB LED off         |
 *             | SW2    | Counter + 1 (LED 1 ... 4)  | Counter back to 0   |
 *             | BOOT   | While held: bar graph that grows with the hold time |
 *
 *             A long press always starts with a click (the click is reported when the
 *             button goes down, before the program knows how long it will be held).
 *
 *             LED 5 blinks every 500 ms to show the program is alive (timed with bsp_millis()).
 *
 *          Every wait uses the BSP delays, which run on the hardware timer of the
 *          timer driver / HAL (no FreeRTOS delays).
 *             Every event is printed on the serial monitor.
 */

#include <stdint.h>
#include <stdbool.h>
#include "esp_log.h"

#include "fw_err.h"
#include "bsp.h"

/* ======================================================================================================== */
/*                                              Configuration                                                */
/* ======================================================================================================== */

#define TEST_STEP_MS        200     /**< Time between steps of the startup test.                 */
#define HEARTBEAT_MS        500     /**< Blink period of LED 5.                                  */
#define BAR_STEP_MS         300     /**< While BOOT is held, one more LED is lit every BAR_STEP_MS. */
#define COUNTER_MAX         15      /**< The counter uses LED 1 ... LED 4 (4 bits: 0 ... 15).    */

static const char *TAG = "main";    /**< Tag for the log messages. */

/* ======================================================================================================== */
/*                                                 Helpers                                                   */
/* ======================================================================================================== */

/**
 * @brief Waits the given time using the BSP delay (hardware timer). Stops the program on error.
 * @param ms  Time in milliseconds.
 */
static void delay_ms(uint32_t ms)
{
    FW_ERR_CHECK(bsp_delay_ms(ms));
}

/**
 * @brief Shows the counter on LED 1 ... LED 4 without changing LED 5 (the heartbeat).
 * @param counter  Value from 0 to COUNTER_MAX.
 */
static void show_counter(uint8_t counter)
{
    uint8_t mask = counter;                     /* bits 0 ... 3 -> LED 1 ... LED 4 */

    if (bsp_led_is_on(BSP_LED_5)) {
        mask |= (1u << BSP_LED_5);              /* keep LED 5 as it is */
    }
    FW_ERR_CHECK(bsp_leds_write_mask(mask));
}

/* ======================================================================================================== */
/*                                              Startup test                                                 */
/* ======================================================================================================== */

/** @brief Turns each LED on and off, one by one, and prints its state. */
static void test_each_led(void)
{
    ESP_LOGI(TAG, "Test 1: each LED");

    for (int i = 0; i < BSP_LED_COUNT; i++) {
        bsp_led_t led = (bsp_led_t)i;

        FW_ERR_CHECK(bsp_led_on(led));
        ESP_LOGI(TAG, "  %s is on: %d", bsp_led_name(led), bsp_led_is_on(led));
        delay_ms(TEST_STEP_MS);

        FW_ERR_CHECK(bsp_led_off(led));
    }
}

/** @brief Shows a bar graph that grows from 0 to 5 LEDs and goes back to 0. */
static void test_bar_graph(void)
{
    ESP_LOGI(TAG, "Test 2: bar graph");

    for (uint8_t level = 0; level <= BSP_LED_COUNT; level++) {
        FW_ERR_CHECK(bsp_leds_show_level(level));
        delay_ms(TEST_STEP_MS);
    }
    for (int level = BSP_LED_COUNT; level >= 0; level--) {
        FW_ERR_CHECK(bsp_leds_show_level((uint8_t)level));
        delay_ms(TEST_STEP_MS);
    }
}

/** @brief Counts from 0 to 31 in binary on the 5 LEDs. */
static void test_binary_counter(void)
{
    ESP_LOGI(TAG, "Test 3: binary counter 0 ... 31");

    for (uint8_t n = 0; n <= BSP_LED_MASK_ALL; n++) {
        FW_ERR_CHECK(bsp_leds_write_mask(n));
        delay_ms(TEST_STEP_MS / 4);
    }

    ESP_LOGI(TAG, "  read back mask = 0x%02X (expected 0x%02X)", bsp_leds_read_mask(), BSP_LED_MASK_ALL);
    FW_ERR_CHECK(bsp_leds_all_off());
}

/** @brief Shows every color of the RGB LED, then tests the channel-by-channel function. */
static void test_rgb(void)
{
    ESP_LOGI(TAG, "Test 4: RGB colors");

    for (int i = 0; i < BSP_RGB_COLOR_COUNT; i++) {
        FW_ERR_CHECK(bsp_rgb_next());
        ESP_LOGI(TAG, "  %s", bsp_rgb_name(bsp_rgb_get()));
        delay_ms(TEST_STEP_MS * 2);
    }

    /* Same result as bsp_rgb_set(BSP_RGB_MAGENTA) */
    FW_ERR_CHECK(bsp_rgb_set_channels(true, false, true));
    ESP_LOGI(TAG, "  set_channels(R=1, G=0, B=1) -> %s", bsp_rgb_name(bsp_rgb_get()));
    delay_ms(TEST_STEP_MS * 2);

    FW_ERR_CHECK(bsp_rgb_off());
}

/** @brief Shows that invalid arguments are rejected instead of crashing. */
static void test_errors(void)
{
    ESP_LOGI(TAG, "Test 5: invalid arguments (errors expected)");

    fw_err_t err;

    err = bsp_led_on(BSP_LED_COUNT);
    ESP_LOGI(TAG, "  bsp_led_on(invalid)          -> %s", fw_err_to_name(err));

    err = bsp_leds_write_mask(0xFF);
    ESP_LOGI(TAG, "  bsp_leds_write_mask(0xFF)    -> %s", fw_err_to_name(err));

    err = bsp_leds_show_level(BSP_LED_COUNT + 1);
    ESP_LOGI(TAG, "  bsp_leds_show_level(6)       -> %s", fw_err_to_name(err));

    ESP_LOGI(TAG, "  bsp_btn_is_pressed(invalid)  -> %d", bsp_btn_is_pressed(BSP_BTN_COUNT));
}

/* ======================================================================================================== */
/*                                              Main program                                                 */
/* ======================================================================================================== */

/** @brief Application entry point (called by ESP-IDF). */
void app_main(void)
{
    /* ---------------------------------------- Initialization ---------------------------------------- */
    ESP_LOGI(TAG, "BSP demo on %s", BSP_BOARD_NAME);
    FW_ERR_CHECK(bsp_init());
    ESP_LOGI(TAG, "Time base running, t = %llu ms", (unsigned long long)bsp_millis());

    /* ---------------------------------------- Startup test ------------------------------------------ */
    test_each_led();
    test_bar_graph();
    test_binary_counter();
    test_rgb();
    test_errors();
    ESP_LOGI(TAG, "Startup test finished at t = %llu ms", (unsigned long long)bsp_millis());

    /* ---------------------------------------- Interactive mode -------------------------------------- */
    ESP_LOGI(TAG, "Interactive mode:");
    ESP_LOGI(TAG, "  SW1  click = next color,  long = RGB off");
    ESP_LOGI(TAG, "  SW2  click = counter + 1, long = counter 0");
    ESP_LOGI(TAG, "  BOOT hold  = bar graph");

    uint8_t  counter        = 0;              /* value shown on LED 1 ... LED 4 */
    uint64_t last_heartbeat = bsp_millis();   /* time of the last LED 5 toggle   */

    bsp_btn_clear_events();         /* ignore anything pressed during the test */
    show_counter(counter);

    while (1) {
        /* 1. Read the buttons (must happen every BSP_BTN_UPDATE_PERIOD_MS) */
        FW_ERR_CHECK(bsp_btn_update());

        /* 2. SW1: RGB color */
        if (bsp_btn_was_clicked(BSP_BTN_SW1)) {
            FW_ERR_CHECK(bsp_rgb_next());
            ESP_LOGI(TAG, "SW1 click -> color %s", bsp_rgb_name(bsp_rgb_get()));
        }
        if (bsp_btn_was_long_pressed(BSP_BTN_SW1)) {
            FW_ERR_CHECK(bsp_rgb_off());
            ESP_LOGI(TAG, "SW1 long press -> RGB off");
        }

        /* 3. SW2: counter */
        if (bsp_btn_was_clicked(BSP_BTN_SW2)) {
            counter++;
            if (counter > COUNTER_MAX) {
                counter = 0;
            }
            show_counter(counter);
            ESP_LOGI(TAG, "SW2 click -> counter = %u", counter);
        }
        if (bsp_btn_was_long_pressed(BSP_BTN_SW2)) {
            counter = 0;
            show_counter(counter);
            ESP_LOGI(TAG, "SW2 long press -> counter reset");
        }

        /* 4. BOOT: bar graph while held, counter again when released */
        if (bsp_btn_was_clicked(BSP_BTN_BOOT)) {
            ESP_LOGI(TAG, "BOOT pressed");
        }
        if (bsp_btn_is_pressed(BSP_BTN_BOOT)) {
            uint32_t level = bsp_btn_held_ms(BSP_BTN_BOOT) / BAR_STEP_MS;
            if (level > BSP_LED_COUNT) {
                level = BSP_LED_COUNT;
            }
            FW_ERR_CHECK(bsp_leds_show_level((uint8_t)level));
        }
        if (bsp_btn_was_released(BSP_BTN_BOOT)) {
            ESP_LOGI(TAG, "BOOT released");
            FW_ERR_CHECK(bsp_led_off(BSP_LED_5));
            show_counter(counter);
        }

        /* 5. Heartbeat on LED 5 (paused while BOOT uses all the LEDs) */
        uint64_t now = bsp_millis();
        if ((now - last_heartbeat) >= HEARTBEAT_MS) {
            last_heartbeat = now;
            if (!bsp_btn_is_pressed(BSP_BTN_BOOT)) {
                FW_ERR_CHECK(bsp_led_toggle(BSP_LED_5));
            }
        }

        /* 6. Wait until the next update */
        delay_ms(BSP_BTN_UPDATE_PERIOD_MS);
    }
}
