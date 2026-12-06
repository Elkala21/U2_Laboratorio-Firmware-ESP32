#include "hal_timer.h"
#include "esp_attr.h"
/*
TO-DO LIST:
URG|IMP
- Bloquear un timer para conteo general.
- Reconfigurar el como se reservan las ISRs de los timers para evitar uso del timer general. 
(Solo permitir al usuario configurar este timer directamente con HAL)

URG|NIMP
- N/A

NURG|IMP
- Añadir validación de selección de opciones del usuario.
- Añadir retorno de errores y revisión parámetros.
- Formato doxygen.

NURG|NIMP
- N/A
*/

//DOYXGEN CHEAT SHEET
/*
@brief
@details
@param[in]
@param[out]
@return 

@author 
@date
*/

static timer_callback_t timer_callback_gt [2][2] ={
    {NULL, NULL}, //G0 = {T0, T1}
    {NULL, NULL}  //G1 = {T0, T1}
};

static const int timer_intr_source[2][2] = {
    {ETS_TG0_T0_LEVEL_INTR_SOURCE, ETS_TG0_T1_LEVEL_INTR_SOURCE},
    {ETS_TG1_T0_LEVEL_INTR_SOURCE, ETS_TG1_T1_LEVEL_INTR_SOURCE}
};

#define HAL_IS_MASTER(g,t) (((g) == HAL_MASTER_TIMER_GROUP) && ((t) == HAL_MASTER_TIMER_SEL))

#define HAL_CHECK_TIMER_ARGS(g,t) \do{
    if((
        ((g) != G0 && (g) != G1) || ((t) != t0 && (t) != T1) return FW_ERR_INVALID_ARG
    ))
} while(0)

static bool master_timer_running = false;

/**
 * @brief   Alimenta al WDT para evitar el reinicio de la tarjeta.
 * @details Actualiza el registro de alimentación del WDT para evitar que la tarjeta se reinicie. 
 *          El WDT del G1 queda a decisión del usuario, alimentar el WDT del G0 es indispensable si
 *          el WDT no se deshabilita.
 * @param[in]   timer_group     Grupo al cual se alimentará el WDT.
 */
static void hal_wdt_feed(avail_timer_groups_e_t timer_group){
    //Permitir escritura de WDT.
    REG32(TIMG_WDTWPROTECT_REG(timer_group)) = DISABLE_WDT_WRITE_PROTECTION;

    //Recargar WDT
    REG32(TIMG_WDTFEED_REG(timer_group)) = FEED_UNPROTECTED_WDT;

    //Bloquear escritura de WDT.
    REG32(TIMG_WDTWPROTECT_REG(timer_group)) = ENABLE_WDT_WRITE_PROTECTION;
}

static void IRAM_ATTR hal_timer_isr_handler(avail_timer_groups_e_t g, avail_timer_inGroups_e_t t){
    REG32(TIMG_INT_CLR_REG(g)) = TIMG_INT_T_BIT(t); //Limpiar INT por nivel.

    //Rearmar la alarma si tiene autoreload.
    if(REG32(TIMG_CONFIG_REG(g,t)) & TIMG_AUTORELOAD)
        REG32(TIMG_CONFIG_REG(g,t)) |= TIMG_ALARM_EN;
    
    if(timer_callback_gt[g][t] != NULL)
        timer_callback_gt[g][t]();
}

void IRAM_ATTR hal_timer00_isr(void*arg){ hal_timer_isr_handler(G0,T0);}
void IRAM_ATTR hal_timer01_isr(void*arg){ hal_timer_isr_handler(G0,T1);}
void IRAM_ATTR hal_timer10_isr(void*arg){ hal_timer_isr_handler(G1,T0);}
void IRAM_ATTR hal_timer11_isr(void*arg){ hal_timer_isr_handler(G1,T1);}

