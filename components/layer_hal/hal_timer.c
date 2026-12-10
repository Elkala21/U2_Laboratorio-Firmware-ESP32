/**
 * @author Prueba de git commit y git push.
 */

#include "hal_timer.h"
#include "freertos/FreeRTOS.h"
#include "esp_attr.h"

/** @brief Callbacks de usuario por timer [grupo][timer]. NULL = Sin callback.*/
static timer_callback_t timer_callback_gt [2][2] ={
    {NULL, NULL}, //G0 = {T0, T1}
    {NULL, NULL}  //G1 = {T0, T1}
};

/** @brief Fuente de interrupción por nivel de cada timer [grupo][timer] */
static const int timer_intr_source[2][2] = {
    {ETS_TG0_T0_LEVEL_INTR_SOURCE, ETS_TG0_T1_LEVEL_INTR_SOURCE},
    {ETS_TG1_T0_LEVEL_INTR_SOURCE, ETS_TG1_T1_LEVEL_INTR_SOURCE}
};
            
static volatile bool master_timer_initialized = false;                      /**< Indicador de estado de configuración inicial del timer maestro.*/            
static portMUX_TYPE master_timer_lock = portMUX_INITIALIZER_UNLOCKED;       /**< Bloqueo de otras operaciones hasta que el timer maestro se configure.*/
static bool master_timer_running = false;                                   /**< Indicador de estado del conteo/run del timer maestro. */
#define WDT_FEED_PERIOD_US 20000                                            /**< Periodo de alimentación del WDT en us. */
static uint64_t last_wdt_feed_us = 0;                                       /**< Último tiempo en el que se alimentó el WDT, en us. Se actualiza cada 20 ms durante los delays. */

#define HAL_IS_MASTER(g,t) (((g) == HAL_MASTER_TIMER_GROUP) && ((t) == HAL_MASTER_TIMER_SEL))

#define HAL_CHECK_TIMER_ARGS(g,t) do{                                   \
    if(((g) != G0 && (g) != G1) || ((t) != T0 && (t) != T1))            \
        return FW_ERR_INVALID_ARG;                                      \
} while(0)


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

/**
 * @brief   Rutina en común para gestionar interrupciones del timer.
 * @details La rutina en común se encarga de limpiar la bandera de interrupción
 *          del timer en cuestión y de llamar a su callback correspondiente.
 *          Nos evita tener que limpiar la bandera en una rutina para cada timer.
 * @param[in]   g   Grupo del timer que interrumpió.
 * @param[in]   t   Timer del grupo que interrumpió
 */
static void IRAM_ATTR hal_timer_isr_handler(avail_timer_groups_e_t g, avail_timer_inGroups_e_t t){
    REG32(TIMG_INT_CLR_REG(g)) = TIMG_INT_T_BIT(t); //Limpiar INT por nivel.

    //Rearmar la alarma si tiene autoreload.
    if(REG32(TIMG_CONFIG_REG(g,t)) & TIMG_AUTORELOAD)
        REG32(TIMG_CONFIG_REG(g,t)) |= TIMG_ALARM_EN;
    
    if(timer_callback_gt[g][t] != NULL)
        timer_callback_gt[g][t]();
}

void IRAM_ATTR hal_timer00_isr(void*arg){ hal_timer_isr_handler(G0,T0);}    //ISR de G0T0. Llama a hal_timer_isr_handler con G0T0.
void IRAM_ATTR hal_timer01_isr(void*arg){ hal_timer_isr_handler(G0,T1);}    //ISR de G0T1. Llama a hal_timer_isr_handler con G0T1.
void IRAM_ATTR hal_timer10_isr(void*arg){ hal_timer_isr_handler(G1,T0);}    //ISR de G1T0. Llama a hal_timer_isr_handler con G1T0.
void IRAM_ATTR hal_timer11_isr(void*arg){ hal_timer_isr_handler(G1,T1);}    //ISR de G1T1. Llama a hal_timer_isr_handler con G1T1.

//NOTA: No permitimos manipular el G0T0 con pura API del high-layer ya que representa una parte crucial de usar funciones de tiempo como get_millis() y delay()


/**
 * @brief       Habilitado de alarma del timer.
 * @details     Se habilita la alarma del timer del grupo seleccionado, que es requisito para poder generar las interrupciones por timer.
 * @param[in]   timer_group     Grupo de timers seleccionado.
 * @param[in]   timer_sel       Timer seleccionado dentro del grupo.
 */
