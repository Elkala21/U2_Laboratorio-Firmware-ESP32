#ifndef DRV_TIMER_H
#define DRV_TIMER_H

#include "hal_timer.h"

typedef enum{ SECONDS_SCALE = 1, MS_SCALE = 1000, US_SCALE = 1000000} preset_prescales_e; /**< Escalas predefinidas. Ticks/seg. Solo US es alcanzable con prescaler. */

typedef enum {TIMER1, TIMER2, TIMER3, TIMER4}   hal_avail_timers_e;     /** Timers disponibles para el usuario. TIMER1 corresponde a G0T0, que registra el tiempo genérico, modificar a discreción. */
typedef enum {DISABLED, ENABLED}                hal_autoreload_e;       /** DISABLED = Single-shot, ENABLED = autorecargarse */

fw_err_t    drv_configure_timer(hal_avail_timers_e selected_timer, uint64_t time_us, hal_autoreload_e autoreload_enable, bool counts_up, timer_callback_t app_main_intr_func);
fw_err_t    set_base_timer(void);
uint64_t    get_millis(void);
fw_err_t    drv_stop_timer(hal_avail_timers_e selected_timer);
fw_err_t    drv_start_timer(hal_avail_timers_e selected_timer);
fw_err_t    drv_restart_timer(hal_avail_timers_e sel_timer);
fw_err_t    drv_reset_timer(hal_avail_timers_e sel_timer);

#endif