/**
 * @brief       Habilitado de alarma del timer.
 * @details     Se habilita la alarma del timer del grupo seleccionado, que es requisito para poder generar las interrupciones por timer.
 * @param[in]   timer_group     Grupo de timers seleccionado.
 * @param[in]   timer_sel       Timer seleccionado dentro del grupo.
 */
fw_err_t hal_timer_alarm_enable(avail_timer_groups_e_t timer_group, avail_timer_inGroups_e_t timer_sel){
    REG32(TIMG_CONFIG_REG (timer_group, timer_sel)) |= TIMG_ALARM_EN;
}

/**
 * @brief       Habilitador de timer y su respectiva alarma.
 * @details     Función que manda llamar la macrofunción para habilitar el conteo de un timer, además de activar la alarma correspondiente al mismo.
 * @param[in]   timer_group     Grupo de timers seleccionado.
 * @param[in]   timer_sel       Timer seleccionado dentro del grupo.
 */
fw_err_t hal_timer_start(avail_timer_groups_e_t timer_group, avail_timer_inGroups_e_t timer_sel){
    hal_timer_alarm_enable(timer_group, timer_sel);
    REG32(TIMG_CONFIG_REG(timer_group, timer_sel)) |= TIMG_EN; //Habilitar el timer seleccionado del grupo.
}

/**
 * @brief       Detiene el timer especificado.
 * @details     Función que manda llamar la macrofunción para detener el conteo de un timer, no se desactiva la alarma correspondiente al mismo.
 * @param[in]   timer_group     Grupo de timers seleccionado.
 * @param[in]   timer_sel       Timer seleccionado dentro del grupo.
 */
fw_err_t hal_timer_stop(avail_timer_groups_e_t timer_group, avail_timer_inGroups_e_t timer_sel){
    REG32(TIMG_CONFIG_REG(timer_group, timer_sel)) &= ~TIMG_EN; //Detener timer seleccionado del grupo.
}

/**
 * @brief       Se hace un CLEAR de la interrupción del timer.
 * @details     Función que manda llamar la macrofunción para limpiar la interrupción del timer específicado.
 * @param[in]   timer_group     Grupo de timers seleccionado.
 * @param[in]   timer_sel       Timer seleccionado dentro del grupo.
 */
fw_err_t hal_timer_clr_int(avail_timer_groups_e_t timer_group, avail_timer_inGroups_e_t timer_sel){
    REG32(TIMG_INT_CLR_REG(timer_group)) = TIMG_INT_T_BIT(timer_sel); //Limpiar interrupción del timer.
}

/**
 * @brief Cargar el contador en el timer, así como valor de alarma.
 * @details Ascendente: Cargar 0 en LO-HI y alarma en time_toLoad. Descendente: cargar time_toLoad en LO-HI y alarma en 0.
 */
 static void hal_timer_load_timer(avail_timer_groups_e_t g, avail_timer_inGroups_e_t t, uint64_t time_toLoad, bool is_ascending){
    uint64_t load_value  = is_ascending ? 0 : time_toLoad;
    uint64_t alarm_value = is_ascending ? time_toLoad : 0;

    REG32(TIMG_LOADLO_REG (g, t)) = (uint32_t)(load_value & 0xFFFFFFFF); //Máscara para extraer los 32 LSB de uint64_t.
    REG32(TIMG_LOADHI_REG (g, t)) = (uint32_t)(load_value >> 32); //Corrimiento para extraer los 32 MSB de uint64_t.
    REG32(TIMG_LOAD_REG   (g, t)) = 1; //Cargar HI-LO REG.

    REG32(TIMG_ALARMLO_REG(g, t)) = (uint32_t)(alarm_value & 0xFFFFFFFF);
    REG32(TIMG_ALARMHI_REG(g, t)) = (uint32_t)(alarm_value >> 32);
 }

