#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <cmath>
#include <cstdio>

#include "weather_config.h"
#include "weather_api_root_ca.h"

namespace weather_service {

constexpr uint8_t HOURLY_COUNT = 6;
constexpr uint32_t REFRESH_INTERVAL_MS = 15UL * 60UL * 1000UL;

struct WifiNetwork {
    const char *ssid;
    const char *password;
};

constexpr WifiNetwork WIFI_NETWORKS[] = {
    {weather_config::WIFI_SSID, weather_config::WIFI_PASSWORD},
    {weather_config::WIFI_SSID_FALLBACK, weather_config::WIFI_PASSWORD_FALLBACK},
};
constexpr uint8_t WIFI_NETWORK_COUNT = sizeof(WIFI_NETWORKS) / sizeof(WIFI_NETWORKS[0]);

inline bool wifi_is_configured() {
    for (const WifiNetwork &network : WIFI_NETWORKS) {
        if (network.ssid[0] != '\0') return true;
    }
    return false;
}

struct Snapshot {
    bool configured = false;
    bool loading = false;
    bool has_data = false;
    int16_t temperature_tenths = 0;
    int8_t humidity = 0;
    uint16_t weather_code = 0;
    int8_t hourly_temperature[HOURLY_COUNT] = {};
    uint8_t hourly_count = 0;
    uint32_t revision = 0;
    // millis() de la última consulta correcta; 0 si aún no ha habido ninguna.
    // Permite a la UI avisar de que los datos mostrados son antiguos cuando
    // una consulta posterior falla (has_data sigue a true con datos viejos).
    uint32_t updated_at_ms = 0;
    bool last_fetch_failed = false;
    char message[28] = "Configura METEO";
};

static Snapshot snapshot;
static portMUX_TYPE snapshot_mux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t last_attempt_ms = 0;
static bool has_attempted = false;

inline void stop_wifi() {
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
}

inline void log_configuration() {
    Serial.printf("[METEO] Config: SSID=%s, ubicación=%s, lat=%.5f, lon=%.5f\n",
                  wifi_is_configured() ? "definido" : "VACIO",
                  weather_config::LOCATION_CONFIGURED ? "configurada" : "NO CONFIGURADA",
                  weather_config::LATITUDE, weather_config::LONGITUDE);
}

inline Snapshot get_snapshot() {
    Snapshot copy;
    portENTER_CRITICAL(&snapshot_mux);
    copy = snapshot;
    portEXIT_CRITICAL(&snapshot_mux);
    return copy;
}

inline void publish_result(const Snapshot &result) {
    portENTER_CRITICAL(&snapshot_mux);
    const uint32_t next_revision = snapshot.revision + 1;
    snapshot = result;
    snapshot.revision = next_revision;
    snapshot.loading = false;
    portEXIT_CRITICAL(&snapshot_mux);
}

inline void finish_fetch_task(const Snapshot &result, bool success = false) {
    stop_wifi();
    Snapshot published = result;
    published.last_fetch_failed = !success;
    if (success) {
        published.updated_at_ms = millis();
    }
    publish_result(published);
    Serial.printf("[METEO] Consulta finalizada: %s\n", result.message);
    vTaskDelete(nullptr);
}

inline const char *condition_text(uint16_t code) {
    switch (code) {
        case 0: return "Despejado";
        case 1: return "Mayormente despejado";
        case 2: return "Parcialmente nublado";
        case 3: return "Nublado";
        case 45:
        case 48: return "Niebla";
        case 51:
        case 53:
        case 55: return "Llovizna";
        case 56:
        case 57: return "Llovizna helada";
        case 61:
        case 63:
        case 65: return "Lluvia";
        case 66:
        case 67: return "Lluvia helada";
        case 71:
        case 73:
        case 75:
        case 77: return "Nieve";
        case 80:
        case 81:
        case 82: return "Chubascos";
        case 85:
        case 86: return "Chubascos de nieve";
        case 95: return "Tormenta";
        case 96:
        case 99: return "Tormenta con granizo";
        default: return "Tiempo desconocido";
    }
}

inline void fetch_task(void *) {
    Snapshot result = get_snapshot();
    result.loading = true;
    result.configured = true;
    snprintf(result.message, sizeof(result.message), "Conectando WiFi...");

    Serial.println("[METEO] Conectando a WiFi...");
    WiFi.mode(WIFI_STA);

    const int16_t network_count = WiFi.scanNetworks();
    bool configured_ssid_found = false;
    for (int16_t i = 0; i < network_count; ++i) {
        for (const WifiNetwork &network : WIFI_NETWORKS) {
            if (network.ssid[0] != '\0' && WiFi.SSID(i) == network.ssid) {
                configured_ssid_found = true;
                Serial.printf("[METEO] Red configurada visible: canal=%d, RSSI=%d dBm\n",
                              WiFi.channel(i), WiFi.RSSI(i));
                break;
            }
        }
    }
    Serial.printf("[METEO] Escaneo: %d redes; red configurada %s\n",
                  network_count,
                  configured_ssid_found ? "detectada" : "no detectada (o red oculta)");
    WiFi.scanDelete();

    bool wifi_connected = false;
    for (uint8_t index = 0; index < WIFI_NETWORK_COUNT; ++index) {
        const WifiNetwork &network = WIFI_NETWORKS[index];
        if (network.ssid[0] == '\0') continue;

        Serial.printf("[METEO] Intentando red configurada %u/%u\n",
                      static_cast<unsigned>(index + 1),
                      static_cast<unsigned>(WIFI_NETWORK_COUNT));
        WiFi.disconnect(false, false);
        WiFi.begin(network.ssid, network.password);
        const uint32_t wifi_started_ms = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - wifi_started_ms < 15000) {
            vTaskDelay(pdMS_TO_TICKS(250));
        }

        if (WiFi.status() == WL_CONNECTED) {
            wifi_connected = true;
            break;
        }
        Serial.printf("[METEO] Red %u falló: status=%d tras %lu ms\n",
                      static_cast<unsigned>(index + 1), static_cast<int>(WiFi.status()),
                      static_cast<unsigned long>(millis() - wifi_started_ms));
    }

