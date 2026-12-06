#include "drv_timer.h"

/*
TO-DO LIST:

URG|NIMP
- N/A

NURG|IMP
- Añadir validación de selección de opciones del usuario.
- Añadir retorno de errores y revisión parámetros.
- Formato doxygen.

NURG|NIMP
- N/A
*/

#define TICK_US_DIVIDER 80

static uint64_t saved_reset_times[4];

static intr_handle_t timer_free_handles[4];


static fw_err_t sort_group_and_timer(hal_avail_timers_e selected_timer, avail_timer_groups_e_t*group_ptr_out, avail_timer_inGroups_e_t* timer_ptr_out){
    if((unsigned)selected_timer > TIMER4) return FW_ERR_INVALID_ARG;
    //Timer 1 y 2 de la app son de G0, Timer 3 y 4 son de G1
    *group_ptr_out = ((selected_timer == TIMER1 || selected_timer == TIMER2)? G0 : G1);
    //Timer 1 y 3 de la app serian el timer0 de sus respectivos grupos
    *timer_ptr_out = ((selected_timer == TIMER1 || selected_timer == TIMER3)? T0 : T1);
    return FW_OK;
}

static bool is_reserved_timer(avail_timer_groups_e_t g, avail_timer_inGroups_e_t t){
    return ((g == HAL_MASTER_TIMER_GROUP) && (t == HAL_MASTER_TIMER_SEL));
}

static fw_err_t resolve_user_timer(hal_avail_timers_e sel, avail_timer_groups_e_t*g, avail_timer_inGroups_e_t*t){
    fw_err_t err = sort_group_and_timer(sel, g, t);
    if(err != FW_OK) return err;
    if(is_reserved_timer(*g, *t)) return FW_ERR_NOT_SUPPORTED; //Timer general: solo se permite manejar desde HAL.
    return FW_OK;
}

fw_err_t drv_configure_timer(hal_avail_timers_e selected_timer, uint64_t time_us, hal_autoreload_e autoreload_enable, bool counts_up, timer_callback_t app_main_intr_func){
    
    avail_timer_groups_e_t group = 0;
    avail_timer_inGroups_e_t timer = 0; 
    fw_err_t err = resolve_user_timer(selected_timer, &group, &timer);
    if(err != FW_OK) return err;
    if((time_us == 0) || ((autoreload_enable != DISABLED) && (autoreload_enable != ENABLED)))
        return FW_ERR_INVALID_ARG;

    timer_config_t config_struct ={
        .timer_ticks = time_us,
        .autoreload = autoreload_enable,
        .divider = TICK_US_DIVIDER, //Escala de us por defecto
        .ascending_count = counts_up,
        .callback_func = app_main_intr_func,
        .free_handle = &timer_free_handles[selected_timer]
    };
    err = hal_timer_configure(group, timer, config_struct);
    saved_reset_times[selected_timer] = (err == FW_OK) ? time_us : 0;
    return err;
}

fw_err_t set_base_timer(){
    timer_config_t config_struct = {
        .timer_ticks        = UINT64_MAX,
        .autoreload         = 0,
        .divider            = TICK_US_DIVIDER,
        .ascending_count    = true,
        .callback_func      = NULL,
        .free_handle        = NULL
    };
    
    fw_err_t err = hal_timer_configure(HAL_MASTER_TIMER_GROUP, HAL_MASTER_TIMER_SEL, config_struct);
    if(err != FW_OK) return err;
    return hal_timer_start(HAL_MASTER_TIMER_GROUP, HAL_MASTER_TIMER_SEL);
}

uint64_t get_millis(){
    uint64_t return_time = 0;
    hal_master_timer_get_time_us(&return_time);
    return (return_time/1000);
}

fw_err_t drv_stop_timer(hal_avail_timers_e selected_timer){
    avail_timer_groups_e_t group = 0;
    avail_timer_inGroups_e_t timer = 0; 
    fw_err_t err = resolve_user_timer(selected_timer, &group, &timer);
    if(err != FW_OK) return err;

    return hal_timer_stop(group, timer);
}

fw_err_t drv_start_timer(hal_avail_timers_e selected_timer){
    avail_timer_groups_e_t group = 0;
    avail_timer_inGroups_e_t timer = 0; 
    fw_err_t err = resolve_user_timer(selected_timer, &group, &timer);
    if(err != FW_OK) return err;

    if(saved_reset_times[selected_timer] == 0) return FW_ERR_INVALID_STATE; //error por tiempo no configurado
    return hal_timer_start(group, timer);
}

fw_err_t drv_restart_timer(hal_avail_timers_e sel_timer){
    avail_timer_groups_e_t group = 0;
    avail_timer_inGroups_e_t timer = 0; 
    fw_err_t err = resolve_user_timer(sel_timer, &group, &timer);
    if(err != FW_OK) return err;

    if(saved_reset_times[sel_timer] == 0) return FW_ERR_INVALID_STATE; //error por tiempo no configurado
    return hal_timer_restart(group, timer, saved_reset_times[sel_timer]);
}

fw_err_t drv_reset_timer(hal_avail_timers_e sel_timer){
    avail_timer_groups_e_t group = 0;
    avail_timer_inGroups_e_t timer = 0; 
    fw_err_t err = resolve_user_timer(sel_timer, &group, &timer);
    if(err != FW_OK) return err;

    if(saved_reset_times[sel_timer] == 0) return FW_ERR_INVALID_STATE; //error por tiempo no configurado
    return hal_timer_reset(group, timer, saved_reset_times[sel_timer]);
}