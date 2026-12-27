#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "openai_api_root_ca.h"
#include "openai_metrics_config.h"
#include "openai_metrics_secrets.h"
#include "weather_service.h"

namespace openai_metrics {

constexpr uint32_t REFRESH_INTERVAL_MS = 15UL * 60UL * 1000UL;
constexpr uint8_t MAX_COST_PAGES = 24;
constexpr uint32_t MAX_COST_BUCKETS = 180;
constexpr time_t VALID_UNIX_TIME = 1700000000;

struct Snapshot {
    bool configured = false;
    bool loading = false;
    bool has_data = false;
    float estimated_balance_usd = 0.0f;
    float period_spend_usd = 0.0f;
    float deposit_reference_usd = 0.0f;
    bool stale = false;
    uint32_t revision = 0;
    char message[28] = "Configura OpenAI";
};

static Snapshot snapshot;
static portMUX_TYPE snapshot_mux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t last_attempt_ms = 0;
static bool has_attempted = false;

inline bool is_configured() {
    return openai_metrics_secrets::ADMIN_API_KEY[0] != '\0' &&
           openai_metrics_config::LAST_DEPOSIT_UNIX > 0 &&
           openai_metrics_config::INITIAL_BALANCE_USD > 0.0f;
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

inline void stop_wifi() {
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
}

inline void finish_task(const Snapshot &result) {
    stop_wifi();
    publish_result(result);
    Serial.printf("[OPENAI] Consulta directa: %s\n", result.message);
    vTaskDelete(nullptr);
}

inline bool encode_query_value(const char *input, char *output, size_t output_size) {
    static constexpr char HEX_DIGITS[] = "0123456789ABCDEF";
    size_t written = 0;
    for (const uint8_t *cursor = reinterpret_cast<const uint8_t *>(input);
         *cursor != '\0'; ++cursor) {
        const uint8_t value = *cursor;
        const bool unreserved = (value >= 'A' && value <= 'Z') ||
                                (value >= 'a' && value <= 'z') ||
                                (value >= '0' && value <= '9') ||
                                value == '-' || value == '_' || value == '.' || value == '~';
        const size_t needed = unreserved ? 1 : 3;
        if (written + needed >= output_size) return false;
        if (unreserved) {
            output[written++] = static_cast<char>(value);
        } else {
            output[written++] = '%';
            output[written++] = HEX_DIGITS[value >> 4];
            output[written++] = HEX_DIGITS[value & 0x0F];
        }
    }
    output[written] = '\0';
    return true;
}

inline bool fetch_costs(double &total_cost, char *error, size_t error_size) {
    const time_t start_time = static_cast<time_t>(openai_metrics_config::LAST_DEPOSIT_UNIX);
    const time_t end_time = time(nullptr);
    if (end_time < VALID_UNIX_TIME || end_time <= start_time) {
        snprintf(error, error_size, "Fecha/hora invalida");
        return false;
    }

    WiFiClientSecure client;
    client.setCACert(OPENAI_ROOT_CA);
    client.setTimeout(15);
    total_cost = 0.0;
    String page_cursor;
    uint32_t bucket_count = 0;
    for (uint8_t page = 0; page < MAX_COST_PAGES; ++page) {
        char encoded_cursor[480] = "";
        if (page > 0 && !encode_query_value(page_cursor.c_str(), encoded_cursor,
                                              sizeof(encoded_cursor))) {
            snprintf(error, error_size, "Cursor demasiado largo");
            return false;
        }

        char url[768];
        snprintf(url, sizeof(url),
                 "https://api.openai.com/v1/organization/costs?start_time=%lld"
                 "&bucket_width=1d&limit=%lu%s%s",
                 static_cast<long long>(start_time),
                 static_cast<unsigned long>(MAX_COST_BUCKETS),
                 page > 0 ? "&page=" : "", page > 0 ? encoded_cursor : "");

        HTTPClient http;
        http.setConnectTimeout(10000);
        http.setTimeout(15000);
        if (!http.begin(client, url)) {
            snprintf(error, error_size, "Error HTTP begin");
            return false;
        }
        http.addHeader("Authorization", String("Bearer ") +
                                          openai_metrics_secrets::ADMIN_API_KEY);
        http.addHeader("Accept", "application/json");

        const int http_code = http.GET();
        if (http_code != HTTP_CODE_OK) {
            if (http_code < 0) {
                Serial.printf("[OPENAI] Transporte: %s\n",
                              http.errorToString(http_code).c_str());
            }
            Serial.printf("[OPENAI] Costs HTTP %d\n", http_code);
            http.end();
            snprintf(error, error_size, "OpenAI HTTP %d", http_code);
            return false;
        }

        JsonDocument document;
        const DeserializationError json_error = deserializeJson(document, http.getStream());
        http.end();
        if (json_error) {
            snprintf(error, error_size, "JSON OpenAI invalido");
            return false;
        }

        JsonArrayConst buckets = document["data"].as<JsonArrayConst>();
        if (buckets.isNull()) {
            snprintf(error, error_size, "Respuesta OpenAI invalida");
            return false;
        }
        for (JsonObjectConst bucket : buckets) {
            JsonArrayConst results = bucket["results"].as<JsonArrayConst>();
            if (results.isNull()) continue;
            for (JsonObjectConst item : results) {
                JsonObjectConst amount = item["amount"].as<JsonObjectConst>();
                const char *currency = amount["currency"] | "usd";
                const double value = amount["value"] | 0.0;
                if (strcmp(currency, "usd") != 0 || !std::isfinite(value) || value < 0.0) {
                    snprintf(error, error_size, "Coste OpenAI invalido");
                    return false;
                }
                total_cost += value;
                if (!std::isfinite(total_cost)) {
                    snprintf(error, error_size, "Total OpenAI invalido");
                    return false;
                }
            }
            if (++bucket_count > MAX_COST_PAGES * MAX_COST_BUCKETS) {
                snprintf(error, error_size, "Demasiados datos OpenAI");
                return false;
            }
        }

        const bool has_more = document["has_more"] | false;
        if (!has_more) return true;
        page_cursor = document["next_page"].as<String>();
        if (page_cursor.isEmpty()) {
            snprintf(error, error_size, "Paginacion OpenAI invalida");
            return false;
        }
    }

    snprintf(error, error_size, "Limite de paginas OpenAI");
    return false;
}

inline void fetch_task(void *) {
    Snapshot result = get_snapshot();
    result.configured = true;
    result.loading = true;
    // Conserva la última lectura correcta mientras se actualiza o si falla la red/API.
    // El estado stale la distingue de una respuesta recién obtenida.
    result.stale = result.has_data;
    snprintf(result.message, sizeof(result.message), "Conectando...");

    WiFi.mode(WIFI_STA);
    bool wifi_connected = false;
    for (uint8_t i = 0; i < weather_service::WIFI_NETWORK_COUNT; ++i) {
        const weather_service::WifiNetwork &network = weather_service::WIFI_NETWORKS[i];
        if (network.ssid[0] == '\0') continue;
        WiFi.disconnect(false, false);
        WiFi.begin(network.ssid, network.password);
        const uint32_t started_ms = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - started_ms < 15000) {
            vTaskDelay(pdMS_TO_TICKS(250));
        }
        if (WiFi.status() == WL_CONNECTED) {
            wifi_connected = true;
            break;
        }
    }
    if (!wifi_connected) {
        snprintf(result.message, sizeof(result.message), "Sin WiFi");
        finish_task(result);
        return;
    }

    configTime(0, 0, "pool.ntp.org", "time.nist.gov");
    time_t now = time(nullptr);
    const uint32_t ntp_started_ms = millis();
    while (now < VALID_UNIX_TIME && millis() - ntp_started_ms < 20000) {
        vTaskDelay(pdMS_TO_TICKS(500));
        now = time(nullptr);
    }
    if (now < VALID_UNIX_TIME) {
        snprintf(result.message, sizeof(result.message), "Error hora NTP");
        finish_task(result);
        return;
    }

    double total_cost = 0.0;
    char error[sizeof(result.message)] = "Error OpenAI";
    if (!fetch_costs(total_cost, error, sizeof(error))) {
        snprintf(result.message, sizeof(result.message), "%s", error);
        finish_task(result);
        return;
    }

    result.period_spend_usd = static_cast<float>(total_cost);
    result.estimated_balance_usd = openai_metrics_config::INITIAL_BALANCE_USD -
                                   result.period_spend_usd;
    if (result.estimated_balance_usd < 0.0f) result.estimated_balance_usd = 0.0f;
    result.deposit_reference_usd = openai_metrics_config::INITIAL_BALANCE_USD;
    result.has_data = true;
    result.stale = false;
    snprintf(result.message, sizeof(result.message), "Estimacion diaria");
    finish_task(result);
}

inline void refresh() {
    if (!is_configured()) {
        Snapshot result = get_snapshot();
        result.configured = false;
        if (openai_metrics_secrets::ADMIN_API_KEY[0] == '\0') {
            snprintf(result.message, sizeof(result.message), "Configura Admin key");
        } else {
            snprintf(result.message, sizeof(result.message), "Configura fecha recarga");
        }
        publish_result(result);
        return;
    }

    Snapshot result = get_snapshot();
    if (result.loading) return;
    result.loading = true;
    result.configured = true;
    snprintf(result.message, sizeof(result.message), "Solicitando OpenAI...");
    last_attempt_ms = millis();
    has_attempted = true;
    portENTER_CRITICAL(&snapshot_mux);
    snapshot.loading = true;
    snapshot.configured = true;
    snapshot.revision++;
    snprintf(snapshot.message, sizeof(snapshot.message), "%s", result.message);
    portEXIT_CRITICAL(&snapshot_mux);

    if (xTaskCreate(fetch_task, "openai_fetch", 12288, nullptr, 1, nullptr) != pdPASS) {
        result.loading = false;
        result.has_data = false;
        result.stale = false;
        snprintf(result.message, sizeof(result.message), "Sin memoria tarea");
        publish_result(result);
    }
}

inline void refresh_if_due() {
    const Snapshot current = get_snapshot();
    if (current.loading) return;
    if (!is_configured()) {
        const char *expected_message = openai_metrics_secrets::ADMIN_API_KEY[0] == '\0'
                                           ? "Configura Admin key"
                                           : "Configura fecha recarga";
        if (strncmp(current.message, expected_message, sizeof(current.message)) != 0) {
            refresh();
        }
        return;
    }
    // METEO y OPENAI comparten la radio; no solapar tareas que cambien el modo WiFi.
    if (weather_service::get_snapshot().loading) return;
    const uint32_t now = millis();
    if (!has_attempted || now - last_attempt_ms >= REFRESH_INTERVAL_MS) refresh();
}

}  // namespace openai_metrics

