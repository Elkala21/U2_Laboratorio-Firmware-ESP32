/**
 * @file    bsp.h
 * @brief   Board Support Package for the ESP32 ITCH (Panther48) REV 1.0 board.
 *
 * @details The BSP lets the application use the board peripherals by NAME
 *          (LED 1, SW1, RGB LED...) instead of by GPIO number. It also hides
 *          the electrical logic (active-high / active-low) of each peripheral:
 *          for the whole API, "on" means the LED is lit and "pressed" means the
 *          button is being pushed, no matter the real voltage on the pin.
 *
 *          Peripherals covered:
 *          - 5 single-color LEDs (LED 1 ... LED 5).
 *          - 1 RGB LED (8 colors: each channel is on or off).
 *          - 3 push buttons (SW1, SW2, BOOT) with debounce and events:
 *            click, release and long press.
 *          - Time: milliseconds since startup and blocking delays (us, ms, s),
 *            built on the general time base of the timer driver / HAL (G0 T0, 1 tick = 1 us).
 *
 *          Basic usage:
 *          @code
 *          bsp_init();
 *          bsp_led_on(BSP_LED_1);
 *          bsp_rgb_set(BSP_RGB_GREEN);
 *
 *          while (1) {
 *              bsp_btn_update();                   // every BSP_BTN_UPDATE_PERIOD_MS
 *              if (bsp_btn_was_clicked(BSP_BTN_SW1)) {
 *                  bsp_led_toggle(BSP_LED_2);
 *              }
 *              bsp_delay_ms(BSP_BTN_UPDATE_PERIOD_MS);
 *          }
 *          @endcode
 *
 *          Return values:
 *          - Functions that DO something (set, toggle, init...) return ::fw_err_t.
 *          - Functions that ASK something (is_pressed, was_clicked...) return a
 *            plain value. They return false / 0 when the argument is invalid or
 *            the BSP is not initialized, so they are always safe to call.
 *
 * @note    Dependencies: fw_err.h (public); drv_gpio.h, drv_timer.h, hal_timer.h and board_pins.h (private).
 */

#ifndef BSP_H
#define BSP_H

#include <stdint.h>
#include <stdbool.h>
#include "fw_err.h"

/* ======================================================================================================== */
/*                                              Board information                                            */
/* ======================================================================================================== */

/** @brief Human readable board name. */
#define BSP_BOARD_NAME              "ESP32 ITCH Panther48 REV 1.0"

/* ======================================================================================================== */
/*                                             Button configuration                                          */
/* ======================================================================================================== */

/**
 * @brief Period, in milliseconds, at which the application must call bsp_btn_update().
 * @note  All button times below are counted in "updates", so they depend on this period.
 */
#define BSP_BTN_UPDATE_PERIOD_MS    10

/** @brief Number of equal consecutive readings needed to accept a new button state (3 x 10 ms = 30 ms). */
#define BSP_BTN_DEBOUNCE_COUNT      3

/** @brief Updates a button must stay pressed to report a long press (100 x 10 ms = 1 s). */
#define BSP_BTN_LONG_PRESS_COUNT    100

/* ======================================================================================================== */
/*                                                    Types                                                  */
/* ======================================================================================================== */

/** @brief Single-color LEDs of the board. */
typedef enum {
    BSP_LED_1,          /**< U9,  GPIO2  */
    BSP_LED_2,          /**< U8,  GPIO4  */
    BSP_LED_3,          /**< U7,  GPIO16 */
    BSP_LED_4,          /**< U6,  GPIO17 */
    BSP_LED_5,          /**< D803 (LEDB), GPIO5 */
    BSP_LED_COUNT       /**< Number of LEDs (not a real LED). */
} bsp_led_t;

/** @brief Mask with every LED bit set (bit n = LED n+1). */
#define BSP_LED_MASK_ALL    ((uint8_t)((1u << BSP_LED_COUNT) - 1u))

/** @brief Push buttons of the board. */
typedef enum {
    BSP_BTN_SW1,        /**< SW1,  GPIO18 */
    BSP_BTN_SW2,        /**< SW2,  GPIO19 */
    BSP_BTN_BOOT,       /**< BOOT, GPIO0. Do not keep it pressed during reset (enters bootloader). */
    BSP_BTN_COUNT       /**< Number of buttons (not a real button). */
} bsp_btn_t;

/**
 * @brief Colors of the RGB LED.
 * @details The value is a mask of channels: bit 0 = red, bit 1 = green, bit 2 = blue.
 *          Mixed colors are just several channels on at the same time.
 */
typedef enum {
    BSP_RGB_OFF     = 0,                                            /**< All channels off. */
    BSP_RGB_RED     = (1 << 0),                                     /**< Red only.         */
    BSP_RGB_GREEN   = (1 << 1),                                     /**< Green only.       */
    BSP_RGB_BLUE    = (1 << 2),                                     /**< Blue only.        */
    BSP_RGB_YELLOW  = BSP_RGB_RED   | BSP_RGB_GREEN,                /**< Red + green.      */
    BSP_RGB_CYAN    = BSP_RGB_GREEN | BSP_RGB_BLUE,                 /**< Green + blue.     */
    BSP_RGB_MAGENTA = BSP_RGB_RED   | BSP_RGB_BLUE,                 /**< Red + blue.       */
    BSP_RGB_WHITE   = BSP_RGB_RED   | BSP_RGB_GREEN | BSP_RGB_BLUE  /**< All channels on.  */
} bsp_rgb_color_t;

