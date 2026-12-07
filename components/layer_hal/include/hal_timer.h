#ifndef HAL_TIMER_H
#define HAL_TIMER_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "fw_err.h"

#include "esp_intr_alloc.h"
#include "esp_intr_types.h"
#include "soc/interrupts.h"
#include "timer_regs.h"

/** @brief Grupos de timers disponibles */
typedef enum {G0, G1} avail_timer_groups_e_t;

/** @brief Timers dentro de grupo disponibles */
typedef enum {T0, T1} avail_timer_inGroups_e_t;

/* G0T0 Que se reserva para la base de tiempo general. No se asigna a usuarios en el HIGH-LAYER. */
#define HAL_MASTER_TIMER_GROUP  G0
#define HAL_MASTER_TIMER_SEL    T0
#define HAL_MASTER_TIMER_DIVIDER    80

typedef void(*timer_callback_t)(void); //Puntero a función sin valor de retorno ni parámetros.

/** @brief Parámetros de configuración de un timer*/
typedef struct {
    uint64_t timer_ticks;               /**< Periodo en ticks de 80MHz/divider */
    uint32_t autoreload;                /**< 1 = Repeat. 0 = Single shot. */
    uint16_t divider;                   /**< Reloj resultante = 80MHz/divder */
    bool ascending_count;               /**< False = cuenta descendente */ 
    timer_callback_t callback_func;     /**< Callback de interrupción. NULL = Sin interrupción. Debe ser IRAM_ATTR*/
    intr_handle_t *free_handle;         /**< Obligatorio para callback. Ubicación donde se guarda handle de ISR*/
} timer_config_t;

fw_err_t hal_master_timer_init(void);

fw_err_t hal_timer_alarm_enable(avail_timer_groups_e_t, avail_timer_inGroups_e_t);

fw_err_t hal_timer_start(avail_timer_groups_e_t, avail_timer_inGroups_e_t);

fw_err_t hal_timer_stop(avail_timer_groups_e_t, avail_timer_inGroups_e_t);

fw_err_t hal_timer_clr_int(avail_timer_groups_e_t, avail_timer_inGroups_e_t);

fw_err_t hal_timer_restart(avail_timer_groups_e_t, avail_timer_inGroups_e_t, uint64_t);

fw_err_t hal_timer_reset(avail_timer_groups_e_t, avail_timer_inGroups_e_t, uint64_t);

fw_err_t hal_timer_configure(avail_timer_groups_e_t, avail_timer_inGroups_e_t, timer_config_t);

fw_err_t hal_timer_get_time_us(avail_timer_groups_e_t, avail_timer_inGroups_e_t, uint64_t*);

fw_err_t hal_master_timer_get_time_us(uint64_t*);

fw_err_t hal_delay_us_ticks(uint64_t);

fw_err_t hal_delay_ms_ticks(uint64_t);

fw_err_t hal_delay_s_ticks(uint64_t);

#endif