    if (!wifi_connected) {
        snprintf(result.message, sizeof(result.message), "Sin WiFi");
        finish_fetch_task(result);
        return;
    }

    Serial.println("[METEO] CONEXION WIFI OBTENIDA");
    Serial.printf("[METEO] IP asignada: %s, RSSI=%d dBm\n",
                  WiFi.localIP().toString().c_str(), WiFi.RSSI());
    Serial.printf("[METEO] Solicitando Open-Meteo para lat=%.5f, lon=%.5f\n",
                  weather_config::LATITUDE, weather_config::LONGITUDE);

    char url[320];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%.5f&longitude=%.5f"
             "&current=temperature_2m,relative_humidity_2m,weather_code"
             "&hourly=temperature_2m&forecast_hours=6&timezone=auto",
             weather_config::LATITUDE, weather_config::LONGITUDE);

    WiFiClientSecure client;
    client.setCACert(OPEN_METEO_ROOT_CA);
    HTTPClient http;
    http.setConnectTimeout(8000);
    http.setTimeout(8000);

    if (!http.begin(client, url)) {
        Serial.println("[METEO] HTTPClient.begin() falló");
        snprintf(result.message, sizeof(result.message), "Error HTTP");
        finish_fetch_task(result);
        return;
    }

    const int http_code = http.GET();
    Serial.printf("[METEO] Respuesta HTTP: %d\n", http_code);
    if (http_code != HTTP_CODE_OK) {
        if (http_code < 0) {
            Serial.printf("[METEO] Error de transporte: %s\n",
                          http.errorToString(http_code).c_str());
        }
        http.end();
        snprintf(result.message, sizeof(result.message), "HTTP %d", http_code);
        finish_fetch_task(result);
        return;
    }

    const String payload = http.getString();
    http.end();
    Serial.printf("[METEO] Cuerpo recibido: %u bytes\n",
                  static_cast<unsigned>(payload.length()));

    JsonDocument document;
    const DeserializationError json_error = deserializeJson(document, payload);
    if (json_error) {
        const size_t preview_length = payload.length() < 160 ? payload.length() : 160;
        Serial.printf("[METEO] Error JSON: %s; inicio del cuerpo: %.*s\n",
                      json_error.c_str(), static_cast<int>(preview_length), payload.c_str());
        snprintf(result.message, sizeof(result.message), "Error JSON");
        finish_fetch_task(result);
        return;
    }

    JsonObjectConst current = document["current"].as<JsonObjectConst>();
    if (current.isNull() || current["temperature_2m"].isNull() ||
        current["relative_humidity_2m"].isNull() || current["weather_code"].isNull()) {
        Serial.println("[METEO] JSON válido, pero faltan campos current esperados");
        snprintf(result.message, sizeof(result.message), "Datos incompletos");
        finish_fetch_task(result);
        return;
    }

    result.temperature_tenths = static_cast<int16_t>(
        lroundf(current["temperature_2m"].as<float>() * 10.0f));
    result.humidity = static_cast<int8_t>(current["relative_humidity_2m"].as<int>());
    result.weather_code = current["weather_code"].as<uint16_t>();
    result.has_data = true;
    result.hourly_count = 0;

    JsonArrayConst hourly = document["hourly"]["temperature_2m"].as<JsonArrayConst>();
    for (JsonVariantConst value : hourly) {
        if (result.hourly_count >= HOURLY_COUNT) break;
        if (!value.isNull()) {
            result.hourly_temperature[result.hourly_count++] =
                static_cast<int8_t>(lroundf(value.as<float>()));
        }
    }

    Serial.printf("[METEO] Datos OK: temp=%d.%d C, humedad=%d%%, código=%u, horas=%u\n",
                  result.temperature_tenths / 10,
                  abs(result.temperature_tenths % 10),
                  static_cast<int>(result.humidity),
                  static_cast<unsigned>(result.weather_code),
                  static_cast<unsigned>(result.hourly_count));
    snprintf(result.message, sizeof(result.message), "Actualizado");
    finish_fetch_task(result, true);
}

