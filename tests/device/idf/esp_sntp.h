#pragma once
enum esp_sntp_operatingmode_t { ESP_SNTP_OPMODE_POLL, ESP_SNTP_OPMODE_LISTENONLY };
void esp_sntp_setoperatingmode(esp_sntp_operatingmode_t mode);
void esp_sntp_servermode_dhcp(bool enable);
void esp_sntp_setservername(unsigned char index, const char* server);
void esp_sntp_init();
void esp_sntp_stop();
