/**
 * @file    bsp.c
 * @brief   Board Support Package implementation for the ESP32 ITCH (Panther48) REV 1.0.
 *
 * @details This is the only place where board names (LED 1, SW1...) are translated
 *          into GPIO numbers and electrical levels. Pin numbers come from board_pins.h
 *          and every pin access goes through the GPIO driver (drv_gpio.h).
 *          Time functions use the general time base (timer G0 T0) through the
 *          timer driver (drv_timer.h) and the timer HAL (hal_timer.h).
 *
 *          How it is organized:
 *          - One table (array of structures) per kind of peripheral.
 *          - Small helper functions to check arguments and convert levels.
 *          - Public functions, grouped as in bsp.h.
 */

#include <stddef.h>
#include "bsp.h"
#include "board_pins.h"
#include "drv_gpio.h"
#include "drv_timer.h"      /* set_base_timer(), get_millis() */
#include "hal_timer.h"      /* hal_delay_us_ticks(), hal_delay_ms_ticks(), hal_delay_s_ticks() */

/* ======================================================================================================== */
/*                                              Private types                                                */
/* ======================================================================================================== */

/** @brief Description of one output on the board (a LED or an RGB channel). */
typedef struct {
    uint8_t     pin;            /**< GPIO number.                                     */
    int         logic;          /**< GPIO_ACTIVE_HIGH or GPIO_ACTIVE_LOW (board_pins.h). */
    const char *name;           /**< Printable name.                                  */
} bsp_output_t;

/** @brief Description and live state of one push button. */
typedef struct {
    /* Fixed data (filled in the table below) */
    uint8_t     pin;            /**< GPIO number.                                         */
    const char *name;           /**< Printable name.                                      */

    /* State (changed by bsp_btn_update()) */
    bool        pressed;        /**< Debounced state: true = pressed.                     */
    uint8_t     change_count;   /**< Consecutive readings different from @ref pressed.    */
    uint32_t    held_count;     /**< Number of updates the button has been held down.     */

    /* Events (set by bsp_btn_update(), cleared when the application reads them) */
    bool        click_event;    /**< The button went down.                                */
    bool        release_event;  /**< The button went up.                                  */
    bool        long_event;     /**< The button reached the long press time.              */
} bsp_button_t;

/* ======================================================================================================== */
/*                                              Board tables                                                 */
/* ======================================================================================================== */

/* If someone adds a LED to board_pins.h but not to bsp_led_t (or the opposite), compilation stops here. */
_Static_assert(BOARD_LED_COUNT == BSP_LED_COUNT, "board_pins.h and bsp_led_t do not match");

/** @brief Single-color LEDs, in the same order as ::bsp_led_t. */
static const bsp_output_t leds[BSP_LED_COUNT] = {
    [BSP_LED_1] = { BOARD_LED1_PIN, BOARD_LED_LOGIC, "LED1" },
    [BSP_LED_2] = { BOARD_LED2_PIN, BOARD_LED_LOGIC, "LED2" },
    [BSP_LED_3] = { BOARD_LED3_PIN, BOARD_LED_LOGIC, "LED3" },
    [BSP_LED_4] = { BOARD_LED4_PIN, BOARD_LED_LOGIC, "LED4" },
    [BSP_LED_5] = { BOARD_LED5_PIN, BOARD_LED_LOGIC, "LED5" },
};

/** @brief Number of channels of the RGB LED. */
#define RGB_CHANNEL_COUNT   3

/** @brief RGB channels. Index i matches bit i of ::bsp_rgb_color_t (0 = R, 1 = G, 2 = B). */
static const bsp_output_t rgb_channels[RGB_CHANNEL_COUNT] = {
    { BOARD_RGB_R_PIN, BOARD_RGB_LOGIC, "R" },
    { BOARD_RGB_G_PIN, BOARD_RGB_LOGIC, "G" },
    { BOARD_RGB_B_PIN, BOARD_RGB_LOGIC, "B" },
};