inline void refresh() {
    if (!wifi_is_configured() || !weather_config::LOCATION_CONFIGURED) {
        Serial.println("[METEO] Consulta cancelada: falta SSID o ubicación configurada");
        Snapshot result = get_snapshot();
        result.configured = false;
        snprintf(result.message, sizeof(result.message), "Configura METEO");
        publish_result(result);
        return;
    }

    Snapshot result = get_snapshot();
    if (result.loading) return;
    result.loading = true;
    result.configured = true;
    snprintf(result.message, sizeof(result.message), "Solicitando...");
    last_attempt_ms = millis();
    has_attempted = true;
    portENTER_CRITICAL(&snapshot_mux);
    snapshot.loading = true;
    snapshot.configured = true;
    snprintf(snapshot.message, sizeof(snapshot.message), "%s", result.message);
    ++snapshot.revision;
    portEXIT_CRITICAL(&snapshot_mux);

    if (xTaskCreate(fetch_task, "weather_fetch", 8192, nullptr, 1, nullptr) != pdPASS) {
        Serial.println("[METEO] No se pudo crear la tarea de descarga");
        result.loading = false;
        snprintf(result.message, sizeof(result.message), "Sin memoria tarea");
        publish_result(result);
    }
}

inline void refresh_if_due() {
    const Snapshot current = get_snapshot();
    if (current.loading || !wifi_is_configured() ||
        !weather_config::LOCATION_CONFIGURED) return;

    const uint32_t now = millis();
    if (!has_attempted || now - last_attempt_ms >= REFRESH_INTERVAL_MS) {
        refresh();
    }
}

}  // namespace weather_service