/** @brief Number of different RGB colors (from BSP_RGB_OFF to BSP_RGB_WHITE). */
#define BSP_RGB_COLOR_COUNT     8

/* ======================================================================================================== */
/*                                                Initialization                                             */
/* ======================================================================================================== */

/**
 * @brief  Configures every LED, the RGB LED, every button and starts the general time base.
 * @details All outputs start OFF. Calling it again does nothing and returns FW_OK.
 * @return FW_OK on success, or the first error returned by the GPIO or timer driver.
 */
fw_err_t bsp_init(void);

/**
 * @brief  Tells if bsp_init() was already called successfully.
 * @return true if the BSP is ready to use.
 */
bool bsp_is_initialized(void);

/* ======================================================================================================== */
/*                                                     LEDs                                                  */
/* ======================================================================================================== */

/**
 * @brief  Turns a LED on or off.
 * @param  led  LED to change.
 * @param  on   true = lit, false = off.
 * @return FW_OK, FW_ERR_INVALID_ARG (bad LED) or FW_ERR_INVALID_STATE (BSP not initialized).
 */
fw_err_t bsp_led_set(bsp_led_t led, bool on);

/**
 * @brief  Turns a LED on. Same as bsp_led_set(led, true).
 * @param  led  LED to turn on.
 * @return Same as bsp_led_set().
 */
fw_err_t bsp_led_on(bsp_led_t led);

/**
 * @brief  Turns a LED off. Same as bsp_led_set(led, false).
 * @param  led  LED to turn off.
 * @return Same as bsp_led_set().
 */
fw_err_t bsp_led_off(bsp_led_t led);

/**
 * @brief  Inverts the state of a LED (on -> off, off -> on).
 * @param  led  LED to toggle.
 * @return Same as bsp_led_set().
 */
fw_err_t bsp_led_toggle(bsp_led_t led);

/**
 * @brief  Tells if a LED is on.
 * @param  led  LED to check.
 * @return true if the LED is lit. false if it is off or the argument is invalid.
 */
bool bsp_led_is_on(bsp_led_t led);

/**
 * @brief  Writes all the LEDs at once using a bit mask.
 * @details Bit n controls LED n+1 (bit 0 = LED 1 ... bit 4 = LED 5). 1 = on.
 *          Example: 0x05 (0b00101) turns on LED 1 and LED 3, the rest off.
 * @param  mask  LED mask. Only bits inside ::BSP_LED_MASK_ALL are allowed.
 * @return FW_OK, FW_ERR_INVALID_ARG (bits out of range) or FW_ERR_INVALID_STATE.
 */
fw_err_t bsp_leds_write_mask(uint8_t mask);

/**
 * @brief  Reads the state of all the LEDs as a bit mask (same format as bsp_leds_write_mask()).
 * @return LED mask. 0 if the BSP is not initialized.
 */
uint8_t bsp_leds_read_mask(void);

/**
 * @brief  Turns every LED on.
 * @return Same as bsp_leds_write_mask().
 */
fw_err_t bsp_leds_all_on(void);

/**
 * @brief  Turns every LED off.
 * @return Same as bsp_leds_write_mask().
 */
fw_err_t bsp_leds_all_off(void);

/**
 * @brief  Shows a level as a bar graph: the first @p level LEDs on, the rest off.
 * @details Example: level 3 -> LED 1, 2 and 3 on; LED 4 and 5 off.
 * @param  level  Number of LEDs to light, from 0 to ::BSP_LED_COUNT.
 * @return FW_OK, FW_ERR_INVALID_ARG (level too big) or FW_ERR_INVALID_STATE.
 */
fw_err_t bsp_leds_show_level(uint8_t level);

/**
 * @brief  Gets the printable name of a LED ("LED1", "LED2"...).
 * @param  led  LED.
 * @return Constant text. "?" if the LED is invalid.
 */
const char *bsp_led_name(bsp_led_t led);

/* ======================================================================================================== */
/*                                                   RGB LED                                                 */
/* ======================================================================================================== */

/**
 * @brief  Sets the color of the RGB LED.
 * @param  color  One of the ::bsp_rgb_color_t values.
 * @return FW_OK, FW_ERR_INVALID_ARG (bad color) or FW_ERR_INVALID_STATE.
 */
fw_err_t bsp_rgb_set(bsp_rgb_color_t color);

/**
 * @brief  Sets each RGB channel separately.
 * @param  red    true = red channel on.
 * @param  green  true = green channel on.
 * @param  blue   true = blue channel on.
 * @return Same as bsp_rgb_set().
 */
