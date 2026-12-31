idf_component_register(SRCS "../../common/app.c" "../../common/config.c"
 INCLUDE_DIRS "../../common" REQUIRES cluster_protocol app_update esp_wifi esp_timer nvs_flash mbedtls esp_driver_gpio)
target_compile_definitions(${COMPONENT_LIB} PRIVATE APP_MASTER=0)