fw_err_t hal_timer_alarm_enable(avail_timer_groups_e_t timer_group, avail_timer_inGroups_e_t timer_sel){
    HAL_CHECK_TIMER_ARGS(timer_group, timer_sel);
    REG32(TIMG_CONFIG_REG (timer_group, timer_sel)) |= TIMG_ALARM_EN;
    return FW_OK;
}

/**
 * @brief       Habilitador de timer y su respectiva alarma.
 * @details     Función que manda llamar la macrofunción para habilitar el conteo de un timer, además de activar la alarma correspondiente al mismo.
 * @param[in]   timer_group     Grupo de timers seleccionado.
 * @param[in]   timer_sel       Timer seleccionado dentro del grupo.
 */
fw_err_t hal_timer_start(avail_timer_groups_e_t timer_group, avail_timer_inGroups_e_t timer_sel){
    if(HAL_IS_MASTER(timer_group, timer_sel)) master_timer_running = true;
    HAL_CHECK_TIMER_ARGS(timer_group, timer_sel);
    hal_timer_alarm_enable(timer_group, timer_sel);
    REG32(TIMG_CONFIG_REG(timer_group, timer_sel)) |= TIMG_EN; //Habilitar el timer seleccionado del grupo.
    return FW_OK;
}

/**
 * @brief       Detiene el timer especificado.
 * @details     Función que manda llamar la macrofunción para detener el conteo de un timer, no se desactiva la alarma correspondiente al mismo.
 * @param[in]   timer_group     Grupo de timers seleccionado.
 * @param[in]   timer_sel       Timer seleccionado dentro del grupo.
 */
fw_err_t hal_timer_stop(avail_timer_groups_e_t timer_group, avail_timer_inGroups_e_t timer_sel){
    if(HAL_IS_MASTER(timer_group, timer_sel)) master_timer_running = false;
    HAL_CHECK_TIMER_ARGS(timer_group, timer_sel);
    REG32(TIMG_CONFIG_REG(timer_group, timer_sel)) &= ~TIMG_EN; //Detener timer seleccionado del grupo.
    return FW_OK;
}

/**
 * @brief       Se hace un CLEAR de la interrupción del timer.
 * @details     Función que manda llamar la macrofunción para limpiar la interrupción del timer específicado.
 * @param[in]   timer_group     Grupo de timers seleccionado.
 * @param[in]   timer_sel       Timer seleccionado dentro del grupo.
 */
fw_err_t hal_timer_clr_int(avail_timer_groups_e_t timer_group, avail_timer_inGroups_e_t timer_sel){
    HAL_CHECK_TIMER_ARGS(timer_group, timer_sel);
    REG32(TIMG_INT_CLR_REG(timer_group)) = TIMG_INT_T_BIT(timer_sel); //Limpiar interrupción del timer.
    return FW_OK;
}

/**
 * @brief       Cargar el contador en el timer, y el valor de alarma.
 * @details     Ascendente: Cargar 0 en LO-HI y alarma en time_toLoad. Descendente: cargar time_toLoad en LO-HI y alarma en 0.
 * @param[in]   g               Grupo de timers.
 * @param[in]   t               Timer dentro del grupo.
 * @param[in]   time_toLoad     Tiempo a cargar en ticks.
 * @param[in]   is_ascending    TRUE si timer cuenta incrementandose.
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
    HAL_CHECK_TIMER_ARGS(timer_group, timer_sel);
    if(time_toLoad == 0) return FW_ERR_INVALID_ARG; //tiempo nulo
    hal_timer_stop(timer_group, timer_sel); //Detener el timer del grupo antes de cargar valor.
    bool is_ascending = (REG32(TIMG_CONFIG_REG(timer_group, timer_sel)) & TIMG_INCREASE);
    hal_timer_load_timer(timer_group, timer_sel, time_toLoad, is_ascending);
    hal_timer_clr_int(timer_group, timer_sel); //Limpiar interrupción del timer.
    hal_timer_alarm_enable(timer_group, timer_sel);

    return hal_timer_start(timer_group, timer_sel);
}

/**
 * @brief       Reinicio de la cuenta de un timer, deteniendo el timer.
 * @details     La función detiene el timer, carga un valor como punto de partida, limpia la interrupción, habilita la alarma y mantiene el contador detenido.
 * @param[in]   timer_group     Grupo de timers seleccionado.
 * @param[in]   timer_sel       Timer seleccionado dentro del grupo.
 * @param[in]   time_toLoad     Tiempo a cargar para el reset del timer.
 */
