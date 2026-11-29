idf_component_register(
    SRCS "wc_raii.cpp"
    INCLUDE_DIRS "."
    REQUIRES driver esp_driver_uart esp_driver_gpio freertos
)
