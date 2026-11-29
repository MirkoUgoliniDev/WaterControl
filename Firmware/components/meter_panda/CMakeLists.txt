idf_component_register(
    SRCS "meter_panda.cpp"
    INCLUDE_DIRS "."
    REQUIRES wc_raii driver esp_timer freertos
)
