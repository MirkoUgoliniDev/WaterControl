idf_component_register(
    SRCS "main.cpp"
    INCLUDE_DIRS "."
    REQUIRES config_store ha_mqtt leak_guard meter_panda ota_update provisioning
             status_led valve_3point wifi_manager esp_timer
)
