#pragma once
#include "../esp_err.h"
esp_err_t ledc_set_duty(int speed_mode, int channel, std::uint32_t duty);
esp_err_t ledc_update_duty(int speed_mode, int channel);