/** @brief Color names, indexed by the ::bsp_rgb_color_t value. */
static const char *const rgb_names[BSP_RGB_COLOR_COUNT] = {
    [BSP_RGB_OFF]     = "OFF",
    [BSP_RGB_RED]     = "RED",
    [BSP_RGB_GREEN]   = "GREEN",
    [BSP_RGB_BLUE]    = "BLUE",
    [BSP_RGB_YELLOW]  = "YELLOW",
    [BSP_RGB_CYAN]    = "CYAN",
    [BSP_RGB_MAGENTA] = "MAGENTA",
    [BSP_RGB_WHITE]   = "WHITE",
};

/** @brief Order used by bsp_rgb_next(). */
static const bsp_rgb_color_t rgb_sequence[BSP_RGB_COLOR_COUNT] = {
    BSP_RGB_OFF, BSP_RGB_RED, BSP_RGB_GREEN, BSP_RGB_BLUE,
    BSP_RGB_YELLOW, BSP_RGB_CYAN, BSP_RGB_MAGENTA, BSP_RGB_WHITE,
};

/** @brief Push buttons, in the same order as ::bsp_btn_t. State fields start at 0 / false. */
static bsp_button_t buttons[BSP_BTN_COUNT] = {
    [BSP_BTN_SW1]  = { .pin = BOARD_BTN_SW1_PIN,  .name = "SW1"  },
    [BSP_BTN_SW2]  = { .pin = BOARD_BTN_SW2_PIN,  .name = "SW2"  },
    [BSP_BTN_BOOT] = { .pin = BOARD_BTN_BOOT_PIN, .name = "BOOT" },
};

/* ======================================================================================================== */
/*                                              Private state                                                */
/* ======================================================================================================== */

static bool            initialized = false;        /**< true after a successful bsp_init(). */
static bsp_rgb_color_t rgb_current = BSP_RGB_OFF;  /**< Color currently shown by the RGB LED. */

/* ======================================================================================================== */
/*                                             Private helpers                                               */
/* ======================================================================================================== */

/**
 * @brief  Converts a logical state (on / pressed) into the electrical level of the pin.
 * @param  active  Logical state: true = on / pressed.
 * @param  logic   GPIO_ACTIVE_HIGH or GPIO_ACTIVE_LOW.
 * @return Electrical level: true = high (3.3 V), false = low (0 V).
 */
static bool to_level(bool active, int logic)
{
    if (logic == GPIO_ACTIVE_HIGH) {
        return active;
    }
    return !active;
}

/**
 * @brief  Converts the electrical level of a pin into a logical state.
 * @details The conversion is symmetric, so it is the same operation as to_level().
 * @param  level  Electrical level read from the pin.
 * @param  logic  GPIO_ACTIVE_HIGH or GPIO_ACTIVE_LOW.
 * @return Logical state: true = on / pressed.
 */
static bool from_level(bool level, int logic)
{
    return to_level(level, logic);
}

/**
 * @brief  Converts the pull setting of board_pins.h into the driver type.
 * @param  board_pull  GPIO_PULL_NONE, GPIO_PULLUP or GPIO_PULLDOWN.
 * @return Equivalent ::drv_gpio_pull_t value.
 */
static drv_gpio_pull_t to_drv_pull(int board_pull)
{
    if (board_pull == GPIO_PULLUP) {
        return DRV_GPIO_PULL_UP;
    }
    if (board_pull == GPIO_PULLDOWN) {
        return DRV_GPIO_PULL_DOWN;
    }
    return DRV_GPIO_PULL_NONE;
}

/** @brief  true if @p led is a real LED. */
static bool led_is_valid(bsp_led_t led)
{
    return ((unsigned)led < BSP_LED_COUNT);
}

/** @brief  true if @p btn is a real button. */
static bool btn_is_valid(bsp_btn_t btn)
{
    return ((unsigned)btn < BSP_BTN_COUNT);
}

/** @brief  true if @p color is one of the 8 colors. */
static bool color_is_valid(bsp_rgb_color_t color)
{
    return ((unsigned)color < BSP_RGB_COLOR_COUNT);
}

/**
 * @brief  Configures an output pin and leaves it OFF (no flash at startup).
 * @param  out  Output to configure.
 * @return Driver result.
 */
