#pragma once
struct esp_app_desc_t {
    char version[32];
    char date[16];
    char time[16];
    char idf_ver[32];
};
const esp_app_desc_t* esp_app_get_description();