/**
 * @brief       Reinicio de la cuenta de un timer, sin detener el timer.
 * @details     La función manda detener el timer, carga un valor de cuenta como el punto de partida del restart, limpia las interrupciones, habilita la alarma e inicia la cuenta del timer.
 * @param[in]   timer_group     Grupo de timers seleccionado.
 * @param[in]   timer_sel       Timer seleccionado dentro del grupo.
 * @param[in]   time_toLoad     Tiempo a cargar para el restart del timer.
 */
fw_err_t hal_timer_restart(avail_timer_groups_e_t timer_group, avail_timer_inGroups_e_t timer_sel, uint64_t time_toLoad){
    hal_timer_stop(timer_group, timer_sel); //Detener el timer del grupo antes de cargar valor.
    bool is_ascending = (REG32(TIMG_CONFIG_REG(timer_group, timer_sel)) & TIMG_INCREASE);
    hal_timer_load_timer(timer_group, timer_sel, time_toLoad, is_ascending);
    hal_timer_clr_int(timer_group, timer_sel); //Limpiar interrupción del timer.
    hal_timer_alarm_enable(timer_group, timer_sel);
    hal_timer_start(timer_group, timer_sel);
}

/**
 * @brief       Reinicio de la cuenta de un timer, deteniendo el timer.
 * @details     La función detiene el timer, carga un valor como punto de partida, limpia la interrupción, habilita la alarma y mantiene el contador detenido.
 * @param[in]   timer_group     Grupo de timers seleccionado.
 * @param[in]   timer_sel       Timer seleccionado dentro del grupo.
 * @param[in]   time_toLoad     Tiempo a cargar para el reset del timer.
 */
fw_err_t hal_timer_reset(avail_timer_groups_e_t timer_group, avail_timer_inGroups_e_t timer_sel, uint64_t time_toLoad){
    hal_timer_stop(timer_group, timer_sel); //Detener el timer del grupo antes de cargar valor.
    bool is_ascending = (REG32(TIMG_CONFIG_REG(timer_group, timer_sel)) & TIMG_INCREASE);
    hal_timer_load_timer(timer_group, timer_sel, time_toLoad, is_ascending);
    hal_timer_clr_int(timer_group, timer_sel); //Limpiar interrupción del timer.
    hal_timer_alarm_enable(timer_group, timer_sel);
}

fw_err_t hal_timer_configure(avail_timer_groups_e_t timer_group, avail_timer_inGroups_e_t timer_sel, timer_config_t config_struct){
    REG32(TIMG_CONFIG_REG (timer_group, timer_sel))&= ~TIMG_EN; //Detener el timer del grupo antes de cargar valor.

    hal_timer_load_timer(timer_group, timer_sel, config_struct.timer_ticks, config_struct.ascending_count);
    hal_timer_clr_int(timer_group, timer_sel); //Limpiar interrupción del timer.

    //Rutina para cargar la configuración del registro config.
    uint32_t cfg = REG32(TIMG_CONFIG_REG(timer_group, timer_sel));
    cfg &= ~(TIMG_EN | TIMG_INCREASE | TIMG_AUTORELOAD | TIMG_ALARM_EN | TIMG_EDGE_INT_EN | TIMG_DIVIDER_FIELD_MASK); //Limpiar config previo.
    cfg |= TIMG_LEVEL_INT_EN | TIMG_DIVIDER_VAL(config_struct.divider); //Cargar config nuevo.
    if(config_struct.ascending_count)   cfg |= TIMG_INCREASE;
    if(config_struct.autoreload)        cfg |= TIMG_AUTORELOAD;
    REG32(TIMG_CONFIG_REG(timer_group, timer_sel)) = cfg;

    //Arreglo de los timers disponibles para ISRs
    intr_handler_t selected_timer_isr[2][2] ={
        {hal_timer00_isr, hal_timer01_isr},
        {hal_timer10_isr, hal_timer11_isr}
    };

    //Liberar ISR previamente reservadas.
    if(config_struct.free_handle != NULL && *config_struct.free_handle != NULL){
        esp_intr_free(*config_struct.free_handle);
        *config_struct.free_handle = NULL;
    }

    //No admitir ISRs ni callbacks en el master timer.
    bool is_master = (timer_group == HAL_MASTER_TIMER_GROUP && timer_sel == HAL_MASTER_TIMER_SEL);
    bool use_isr   = ((config_struct.callback_func != NULL) && !is_master);

    timer_callback_gt[timer_group][timer_sel] = use_isr ? config_struct.callback_func : NULL;

    if(use_isr){
        esp_intr_alloc(timer_intr_source[timer_group][timer_sel], ESP_INTR_FLAG_IRAM, selected_timer_isr[timer_group][timer_sel], NULL, config_struct.free_handle);
        REG32(TIMG_INT_ENA_REG(timer_group)) |= TIMG_INT_T_BIT(timer_sel);   //Habilitar interrupción del timer.
    } else {
        REG32(TIMG_INT_ENA_REG(timer_group)) &= ~TIMG_INT_T_BIT(timer_sel);  //G0T0 Sin callback: sin interrupción.
    }

    esp_intr_alloc(config_struct.intr_source, ESP_INTR_FLAG_IRAM, selected_timer_isr[timer_group][timer_sel], NULL, config_struct.free_handle);
    timer_callback_gt[timer_group][timer_sel] = config_struct.callback_func;
}



