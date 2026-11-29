idf_component_register(
    SRCS "leak_guard.cpp"
    INCLUDE_DIRS "."
    REQUIRES wc_raii meter_panda esp_timer
)
