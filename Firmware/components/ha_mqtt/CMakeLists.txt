idf_component_register(
    SRCS "ha_mqtt.cpp"
    INCLUDE_DIRS "."
    # espressif__mqtt e' in REQUIRES e non in PRIV_REQUIRES perche' ha_mqtt.hpp
    # e' un header pubblico e include mqtt_client.h: chi include ha_mqtt.hpp
    # deve poter risolvere anche quello.
    REQUIRES wc_raii esp_event espressif__mqtt
    PRIV_REQUIRES tcp_transport
)
