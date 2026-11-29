idf_component_register(
    SRCS "config_store.cpp"
    INCLUDE_DIRS "."
    REQUIRES nvs_flash
    PRIV_REQUIRES esp_hw_support
)