static fw_err_t config_output(const bsp_output_t *out)
{
    drv_gpio_config_t cfg = {
        .mode          = DRV_GPIO_OUTPUT,
        .pull          = DRV_GPIO_PULL_NONE,
        .initial_level = to_level(false, out->logic),
    };
    return drv_gpio_config(out->pin, &cfg);
}

/**
 * @brief  Configures a button pin as input with the pull defined in board_pins.h.
 * @param  btn  Button to configure.
 * @return Driver result.
 */
static fw_err_t config_button(const bsp_button_t *btn)
{
    drv_gpio_config_t cfg = {
        .mode          = DRV_GPIO_INPUT,
        .pull          = to_drv_pull(BOARD_BTN_PULL),
        .initial_level = false,                 /* not used by inputs */
    };
    return drv_gpio_config(btn->pin, &cfg);
}

/**
 * @brief  Turns an output on or off.
 * @param  out  Output to write.
 * @param  on   true = on.
 * @return Driver result.
 */
static fw_err_t write_output(const bsp_output_t *out, bool on)
{
    return drv_gpio_write(out->pin, to_level(on, out->logic));
}

/**
 * @brief  Reads the logical state of an output.
 * @param  out  Output to read.
 * @return true if the output is on. false if it is off or the read fails.
 */
static bool read_output(const bsp_output_t *out)
{
    bool level = false;
    if (drv_gpio_read(out->pin, &level) != FW_OK) {
        return false;
    }
    return from_level(level, out->logic);
}

/**
 * @brief  Reads the instantaneous logical state of a button.
 * @param  btn  Button to read.
 * @return true if pressed. false if released or the read fails.
 */
static bool read_button(const bsp_button_t *btn)
{
    bool level = false;
    if (drv_gpio_read(btn->pin, &level) != FW_OK) {
        return false;
    }
    return from_level(level, BOARD_BTN_LOGIC);
}

/**
 * @brief  Runs the debounce and event logic for one button.
 * @param  btn  Button to process.
 * @param  raw  Instantaneous reading (true = pressed).
 */
static void process_button(bsp_button_t *btn, bool raw)
{
    /* 1. Debounce: the new state is accepted only after BSP_BTN_DEBOUNCE_COUNT equal readings */
    if (raw == btn->pressed) {
        btn->change_count = 0;              /* no change, or it was just noise */
    } else {
        btn->change_count++;
        if (btn->change_count >= BSP_BTN_DEBOUNCE_COUNT) {
            btn->pressed      = raw;
            btn->change_count = 0;
            btn->held_count   = 0;

            if (btn->pressed) {
                btn->click_event = true;    /* went down */
            } else {
                btn->release_event = true;  /* went up */
            }
        }
    }

    /* 2. Hold time and long press (reported once, exactly when the limit is reached) */
    if (btn->pressed) {
        btn->held_count++;
        if (btn->held_count == BSP_BTN_LONG_PRESS_COUNT) {
            btn->long_event = true;
        }
    }
}

/**
 * @brief  Reads an event flag and clears it.
 * @param  event  Pointer to the flag.
 * @return Value of the flag before clearing it.
 */
static bool take_event(bool *event)
{
    bool value = *event;
    *event = false;
    return value;
}

/* ======================================================================================================== */
/*                                              Initialization                                               */
/* ======================================================================================================== */

fw_err_t bsp_init(void)
{
    fw_err_t err;

    if (initialized) {
        return FW_OK;
    }

    /* General time base (G0 T0, 1 us per tick), needed by bsp_millis() and the delays */
    err = set_base_timer();
    if (err != FW_OK) {
        return err;
    }

    /* LEDs */
    for (int i = 0; i < BSP_LED_COUNT; i++) {
        err = config_output(&leds[i]);
        if (err != FW_OK) {
            return err;
        }
    }

    /* RGB channels */
    for (int i = 0; i < RGB_CHANNEL_COUNT; i++) {
        err = config_output(&rgb_channels[i]);
        if (err != FW_OK) {
            return err;
        }
    }
    rgb_current = BSP_RGB_OFF;

    /* Buttons: start from the real state, so a button held at startup does not create a click */
    for (int i = 0; i < BSP_BTN_COUNT; i++) {
        err = config_button(&buttons[i]);
        if (err != FW_OK) {
            return err;
        }
        buttons[i].pressed       = read_button(&buttons[i]);
        buttons[i].change_count  = 0;
        buttons[i].held_count    = 0;
        buttons[i].click_event   = false;
        buttons[i].release_event = false;
        buttons[i].long_event    = false;
    }

    initialized = true;
    return FW_OK;
}

