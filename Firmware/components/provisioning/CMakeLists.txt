idf_component_register(
    SRCS "provisioning.cpp"
    INCLUDE_DIRS "."
    REQUIRES config_store ota_update esp_http_server esp_system mbedtls esp_timer
    PRIV_REQUIRES esp_hw_support
)
