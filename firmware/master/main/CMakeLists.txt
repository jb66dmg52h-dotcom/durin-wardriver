idf_component_register(SRCS "../../common/app.c" "../../common/config.c" "../../common/display.c" "../../common/keyboard.c" "../../common/gnss.c" "../../common/gnss_parse.c" "../../common/storage.c" "../../common/observation.c"
 INCLUDE_DIRS "../../common" REQUIRES cluster_protocol esp_wifi esp_event esp_netif esp_timer nvs_flash mbedtls esp_driver_gpio esp_driver_spi esp_driver_i2c esp_driver_uart esp_lcd fatfs sdmmc)
target_compile_definitions(${COMPONENT_LIB} PRIVATE APP_MASTER=1)
