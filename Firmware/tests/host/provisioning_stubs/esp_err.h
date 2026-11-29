#pragma once
#include "../config_stubs/platform.hpp"
#include <cassert>
constexpr int ESP_ERR_NO_MEM=10, ESP_ERR_INVALID_ARG=11, ESP_ERR_TIMEOUT=12;
#define ESP_ERROR_CHECK(x) assert((x)==ESP_OK)
