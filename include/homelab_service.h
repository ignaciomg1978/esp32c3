#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <cstring>

#include "homelab_config.h"
#include "weather_config.h"  // credenciales WiFi compartidas con METEO

namespace homelab_service {

constexpr uint8_t MAX_SERVICES = 6;         // huecos en pantalla
constexpr uint8_t MAX_TRACKED_SERVICES = 24;  // contados en el total
constexpr uint32_t REFRESH_INTERVAL_MS = 60UL * 1000UL;

struct ServiceStatus {
    char name[17] = "";
    bool up = false;
};

struct Snapshot {
    bool configured = false;
    bool loading = false;
    bool has_data = false;
    uint8_t cpu_percent = 0;
    uint8_t ram_percent = 0;
    ServiceStatus services[MAX_SERVICES];
    uint8_t display_count = 0;   // servicios en services[] (máx. 6)
    uint8_t service_count = 0;   // total comprobado por el servidor
    uint8_t services_up = 0;     // de ese total, cuántos responden
    uint32_t revision = 0;
    uint32_t updated_at_ms = 0;
    bool last_fetch_failed = false;
    char message[28] = "Configura HOMELAB";
};

static Snapshot snapshot;
static portMUX_TYPE snapshot_mux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t last_attempt_ms = 0;
static bool has_attempted = false;

inline bool is_configured() {
    return homelab_config::STATUS_URL[0] != '\0' &&
           weather_config::WIFI_SSID[0] != '\0';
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
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
    Snapshot published = result;
    published.last_fetch_failed = !success;
    if (success) {
        published.updated_at_ms = millis();
    }
    publish_result(published);
    Serial.printf("[HOMELAB] Consulta finalizada: %s\n", result.message);
    vTaskDelete(nullptr);
}

inline bool connect_wifi() {
    WiFi.mode(WIFI_STA);
    const char *ssids[] = {weather_config::WIFI_SSID,
                           weather_config::WIFI_SSID_FALLBACK};
    const char *passwords[] = {weather_config::WIFI_PASSWORD,
                               weather_config::WIFI_PASSWORD_FALLBACK};
    for (uint8_t index = 0; index < 2; ++index) {
        if (ssids[index][0] == '\0') continue;
        WiFi.disconnect(false, false);
        WiFi.begin(ssids[index], passwords[index]);
        const uint32_t started_ms = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - started_ms < 15000) {
            vTaskDelay(pdMS_TO_TICKS(250));
        }
        if (WiFi.status() == WL_CONNECTED) return true;
    }
    return false;
}

inline void fetch_task(void *) {
    Snapshot result = get_snapshot();
    result.loading = true;
    result.configured = true;
    snprintf(result.message, sizeof(result.message), "Conectando WiFi...");

    Serial.printf("[HOMELAB] Consultando %s\n", homelab_config::STATUS_URL);
    if (!connect_wifi()) {
        snprintf(result.message, sizeof(result.message), "Sin WiFi");
        finish_fetch_task(result);
        return;
    }
    Serial.printf("[HOMELAB] WiFi OK, IP %s\n",
                  WiFi.localIP().toString().c_str());

    HTTPClient http;
    http.setConnectTimeout(5000);
    http.setTimeout(5000);
    if (!http.begin(homelab_config::STATUS_URL)) {
        snprintf(result.message, sizeof(result.message), "Error HTTP");
        finish_fetch_task(result);
        return;
    }
    if (homelab_config::TOKEN[0] != '\0') {
        http.addHeader("X-Llavero-Token", homelab_config::TOKEN);
    }

    const int http_code = http.GET();
    Serial.printf("[HOMELAB] Respuesta HTTP: %d\n", http_code);
    if (http_code != HTTP_CODE_OK) {
        http.end();
        snprintf(result.message, sizeof(result.message), "HTTP %d", http_code);
        finish_fetch_task(result);
        return;
    }

    const String payload = http.getString();
    http.end();

    JsonDocument document;
    if (deserializeJson(document, payload)) {
        snprintf(result.message, sizeof(result.message), "Error JSON");
        finish_fetch_task(result);
        return;
    }
    if (document["cpu"].isNull() || document["ram"].isNull()) {
        snprintf(result.message, sizeof(result.message), "Datos incompletos");
        finish_fetch_task(result);
        return;
    }

    const int cpu = document["cpu"].as<int>();
    const int ram = document["ram"].as<int>();
    result.cpu_percent = static_cast<uint8_t>(cpu < 0 ? 0 : (cpu > 100 ? 100 : cpu));
    result.ram_percent = static_cast<uint8_t>(ram < 0 ? 0 : (ram > 100 ? 100 : ram));
    // Se cuentan todos, pero en pantalla solo caben 6: van primero
    // los caídos y se rellena con los primeros que responden, en el
    // orden de LLAVERO_SERVICES.
    ServiceStatus tracked[MAX_TRACKED_SERVICES];
    uint8_t tracked_count = 0;
    result.service_count = 0;
    result.services_up = 0;
    for (JsonObjectConst service : document["services"].as<JsonArrayConst>()) {
        const bool up = service["up"].as<bool>();
        ++result.service_count;
        if (up) ++result.services_up;
        if (tracked_count >= MAX_TRACKED_SERVICES) continue;
        ServiceStatus &slot = tracked[tracked_count++];
        snprintf(slot.name, sizeof(slot.name), "%s",
                 service["name"].as<const char *>() ?: "?");
        slot.up = up;
    }
    result.display_count = 0;
    for (uint8_t pass = 0; pass < 2; ++pass) {
        for (uint8_t index = 0; index < tracked_count; ++index) {
            if (result.display_count >= MAX_SERVICES) break;
            if (tracked[index].up != (pass == 1)) continue;
            result.services[result.display_count++] = tracked[index];
        }
    }
    result.has_data = true;
    snprintf(result.message, sizeof(result.message), "Actualizado");
    Serial.printf("[HOMELAB] CPU=%u%% RAM=%u%% servicios=%u\n",
                  result.cpu_percent, result.ram_percent, result.service_count);
    finish_fetch_task(result, true);
}

inline void refresh() {
    if (!is_configured()) {
        Snapshot result = get_snapshot();
        result.configured = false;
        snprintf(result.message, sizeof(result.message), "Configura HOMELAB");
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

    if (xTaskCreate(fetch_task, "homelab_fetch", 8192, nullptr, 1, nullptr) != pdPASS) {
        Serial.println("[HOMELAB] No se pudo crear la tarea de consulta");
        result.loading = false;
        snprintf(result.message, sizeof(result.message), "Sin memoria tarea");
        publish_result(result);
    }
}

inline void refresh_if_due() {
    const Snapshot current = get_snapshot();
    if (current.loading) return;
    if (!is_configured()) {
        // Sin este aviso, una URL vacía en homelab_secrets.h dejaba la
        // pantalla en "Conectando..." sin ninguna pista en el log.
        static bool warned = false;
        if (!warned) {
            warned = true;
            Serial.println("[HOMELAB] Sin configurar: revisa "
                           "include/homelab_secrets.h (STATUS_URL) y el WiFi");
            Snapshot result = current;
            result.configured = false;
            snprintf(result.message, sizeof(result.message),
                     "Configura HOMELAB");
            publish_result(result);
        }
        return;
    }
    const uint32_t now = millis();
    if (!has_attempted || now - last_attempt_ms >= REFRESH_INTERVAL_MS) {
        refresh();
    }
}

}  // namespace homelab_service