fw_err_t hal_timer_reset(avail_timer_groups_e_t timer_group, avail_timer_inGroups_e_t timer_sel, uint64_t time_toLoad){
    HAL_CHECK_TIMER_ARGS(timer_group, timer_sel);
    if(time_toLoad == 0) return FW_ERR_INVALID_ARG; //Periodo nulo
    hal_timer_stop(timer_group, timer_sel); //Detener el timer del grupo antes de cargar valor.
    bool is_ascending = (REG32(TIMG_CONFIG_REG(timer_group, timer_sel)) & TIMG_INCREASE);
    hal_timer_load_timer(timer_group, timer_sel, time_toLoad, is_ascending);
    hal_timer_clr_int(timer_group, timer_sel); //Limpiar interrupción del timer.
    
    return hal_timer_alarm_enable(timer_group, timer_sel);
}

/**
 * @brief       Configurar un timer con su periodo, prescaler, sentido de la cuenta, estado de autorecargado e interrupción.
 * @details     Valida los parámetros antes modificar registros. Deja el timer detenido y con la alarma
 *              deshabilitada, el usuario debe iniciar el timer con hal_timer_start. Si el timer ya tenía una ISR
 *              reservada, la libera. Si hay callback, reserva la ISR y habilita la interrupción.
 *              El timer general (G0/T0) solo se puede configurar sin callback.
 * @param[in]   timer_group     Grupo de timers seleccionado.
 * @param[in]   timer_sel       Timer seleccionado dentro del grupo.
 * @param[in]   config_struct   Parámetros de configuración (ver timer_config_t).
 */
fw_err_t hal_timer_configure(avail_timer_groups_e_t timer_group, avail_timer_inGroups_e_t timer_sel, timer_config_t config_struct){
    //Revisión de errores
    HAL_CHECK_TIMER_ARGS(timer_group, timer_sel);
    if(config_struct.divider < 2)       
        return FW_ERR_INVALID_ARG;
    if(config_struct.timer_ticks == 0)  
        return FW_ERR_INVALID_ARG;
    if(config_struct.autoreload > 1)    
        return FW_ERR_INVALID_ARG;

    bool is_master = HAL_IS_MASTER(timer_group, timer_sel);
    bool use_isr   = (config_struct.callback_func != NULL);
    if(is_master && use_isr)                         
        return FW_ERR_NOT_SUPPORTED; //El timer general no admite ISR.
    if(use_isr && config_struct.free_handle == NULL) 
        return FW_ERR_INVALID_ARG;   //Sin handle no se podría liberar después.

    //Bloque principal
    REG32(TIMG_CONFIG_REG (timer_group, timer_sel))&= ~TIMG_EN; //Detener el timer del grupo antes de cargar valor.

    if(is_master) master_timer_running = false; //Queda detenido hasta que se llame hal_timer_start.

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

    timer_callback_gt[timer_group][timer_sel] = config_struct.callback_func;

    if(use_isr){
        fw_err_t err = esp_intr_alloc(timer_intr_source[timer_group][timer_sel], ESP_INTR_FLAG_IRAM,
                                      selected_timer_isr[timer_group][timer_sel], NULL, config_struct.free_handle);
        if(err != FW_OK){
            timer_callback_gt[timer_group][timer_sel] = NULL;
            *config_struct.free_handle = NULL;
            REG32(TIMG_INT_ENA_REG(timer_group)) &= ~TIMG_INT_T_BIT(timer_sel);
            return err;
        }
        REG32(TIMG_INT_ENA_REG(timer_group)) |= TIMG_INT_T_BIT(timer_sel);   //Habilitar interrupción del timer.
    } else {
        REG32(TIMG_INT_ENA_REG(timer_group)) &= ~TIMG_INT_T_BIT(timer_sel);  //G0T0 es sin callback ni interrupt.
    }
    return FW_OK;
}


/**
 * @brief       Lee el valor actual del contador del timer.
 * @details     Primero se actualizan los registros de lectura (UPDATE_REG) y luego lee HI y LO.
 *              El valor está en ticks: equivale a microsegundos si el divisor es 80.
 * @param[in]   timer_group         Grupo de timers seleccionado.
 * @param[in]   timer_sel           Timer seleccionado dentro del grupo.
 * @param[out]  time_read_ptr_out   Donde se escribe el valor leído, debe ser de 64 bits.
 */
fw_err_t hal_timer_get_time_us(avail_timer_groups_e_t timer_group, avail_timer_inGroups_e_t timer_sel, uint64_t*time_read_ptr_out){
    HAL_CHECK_TIMER_ARGS(timer_group, timer_sel);
    if(time_read_ptr_out == NULL) return FW_ERR_INVALID_ARG;

    REG32(TIMG_UPDATE_REG(timer_group, timer_sel)) = 1;
    uint32_t MSB = (REG32(TIMG_HI_REG(timer_group, timer_sel))); //Obtener los 32 bits mas altos del timer
    uint32_t LSB = (REG32(TIMG_LO_REG(timer_group, timer_sel))); //Obtener los 32 bits más bajos del timer
    
    *time_read_ptr_out =  (((uint64_t)MSB<<32)|((uint64_t)LSB)); //Retornar los 64 bits al puntero.
    return FW_OK;
}

