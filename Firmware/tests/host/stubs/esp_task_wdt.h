#pragma once
#include "fake.hpp"
inline int fake_wdt_resets=0, fake_wdt_adds=0, fake_wdt_deletes=0;
inline int esp_task_wdt_add(void*){++fake_wdt_adds;return ESP_OK;}
inline int esp_task_wdt_reset(){++fake_wdt_resets;return ESP_OK;}
inline int esp_task_wdt_delete(void*){++fake_wdt_deletes;return ESP_OK;}