fw_err_t bsp_rgb_set_channels(bool red, bool green, bool blue);

/**
 * @brief  Turns the RGB LED off. Same as bsp_rgb_set(BSP_RGB_OFF).
 * @return Same as bsp_rgb_set().
 */
fw_err_t bsp_rgb_off(void);

/**
 * @brief  Gets the color currently shown by the RGB LED.
 * @return Current color. BSP_RGB_OFF if the BSP is not initialized.
 */
bsp_rgb_color_t bsp_rgb_get(void);

/**
 * @brief  Changes the RGB LED to the next color (OFF -> RED -> GREEN -> ... -> WHITE -> OFF).
 * @return Same as bsp_rgb_set().
 */
fw_err_t bsp_rgb_next(void);

/**
 * @brief  Gets the printable name of a color ("RED", "CYAN"...).
 * @param  color  Color.
 * @return Constant text. "?" if the color is invalid.
 */
const char *bsp_rgb_name(bsp_rgb_color_t color);

/* ======================================================================================================== */
/*                                                    Time                                                   */
/* ======================================================================================================== */

/**
 * @brief  Milliseconds elapsed since the general time base was started (inside bsp_init()).
 * @details Uses get_millis() from the timer driver. The time base is the hardware timer G0 T0
 *          counting 1 us per tick, so it does not overflow in practice (64 bits).
 * @return Milliseconds since startup. 0 if the time base is not available.
 */
uint64_t bsp_millis(void);

/**
 * @brief  Blocking wait in microseconds.
 * @details Busy wait on the general time base (hal_delay_us_ticks()).
 *          It does NOT give the CPU to other tasks while waiting, but it keeps the
 *          watchdog fed, so long waits do not reset the board.
 * @param  us  Time to wait, in microseconds.
 * @return FW_OK, or FW_ERR_INVALID_STATE if the time base is stopped.
 */
fw_err_t bsp_delay_us(uint32_t us);

/**
 * @brief  Blocking wait in milliseconds. See bsp_delay_us() for the details.
 * @param  ms  Time to wait, in milliseconds.
 * @return Same as bsp_delay_us().
 */
fw_err_t bsp_delay_ms(uint32_t ms);

/**
 * @brief  Blocking wait in seconds. See bsp_delay_us() for the details.
 * @param  s  Time to wait, in seconds.
 * @return Same as bsp_delay_us().
 */
fw_err_t bsp_delay_s(uint32_t s);

/* ======================================================================================================== */
/*                                                   Buttons                                                 */
/* ======================================================================================================== */

/**
 * @brief  Reads every button and updates its debounced state and events.
 * @details Must be called periodically, every ::BSP_BTN_UPDATE_PERIOD_MS milliseconds.
 *          All the functions below (except bsp_btn_read_raw()) use the result of this one.
 * @return FW_OK, FW_ERR_INVALID_STATE (BSP not initialized) or a GPIO driver error.
 */
fw_err_t bsp_btn_update(void);

/**
 * @brief  Reads the instantaneous state of a button, WITHOUT debounce.
 * @details Useful for quick tests. For normal use prefer bsp_btn_is_pressed().
 * @param  btn  Button to read.
 * @return true if the button is pressed right now. false if released or invalid.
 */
bool bsp_btn_read_raw(bsp_btn_t btn);

/**
 * @brief  Tells if a button is pressed (debounced state).
 * @param  btn  Button to check.
 * @return true while the button is held down.
 */
bool bsp_btn_is_pressed(bsp_btn_t btn);

/**
 * @brief  Tells if a button was pushed down since the last call.
 * @details The event is cleared when this function reads it, so it returns true only once per click.
 * @param  btn  Button to check.
 * @return true once for every press.
 */
bool bsp_btn_was_clicked(bsp_btn_t btn);

/**
 * @brief  Tells if a button was let go since the last call.
 * @details The event is cleared when this function reads it.
 * @param  btn  Button to check.
 * @return true once for every release.
 */
bool bsp_btn_was_released(bsp_btn_t btn);

/**
 * @brief  Tells if a button has been held for ::BSP_BTN_LONG_PRESS_COUNT updates.
 * @details Reported only once per press, even if the button is kept down.
 *          The event is cleared when this function reads it.
 * @param  btn  Button to check.
 * @return true once when the hold time is reached.
 */
bool bsp_btn_was_long_pressed(bsp_btn_t btn);

/**
 * @brief  Time the button has been held down in the current press.
 * @param  btn  Button to check.
 * @return Milliseconds held. 0 if the button is released or invalid.
 */
uint32_t bsp_btn_held_ms(bsp_btn_t btn);

/**
 * @brief  Clears every pending event (click, release, long press) of every button.
 * @details Useful after a long blocking task, so old clicks are not processed late.
 */
void bsp_btn_clear_events(void);

/**
 * @brief  Gets the printable name of a button ("SW1", "SW2", "BOOT").
 * @param  btn  Button.
 * @return Constant text. "?" if the button is invalid.
 */
const char *bsp_btn_name(bsp_btn_t btn);

#endif /* BSP_H */
