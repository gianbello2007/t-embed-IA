#pragma once
using esp_err_t = int;
inline const char* esp_err_to_name(esp_err_t) { return "ESP_ERR_WIFI_STATE"; }
