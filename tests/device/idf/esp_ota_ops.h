#pragma once
#include "esp_err.h"
#include "esp_partition.h"
using esp_ota_handle_t = unsigned;
const esp_partition_t* esp_ota_get_running_partition();