fw_err_t hal_timer_get_time_us(avail_timer_groups_e_t timer_group, avail_timer_inGroups_e_t timer_sel, uint64_t*time_read_ptr_out){
    REG32(TIMG_UPDATE_REG(timer_group, timer_sel)) = 1;
    uint32_t MSB = (REG32(TIMG_HI_REG(timer_group, timer_sel))); //Obtener los 32 bits mas altos del timer
    uint32_t LSB = (REG32(TIMG_LO_REG(timer_group, timer_sel))); //Obtener los 32 bits más bajos del timer
    
    *time_read_ptr_out =  (((uint64_t)MSB<<32)|((uint64_t)LSB)); //Retornar los 64 bits al puntero.
}

fw_err_t hal_master_timer_get_time_us(uint64_t*time_read_ptr_out){
    hal_timer_get_time_us(HAL_MASTER_TIMER_GROUP, HAL_MASTER_TIMER_SEL, time_read_ptr_out);
}

fw_err_t hal_delay_us_ticks(uint64_t delay_us_ticks){
    //Revisar en que parte del timer iniciamos la cuenta para el delay
    uint64_t count_start_point = 0;
    hal_timer_get_time_us(HAL_MASTER_TIMER_GROUP,HAL_MASTER_TIMER_SEL, &count_start_point); //Obtener el tiempo del timer general al que se inicio el delay.

    //Variable a cambiar para ir revisando el tiempo transcurrido durante el delay
    uint64_t current_time = count_start_point;

    //Variable que revisa el último tiempo en el que el WDT se alimentó
    uint64_t last_wdt_feed = count_start_point;

    while(delay_us_ticks > (current_time - count_start_point)){
        hal_timer_get_time_us(HAL_MASTER_TIMER_GROUP,HAL_MASTER_TIMER_SEL, &current_time);
        if(current_time-last_wdt_feed >= 20000){
            last_wdt_feed = current_time;
            hal_wdt_feed(G0);
        }
    }
}

fw_err_t hal_delay_ms_ticks(uint64_t delay_ms){
    uint64_t current_ms = 0;
    while(current_ms < delay_ms){
        hal_delay_us_ticks(1000);
        current_ms++;
    }
}

fw_err_t hal_delay_s_ticks(uint64_t delay_s_ticks){
    uint64_t current_secs = 0;
    while(current_secs < delay_s_ticks){
        hal_delay_ms_ticks(1000);
        current_secs++;
    }
}