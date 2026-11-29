idf_component_register(
    SRCS "status_led.cpp"
    INCLUDE_DIRS "."
    REQUIRES wc_raii driver freertos
    # espressif__led_strip e' privato: status_led.hpp non espone alcun tipo del
    # componente, solo un puntatore opaco dichiarato in avanti.
    PRIV_REQUIRES espressif__led_strip
)