/**
 * @brief   Configura e inicia timer maestro (1 us por tick, ascendente, sin ISR).
 * @details Solo la primera llamada configura el timer. La invocan automáticamente get_millis() y los delays.
 */
fw_err_t hal_master_timer_init(void){
    fw_err_t err = FW_OK;
    portENTER_CRITICAL(&master_timer_lock);
    if(!master_timer_initialized){
        timer_config_t cfg = {
            .timer_ticks = UINT64_MAX,
            .autoreload = 0,
            .divider = HAL_MASTER_TIMER_DIVIDER,
            .ascending_count = true,
            .callback_func = NULL,
            .free_handle = NULL
        };
        err = hal_timer_configure(HAL_MASTER_TIMER_GROUP, HAL_MASTER_TIMER_SEL, cfg);
        if(err == FW_OK) err = hal_timer_start(HAL_MASTER_TIMER_GROUP, HAL_MASTER_TIMER_SEL);
        if(err == FW_OK) master_timer_initialized = true;
    }

    portEXIT_CRITICAL(&master_timer_lock);
    return err;
}

/**
 * @brief       Lee el tiempo del timer general, en us.
 * @details     Inicia el timer general en el primer uso si hace falta.
 * @param[out]  time_read_ptr_out   Valor leído.
 */
fw_err_t hal_master_timer_get_time_us(uint64_t*time_read_ptr_out){
    if(!master_timer_initialized){
        fw_err_t err = hal_master_timer_init();
        if(err != FW_OK) return err;
    }

    if(!master_timer_running) return FW_ERR_INVALID_STATE;
    return hal_timer_get_time_us(HAL_MASTER_TIMER_GROUP, HAL_MASTER_TIMER_SEL, time_read_ptr_out);
}

/**
 * @brief       Espera de duración en microsegundos, usando el timer general.
 * @details     Bloquea el contexto que la llama (no cede la CPU). Alimenta el WDT del grupo 0 cada 20 ms
 *              para evitar reinicios. Retorna error si el timer general se llegara a detener.
 * @param[in]   delay_us_ticks  Duración de la espera en microsegundos.
 */
fw_err_t hal_delay_us_ticks(uint64_t delay_us_ticks){
    //Revisar en que parte del timer iniciamos la cuenta para el delay
    uint64_t count_start_point = 0;

    fw_err_t err = hal_master_timer_get_time_us(&count_start_point);
    if(err != FW_OK) return err; //retornaría que el master timer no está iniciado

    //Variable a cambiar para ir revisando el tiempo transcurrido durante el delay
    uint64_t current_time = count_start_point;

    while(delay_us_ticks > (current_time - count_start_point)){
        err = hal_master_timer_get_time_us(&current_time);
        if(err != FW_OK) return err;
        if(current_time - last_wdt_feed_us >= WDT_FEED_PERIOD_US){
            last_wdt_feed_us = current_time;
            hal_wdt_feed(G0);
        }
    }
    return FW_OK;
}

/**
 * @brief       Espera de duración en milisegundos, usando el timer general.
 * @details     Bloquea el contexto que la llama (no cede la CPU). Alimenta el WDT del grupo 0 cada 20 ms
 *              para evitar reinicios. Retorna error si el timer general se llegara a detener.
 * @param[in]   delay_ms  Duración de la espera en milisegundos.
 */
fw_err_t hal_delay_ms_ticks(uint64_t delay_ms){
    uint64_t current_ms = 0;
    fw_err_t err = FW_OK;
    while((current_ms < delay_ms) && (err == FW_OK)){
        err = hal_delay_us_ticks(1000);
        current_ms++;
    }
    return err;
}

/**
 * @brief       Espera de duración en segundos, usando el timer general.
 * @details     Bloquea el contexto que la llama (no cede la CPU). Alimenta el WDT del grupo 0 cada 20 ms
 *              para evitar reinicios. Retorna error si el timer general se llegara a detener.
 * @param[in]   delay_s  Duración de la espera en segundos.
 */
fw_err_t hal_delay_s_ticks(uint64_t delay_s){
    uint64_t current_secs = 0;
    fw_err_t err = FW_OK;
    while((current_secs < delay_s) && (err == FW_OK)){
        err = hal_delay_ms_ticks(1000);
        current_secs++;
    }
    return err;
}