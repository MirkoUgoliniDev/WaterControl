idf_component_register(
    SRCS "ota_update.cpp"
    INCLUDE_DIRS "."
    REQUIRES wc_raii app_update esp_https_ota esp_http_client esp_system
    PRIV_REQUIRES mbedtls
)