bool bsp_is_initialized(void)
{
    return initialized;
}

/* ======================================================================================================== */
/*                                                   LEDs                                                    */
/* ======================================================================================================== */

fw_err_t bsp_led_set(bsp_led_t led, bool on)
{
    if (!initialized) {
        return FW_ERR_INVALID_STATE;
    }
    if (!led_is_valid(led)) {
        return FW_ERR_INVALID_ARG;
    }
    return write_output(&leds[led], on);
}

fw_err_t bsp_led_on(bsp_led_t led)
{
    return bsp_led_set(led, true);
}

fw_err_t bsp_led_off(bsp_led_t led)
{
    return bsp_led_set(led, false);
}

fw_err_t bsp_led_toggle(bsp_led_t led)
{
    if (!initialized) {
        return FW_ERR_INVALID_STATE;
    }
    if (!led_is_valid(led)) {
        return FW_ERR_INVALID_ARG;
    }
    return drv_gpio_toggle(leds[led].pin);  /* inverting does not depend on the active logic */
}

bool bsp_led_is_on(bsp_led_t led)
{
    if (!initialized || !led_is_valid(led)) {
        return false;
    }
    return read_output(&leds[led]);
}

fw_err_t bsp_leds_write_mask(uint8_t mask)
{
    if (!initialized) {
        return FW_ERR_INVALID_STATE;
    }
    if ((mask & ~BSP_LED_MASK_ALL) != 0) {
        return FW_ERR_INVALID_ARG;
    }

    for (int i = 0; i < BSP_LED_COUNT; i++) {
        bool on = ((mask >> i) & 1u) != 0;     /* bit i -> LED i+1 */
        fw_err_t err = write_output(&leds[i], on);
        if (err != FW_OK) {
            return err;
        }
    }
    return FW_OK;
}

uint8_t bsp_leds_read_mask(void)
{
    uint8_t mask = 0;

    if (!initialized) {
        return 0;
    }
    for (int i = 0; i < BSP_LED_COUNT; i++) {
        if (read_output(&leds[i])) {
            mask |= (uint8_t)(1u << i);
        }
    }
    return mask;
}

fw_err_t bsp_leds_all_on(void)
{
    return bsp_leds_write_mask(BSP_LED_MASK_ALL);
}

fw_err_t bsp_leds_all_off(void)
{
    return bsp_leds_write_mask(0);
}

fw_err_t bsp_leds_show_level(uint8_t level)
{
    if (level > BSP_LED_COUNT) {
        return FW_ERR_INVALID_ARG;
    }
    /* (1 << level) - 1 gives 'level' ones from the right: 3 -> 0b00111 */
    uint8_t mask = (uint8_t)((1u << level) - 1u);
    return bsp_leds_write_mask(mask);
}

const char *bsp_led_name(bsp_led_t led)
{
    if (!led_is_valid(led)) {
        return "?";
    }
    return leds[led].name;
}

/* ======================================================================================================== */
/*                                                 RGB LED                                                   */
/* ======================================================================================================== */

fw_err_t bsp_rgb_set(bsp_rgb_color_t color)
{
    if (!initialized) {
        return FW_ERR_INVALID_STATE;
    }
    if (!color_is_valid(color)) {
        return FW_ERR_INVALID_ARG;
    }

    for (int i = 0; i < RGB_CHANNEL_COUNT; i++) {
        bool on = (((unsigned)color >> i) & 1u) != 0;  /* bit i -> channel i */
        fw_err_t err = write_output(&rgb_channels[i], on);
        if (err != FW_OK) {
            return err;
        }
    }

    rgb_current = color;
    return FW_OK;
}

