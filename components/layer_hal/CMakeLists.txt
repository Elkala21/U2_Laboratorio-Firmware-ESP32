idf_component_register( SRCS "hal_gpio.c" "hal_timer.c"
                        INCLUDE_DIRS "include" "regs"
                        REQUIRES common esp_hw_support soc)