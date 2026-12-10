/**
 * @file    board_pins.h
 * @brief   Complete pin map of the ESP32 ITCH (Panther48) REV 1.0 board.
 *
 * @details Taken directly from the REV 1.0 schematic (drawn by Miguel Maldonado, 2022-07-05).
 *
 *          RULE: this is the ONLY file of the project that contains raw GPIO numbers.
 *          Upper layers (BSP, APP) use these names, never the numbers.
 *          If the board revision changes, only this file has to be edited.
 *
 *          This header is private to the BSP: the application must not include it.
 *
 * @note    Processor: Tensilica Xtensa LX6, 160 MHz.
 * @author  Ana Paola Cardona Valenzuela
 * @author  Emiliano Perez Dyck
 * @author  Luis Adrian Anchondo Carreón
 * @date    Created 02/06/2026, updated 04/06/2026
 */

#ifndef BOARD_PINS_H
#define BOARD_PINS_H

/* ======================================================================================================== */
/*                       Configuration values used by the macros of this file                               */
/*                    (plain numbers; the BSP translates them to driver types)                              */
/* ======================================================================================================== */

#define GPIO_ACTIVE_LOW         0   /**< The peripheral is active with a LOW level.  */
#define GPIO_ACTIVE_HIGH        1   /**< The peripheral is active with a HIGH level. */

#define GPIO_PULL_NONE          0   /**< No internal pull resistor. */
#define GPIO_PULLUP             1   /**< Internal pull-up.          */
#define GPIO_PULLDOWN           2   /**< Internal pull-down.        */

#define INT_EDGE_NEG            0   /**< Falling edge. */
#define INT_EDGE_POS            1   /**< Rising edge.  */

/* ======================================================================================================== */
/*  Single-color LEDs                                                                                        */
/*  Circuit: 3.3 V -> R (470 ohm) -> LED -> GPIO                                                             */
/*  Active LOW: the cathode goes to the GPIO, so GPIO = 0 turns the LED on.                                  */
/*  Parts: U5-U9 (0603), R9-R13 (470 ohm)                                                                    */
/* ======================================================================================================== */

#define BOARD_LED1_PIN          2   /**< IO2  - U9   */
#define BOARD_LED2_PIN          4   /**< IO4  - U8   */
#define BOARD_LED3_PIN         16   /**< IO16 - U7   */
#define BOARD_LED4_PIN         17   /**< IO17 - U6   */
#define BOARD_LED5_PIN          5   /**< IO5  - LEDB (D803) */

#define BOARD_LED_LOGIC         GPIO_ACTIVE_LOW     /**< Cathode to GPIO (see circuit above). */
#define BOARD_LED_COUNT         5                   /**< Number of single-color LEDs.         */

/* ======================================================================================================== */
/*  RGB LED (common anode to 3.3 V, cathodes to GPIO)                                                        */
/*  Active LOW: GPIO = 0 turns that channel on.                                                              */
/*  Part: FM-B2020RGBA-HG. Resistors: R14 (470 ohm) -> IO14 R, R15 (470 ohm) -> IO12 B, R16 (470 ohm) -> IO13 G */
/*  NOTE: the board silkscreen says "RBG" (not RGB). The real order is IO14 = red, IO12 = blue, IO13 = green. */
/* ======================================================================================================== */

#define BOARD_RGB_R_PIN        14   /**< IO14 - red channel   */
#define BOARD_RGB_G_PIN        13   /**< IO13 - green channel */
#define BOARD_RGB_B_PIN        12   /**< IO12 - blue channel  */

#define BOARD_RGB_LOGIC         GPIO_ACTIVE_LOW     /**< Common anode. */

/* ======================================================================================================== */
/*  Push buttons                                                                                             */
/*  Circuit: GPIO -> C (100 nF) -> GND, plus external pull-up to 3.3 V.                                      */
/*  Pressing the button connects the GPIO to GND -> LOW level.                                               */
/*  Active LOW: pressed = LOW. Part: TS-1109S-C-D                                                            */
/* ======================================================================================================== */

#define BOARD_BTN_SW1_PIN      18   /**< IO18 - SW1  */
#define BOARD_BTN_SW2_PIN      19   /**< IO19 - SW2  */
#define BOARD_BTN_BOOT_PIN      0   /**< IO0  - BOOT (shared with the bootloader) */

#define BOARD_BTN_PULL          GPIO_PULLUP         /**< Internal pull-up, backs up the external one. */
#define BOARD_BTN_LOGIC         GPIO_ACTIVE_LOW     /**< Pressed = LOW.                               */
#define BOARD_BTN_IRQ_EDGE      INT_EDGE_NEG        /**< Falling edge when pressed.                   */

/* ======================================================================================================== */
/*  I2C OLED display 128x64                                                                                  */
/*  Part: OLED1. Connector: PZ254V-11-02P. Bus pull-ups R17, R18 (10 k to 3.3 V) already on the board.     */
/* ======================================================================================================== */

#define BOARD_OLED_SDA_PIN     21   /**< IO21 - I2C SDA */
#define BOARD_OLED_SCL_PIN     22   /**< IO22 - I2C SCL */

/* ======================================================================================================== */
/*  Analog sensors (ADC1, 12 bits, 3.3 V reference)                                                          */
/*  These pins are input-only: no pull resistors and no output. Connectors: H1, H2 (PZ254V-11-02P).          */
/* ======================================================================================================== */

#define BOARD_NTC_PIN          36   /**< SENSOR_VP (IO36 / ADC1_CH0) - NTC 10 k 3950 */
#define BOARD_LDR_PIN          39   /**< SENSOR_VN (IO39 / ADC1_CH3) - LDR GL5537-1  */

/* ======================================================================================================== */
/*  External crystal (RESERVED - never use as GPIO). Part: K1.                                               */
/* ======================================================================================================== */

#define BOARD_XTAL_N_PIN       32   /**< IO32 - XTAL_N (reserved) */
#define BOARD_XTAL_P_PIN       33   /**< IO33 - XTAL_P (reserved) */

/* ======================================================================================================== */
/*  UART (CH340C USB <-> serial). Usual programming / debug speed: 115200 baud.                              */
/* ======================================================================================================== */

#define BOARD_UART_TX_PIN       1   /**< TXD0 - to CH340C RXD   */
#define BOARD_UART_RX_PIN       3   /**< RXD0 - from CH340C TXD */

/* ======================================================================================================== */
/*  CH340C control pins (hardware reset / bootloader)                                                        */
/*  Handled automatically by the Q1/Q2 + R1/R2 circuit. Do not touch them from the application.             */
/* ======================================================================================================== */

#define BOARD_EN_PIN           -1   /**< EN - driven by Q1 (do not use)       */
#define BOARD_IO0_CTRL_PIN     -1   /**< IO0 control - driven by Q2 (do not use) */

/* ======================================================================================================== */
/*  Summary of pins free for the user                                                                        */
/* ======================================================================================================== */
/*  Free outputs:  none in REV 1.0 (all are mapped).                                                         */
/*  Free inputs:   IO34, IO35 (input-only, no internal pull).                                                */
/*  IO32, IO33:    reserved for the crystal.                                                                 */
/*  IO6 - IO11:    reserved for the internal SPI flash (not accessible).                                     */

#endif /* BOARD_PINS_H */
