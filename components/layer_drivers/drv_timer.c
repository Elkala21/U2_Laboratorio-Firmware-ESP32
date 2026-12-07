#include "drv_timer.h"
#define TICK_US_DIVIDER 80

static uint64_t saved_reset_times[4];           /** @brief Periodo configurado de cada timer. 0 = timer sin configurar. */
static intr_handle_t timer_free_handles[4];     /** @brief Handles de las ISRs reservadas. Un handle por timer de la aplicación */

/**
 * @brief       Traduce un timer de la aplicación a su grupo y timer del HAL.
 * @param[in]   selected_timer  Timer de la aplicación (TIMER1 a TIMER4).
 * @param[out]  group_ptr_out   Grupo correspondiente.
 * @param[out]  timer_ptr_out   Timer dentro del grupo.
 */
static fw_err_t sort_group_and_timer(hal_avail_timers_e selected_timer, avail_timer_groups_e_t*group_ptr_out, avail_timer_inGroups_e_t* timer_ptr_out){
    if((unsigned)selected_timer > TIMER4) return FW_ERR_INVALID_ARG;
    //Timer 1 y 2 de la app son de G0, Timer 3 y 4 son de G1
    *group_ptr_out = ((selected_timer == TIMER1 || selected_timer == TIMER2)? G0 : G1);
    //Timer 1 y 3 de la app serian el timer0 de sus respectivos grupos
    *timer_ptr_out = ((selected_timer == TIMER1 || selected_timer == TIMER3)? T0 : T1);
    return FW_OK;
}

/**
 * @brief       Indica si el timer del HAL es el reservado como timer general/maestro.
 * @param[in]   group   Grupo del timer.
 * @param[in]   timer   Timer dentro del grupo.
 * @return      true si es el timer general.
 */
static bool is_reserved_timer(avail_timer_groups_e_t g, avail_timer_inGroups_e_t t){
    return ((g == HAL_MASTER_TIMER_GROUP) && (t == HAL_MASTER_TIMER_SEL));
}

/**
 * @brief       Traducir y verificar que se pueda usar un timer de la aplicación desde el driver.
 * @param[in]   sel     Timer de la aplicación.
 * @param[out]  g       Grupo correspondiente.
 * @param[out]  t       Timer dentro del grupo.
 */
static fw_err_t resolve_user_timer(hal_avail_timers_e sel, avail_timer_groups_e_t*g, avail_timer_inGroups_e_t*t){
    fw_err_t err = sort_group_and_timer(sel, g, t);
    if(err != FW_OK) return err;
    if(is_reserved_timer(*g, *t)) return FW_ERR_NOT_SUPPORTED; //Timer general: solo se permite manejar desde HAL.
    return FW_OK;
}

/**
 * @brief       Configurar un timer de la aplicación.
 * @details     Usa el prescaler en escala de microsegundos (1 tick = 1 us). Deja el timer detenido;
 *              se inicia con drv_start_timer. Guarda el periodo para restart y reset.
 * @param[in]   selected_timer          Timer de la aplicación (TIMER2 a TIMER4; TIMER1 está reservado).
 * @param[in]   time_us                 Periodo en microsegundos. Debe ser mayor que 0.
 * @param[in]   autoreload_enable       ENABLED para periódico, DISABLED para un solo disparo.
 * @param[in]   counts_up               true para contar hacia arriba, false hacia abajo.
 * @param[in]   app_main_intr_func      Callback de la interrupción, o NULL para no usar interrupción. Debe ser IRAM_ATTR.
 */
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

/**
 * @brief       Iniciar (y de ser necesario configurar) el timer general para operaciones de espera y lectura de tiempo.
 * @details     El timer se inicia solo en el primer uso de get_millis o de los delays.
 */
fw_err_t set_base_timer(){
    return hal_master_timer_init();
}

/**
 * @brief       Milisegundos transcurridos desde el inicio de la base de tiempo general.
 * @details     En su primer llamda, si el timer general no se ha configurado se configura e inicia.
 * @return      Tiempo en milisegundos. 0 si el timer general no está disponible.
 */
uint64_t get_millis(){
    uint64_t return_time = 0;
    hal_master_timer_get_time_us(&return_time);
    return (return_time/1000);
}

/**
 * @brief       Detiene un timer de la aplicación.
 * @details     Retorna error si se intenta detener el timer general.
 * @param[in]   selected_timer  Timer de la aplicación.
 */
fw_err_t drv_stop_timer(hal_avail_timers_e selected_timer){
    avail_timer_groups_e_t group = 0;
    avail_timer_inGroups_e_t timer = 0; 
    fw_err_t err = resolve_user_timer(selected_timer, &group, &timer);
    if(err != FW_OK) return err;

    return hal_timer_stop(group, timer);
}

/**
 * @brief       Inicia el conteo de un timer ya configurado.
 * @param[in]   selected_timer  Timer de la aplicación.
 */
fw_err_t drv_start_timer(hal_avail_timers_e selected_timer){
    avail_timer_groups_e_t group = 0;
    avail_timer_inGroups_e_t timer = 0; 
    fw_err_t err = resolve_user_timer(selected_timer, &group, &timer);
    if(err != FW_OK) return err;

    if(saved_reset_times[selected_timer] == 0) return FW_ERR_INVALID_STATE; //error por tiempo no configurado
    return hal_timer_start(group, timer);
}

/**
 * @brief       Reinicia la cuenta de un timer con su periodo guardado y lo deja corriendo.
 * @param[in]   sel_timer   Timer de la aplicación.
 */
fw_err_t drv_restart_timer(hal_avail_timers_e sel_timer){
    avail_timer_groups_e_t group = 0;
    avail_timer_inGroups_e_t timer = 0; 
    fw_err_t err = resolve_user_timer(sel_timer, &group, &timer);
    if(err != FW_OK) return err;

    if(saved_reset_times[sel_timer] == 0) return FW_ERR_INVALID_STATE; //error por tiempo no configurado
    return hal_timer_restart(group, timer, saved_reset_times[sel_timer]);
}

/**
 * @brief       Reinicia la cuenta de un timer con su periodo guardado y lo deja detenido.
 * @param[in]   sel_timer   Timer de la aplicación.
 */
fw_err_t drv_reset_timer(hal_avail_timers_e sel_timer){
    avail_timer_groups_e_t group = 0;
    avail_timer_inGroups_e_t timer = 0; 
    fw_err_t err = resolve_user_timer(sel_timer, &group, &timer);
    if(err != FW_OK) return err;

    if(saved_reset_times[sel_timer] == 0) return FW_ERR_INVALID_STATE; //error por tiempo no configurado
    return hal_timer_reset(group, timer, saved_reset_times[sel_timer]);
}