fw_err_t bsp_rgb_set_channels(bool red, bool green, bool blue)
{
    unsigned color = 0;

    if (red) {
        color |= BSP_RGB_RED;
    }
    if (green) {
        color |= BSP_RGB_GREEN;
    }
    if (blue) {
        color |= BSP_RGB_BLUE;
    }
    return bsp_rgb_set((bsp_rgb_color_t)color);
}

fw_err_t bsp_rgb_off(void)
{
    return bsp_rgb_set(BSP_RGB_OFF);
}

bsp_rgb_color_t bsp_rgb_get(void)
{
    return rgb_current;
}

fw_err_t bsp_rgb_next(void)
{
    /* Find the current color in the sequence and move to the next one (wrapping at the end) */
    int index = 0;
    for (int i = 0; i < BSP_RGB_COLOR_COUNT; i++) {
        if (rgb_sequence[i] == rgb_current) {
            index = i;
            break;
        }
    }
    index = (index + 1) % BSP_RGB_COLOR_COUNT;
    return bsp_rgb_set(rgb_sequence[index]);
}

const char *bsp_rgb_name(bsp_rgb_color_t color)
{
    if (!color_is_valid(color)) {
        return "?";
    }
    return rgb_names[color];
}

/* ======================================================================================================== */
/*                                                   Time                                                    */
/* ======================================================================================================== */

uint64_t bsp_millis(void)
{
    return get_millis();
}

fw_err_t bsp_delay_us(uint32_t us)
{
    return hal_delay_us_ticks(us);
}

fw_err_t bsp_delay_ms(uint32_t ms)
{
    return hal_delay_ms_ticks(ms);
}

fw_err_t bsp_delay_s(uint32_t s)
{
    return hal_delay_s_ticks(s);
}

/* ======================================================================================================== */
/*                                                 Buttons                                                   */
/* ======================================================================================================== */

fw_err_t bsp_btn_update(void)
{
    if (!initialized) {
        return FW_ERR_INVALID_STATE;
    }

    for (int i = 0; i < BSP_BTN_COUNT; i++) {
        bool level = false;
        fw_err_t err = drv_gpio_read(buttons[i].pin, &level);
        if (err != FW_OK) {
            return err;
        }
        process_button(&buttons[i], from_level(level, BOARD_BTN_LOGIC));
    }
    return FW_OK;
}

bool bsp_btn_read_raw(bsp_btn_t btn)
{
    if (!initialized || !btn_is_valid(btn)) {
        return false;
    }
    return read_button(&buttons[btn]);
}

bool bsp_btn_is_pressed(bsp_btn_t btn)
{
    if (!initialized || !btn_is_valid(btn)) {
        return false;
    }
    return buttons[btn].pressed;
}

bool bsp_btn_was_clicked(bsp_btn_t btn)
{
    if (!initialized || !btn_is_valid(btn)) {
        return false;
    }
    return take_event(&buttons[btn].click_event);
}

bool bsp_btn_was_released(bsp_btn_t btn)
{
    if (!initialized || !btn_is_valid(btn)) {
        return false;
    }
    return take_event(&buttons[btn].release_event);
}

bool bsp_btn_was_long_pressed(bsp_btn_t btn)
{
    if (!initialized || !btn_is_valid(btn)) {
        return false;
    }
    return take_event(&buttons[btn].long_event);
}

uint32_t bsp_btn_held_ms(bsp_btn_t btn)
{
    if (!initialized || !btn_is_valid(btn) || !buttons[btn].pressed) {
        return 0;
    }
    return buttons[btn].held_count * BSP_BTN_UPDATE_PERIOD_MS;
}

void bsp_btn_clear_events(void)
{
    for (int i = 0; i < BSP_BTN_COUNT; i++) {
        buttons[i].click_event   = false;
        buttons[i].release_event = false;
        buttons[i].long_event    = false;
    }
}

const char *bsp_btn_name(bsp_btn_t btn)
{
    if (!btn_is_valid(btn)) {
        return "?";
    }
    return buttons[btn].name;
}
