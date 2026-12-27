#pragma once

#if __has_include("weather_secrets.h")
#include "weather_secrets.h"
#else
#include "weather_secrets.example.h"
#endif

// WiFi credentials live in the ignored local header; only public settings belong here.
namespace weather_config {
constexpr const char *WIFI_SSID = weather_secrets::WIFI_SSID;
constexpr const char *WIFI_PASSWORD = weather_secrets::WIFI_PASSWORD;
constexpr const char *WIFI_SSID_FALLBACK = weather_secrets::WIFI_SSID_FALLBACK;
constexpr const char *WIFI_PASSWORD_FALLBACK = weather_secrets::WIFI_PASSWORD_FALLBACK;
constexpr float LATITUDE = 38.9944f;
constexpr float LONGITUDE = -1.8588f;
constexpr bool LOCATION_CONFIGURED = true;
}  // namespace weather_config
