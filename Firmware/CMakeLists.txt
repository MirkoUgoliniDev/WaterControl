cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Compila main e le sue dipendenze, evitando i componenti IDF inutilizzati.
idf_build_set_property(MINIMAL_BUILD ON)
# Versione applicativa: finisce in esp_app_desc_t ed e' quella che Home Assistant
# confronta con il manifest OTA. Va cambiata QUI a ogni rilascio. Non usare
# CONFIG_APP_PROJECT_VER in sdkconfig.defaults: con un sdkconfig gia' presente
# (git-ignored) i defaults non vengono riletti e il .bin usciva con la vecchia
# versione, facendo riproporre l'aggiornamento all'infinito.
set(PROJECT_VER "1.0.0")
project(WaterControl)
