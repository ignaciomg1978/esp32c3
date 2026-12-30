#include <Arduino.h>
#include <WiFi.h>
#include <cmath>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include "display_driver.h"
#include "buttons.h"
#include "weather_service.h"
#include "weather_view_model.h"
#include "timer_view_model.h"
#include "openai_metrics_service.h"
#include "homelab_service.h"


#if 0


namespace {
constexpr uint8_t ANALOG_PIN = 1;  // P111 / GPIO1 ADC input
constexpr uint8_t KEY_START = 8;
constexpr uint8_t KEY_RESET = 10;
constexpr uint8_t KEY_WAKE = 9;
constexpr uint32_t SAMPLE_MS = 40;
constexpr uint32_t SCREEN_TIMEOUT_MS = 15000;

lv_obj_t *voltage_label;
lv_obj_t *minutes_label;
lv_obj_t *timer_label;
lv_obj_t *status_label;
lv_obj_t *gauge_arc;
lv_obj_t *progress_bar;
lv_obj_t *sleep_overlay;
float filtered_adc = 0.0f;
uint16_t focus_minutes = 25;
uint32_t remaining_seconds = 25 * 60;
uint32_t last_sample_ms = 0;
uint32_t last_second_ms = 0;
uint32_t last_activity_ms = 0;
bool running = false;
bool screen_on = true;

struct DebouncedButton {
    explicit DebouncedButton(uint8_t button_pin)
        : pin(button_pin), stable(HIGH), previous(HIGH), changed_ms(0) {}

    uint8_t pin;
    bool stable;
    bool previous;
    uint32_t changed_ms;

    bool pressed(uint32_t now) {
        const bool reading = digitalRead(pin);
        if (reading != previous) { previous = reading; changed_ms = now; }
        if (reading != stable && now - changed_ms >= 25) {
            stable = reading;
            return stable == LOW;
        }
        return false;
    }
};
DebouncedButton start_button{KEY_START};
DebouncedButton reset_button{KEY_RESET};
DebouncedButton wake_button{KEY_WAKE};

void color(lv_obj_t *obj, uint32_t value) {
    lv_obj_set_style_text_color(obj, lv_color_hex(value), 0);
}
lv_obj_t *make_label(lv_obj_t *parent, const char *text, const lv_font_t *font,
                     int x, int y, uint32_t value) {
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, font, 0);
    color(label, value);
    lv_obj_set_pos(label, x, y);
    return label;
}
void update_timer() {
    lv_label_set_text_fmt(timer_label, "%02lu:%02lu",
        static_cast<unsigned long>(remaining_seconds / 60),
        static_cast<unsigned long>(remaining_seconds % 60));
    const uint32_t total = static_cast<uint32_t>(focus_minutes) * 60;
    lv_bar_set_value(progress_bar, total ? 100UL * (total - remaining_seconds) / total : 0,
                     LV_ANIM_ON);
}
void set_status(const char *text, uint32_t value) {
    lv_label_set_text(status_label, text);
    color(status_label, value);
}
void build_ui() {
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x070A0F), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    make_label(screen, "FOCUS", &lv_font_montserrat_12, 7, 4, 0xF5F7FA);
    make_label(screen, "ANALOG TIMER", &lv_font_montserrat_10, 55, 5, 0x687386);
    lv_obj_t *dot = lv_obj_create(screen);
    lv_obj_remove_style_all(dot);
    lv_obj_set_size(dot, 5, 5);
    lv_obj_set_pos(dot, 116, 8);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dot, lv_color_hex(0xFFB020), 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);

    gauge_arc = lv_arc_create(screen);
    lv_obj_set_size(gauge_arc, 48, 48);
    lv_obj_set_pos(gauge_arc, 6, 21);
    lv_arc_set_rotation(gauge_arc, 135);
        lv_arc_set_bg_angles(gauge_arc, 0, 270);
    lv_arc_set_range(gauge_arc, 0, 4095);
    lv_obj_remove_style(gauge_arc, nullptr, LV_PART_KNOB);
    lv_obj_set_style_arc_width(gauge_arc, 5, LV_PART_MAIN);

    lv_obj_set_style_arc_width(gauge_arc, 5, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(gauge_arc, lv_color_hex(0x242B36), LV_PART_MAIN);
    lv_obj_set_style_arc_color(gauge_arc, lv_color_hex(0xFFB020), LV_PART_INDICATOR);






    // Five restrained calibration ticks around the 270-degree analog scale.
    static constexpr int8_t tick_xy[][2] = {{7, 57}, {4, 33}, {28, 18}, {52, 33}, {49, 57}};
    for (const auto &point : tick_xy) {
        lv_obj_t *tick = lv_obj_create(screen);
        lv_obj_remove_style_all(tick);
        lv_obj_set_size(tick, 2, 3);
        lv_obj_set_pos(tick, point[0], point[1]);
        lv_obj_set_style_bg_color(tick, lv_color_hex(0x687386), 0);
        lv_obj_set_style_bg_opa(tick, LV_OPA_COVER, 0);
    }

    voltage_label = make_label(screen, "0.00", &lv_font_montserrat_12, 14, 38, 0xFFFFFF);
    make_label(screen, "V", &lv_font_montserrat_10, 40, 40, 0x7C8798);
    make_label(screen, "DURATION", &lv_font_montserrat_10, 65, 24, 0x7C8798);
    minutes_label = make_label(screen, "25", &lv_font_montserrat_24, 63, 34, 0xFFB020);
    make_label(screen, "MIN", &lv_font_montserrat_10, 101, 49, 0x7C8798);

    lv_obj_t *divider = lv_obj_create(screen);
    lv_obj_remove_style_all(divider);
    lv_obj_set_size(divider, 116, 1);
    lv_obj_set_pos(divider, 6, 72);
    lv_obj_set_style_bg_color(divider, lv_color_hex(0x202631), 0);
    lv_obj_set_style_bg_opa(divider, LV_OPA_COVER, 0);
    timer_label = make_label(screen, "25:00", &lv_font_montserrat_24, 27, 76, 0xF5F7FA);
    progress_bar = lv_bar_create(screen);
    lv_obj_set_size(progress_bar, 116, 5);
    lv_obj_set_pos(progress_bar, 6, 105);
    lv_bar_set_range(progress_bar, 0, 100);
        lv_obj_set_style_radius(progress_bar, 3, LV_PART_MAIN);
    lv_obj_set_style_radius(progress_bar, 3, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(progress_bar, lv_color_hex(0x242B36), LV_PART_MAIN);
    lv_obj_set_style_bg_color(progress_bar, lv_color_hex(0xFFB020), LV_PART_INDICATOR);

        status_label = make_label(screen, "READY", &lv_font_montserrat_10, 7, 115, 0x60D394);
    make_label(screen, "K1 PLAY", &lv_font_montserrat_10, 48, 115, 0x7C8798);
    make_label(screen, "K2 RST", &lv_font_montserrat_10, 92, 115, 0x7C8798);

    // Overlay para "apagado visual" (pantalla negra sin backlight control real).
    sleep_overlay = lv_obj_create(screen);
    lv_obj_remove_style_all(sleep_overlay);
    lv_obj_set_size(sleep_overlay, 128, 128);
    lv_obj_set_pos(sleep_overlay, 0, 0);
    lv_obj_set_style_bg_color(sleep_overlay, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(sleep_overlay, LV_OPA_COVER, 0);
    lv_obj_add_flag(sleep_overlay, LV_OBJ_FLAG_HIDDEN);
}

void sample_analog() {
    const uint16_t raw = analogRead(ANALOG_PIN);
    filtered_adc += 0.16f * (static_cast<float>(raw) - filtered_adc);
    const int reading = constrain(static_cast<int>(filtered_adc + 0.5f), 0, 4095);
    lv_arc_set_value(gauge_arc, reading);
    lv_label_set_text_fmt(voltage_label, "%.2f", filtered_adc * 3.3f / 4095.0f);
    if (!running) {
        const uint16_t selected = 5 + reading * 55L / 4095;
        if (selected != focus_minutes) {
            focus_minutes = selected;
            remaining_seconds = static_cast<uint32_t>(focus_minutes) * 60;
            lv_label_set_text_fmt(minutes_label, "%u", static_cast<unsigned>(focus_minutes));
            update_timer();
        }
    }
}

void screen_wake() {
    if (!screen_on) {
        lv_obj_add_flag(sleep_overlay, LV_OBJ_FLAG_HIDDEN);
        screen_on = true;
        lv_obj_invalidate(lv_screen_active());
        Serial.println("Pantalla ENCENDIDA");
    }
    last_activity_ms = millis();
}

void screen_sleep() {
    if (screen_on) {
        lv_obj_clear_flag(sleep_overlay, LV_OBJ_FLAG_HIDDEN);
        screen_on = false;
        Serial.println("Pantalla APAGADA (inactividad, visual)");
    }
}
}  // namespace

void setup() {
    Serial.begin(115200);
        pinMode(KEY_START, INPUT_PULLUP);
    pinMode(KEY_RESET, INPUT_PULLUP);
    pinMode(KEY_WAKE, INPUT_PULLUP);
    analogReadResolution(12);
    analogSetPinAttenuation(ANALOG_PIN, ADC_11db);
    display_driver_init();
    build_ui();
    filtered_adc = analogRead(ANALOG_PIN);
        sample_analog();
    last_second_ms = millis();
    last_activity_ms = last_second_ms;
}
void loop() {
    const uint32_t now = millis();
    const bool p_start = start_button.pressed(now);
    const bool p_reset = reset_button.pressed(now);
    const bool p_wake = wake_button.pressed(now);
    const bool any_press = p_start || p_reset || p_wake;

    if (any_press) {
        const bool was_off = !screen_on;
        screen_wake();

        // Primera pulsación tras sleep: solo despertar.
        if (was_off) {
            lv_timer_handler();
            delay(5);
            return;
        }
    }

    if (p_start) {
        if (!remaining_seconds) remaining_seconds = static_cast<uint32_t>(focus_minutes) * 60;
        running = !running;
        last_second_ms = now;
        set_status(running ? "RUN" : "PAUSE", running ? 0xFFB020 : 0xFF6B6B);
    }

    if (p_reset) {
        running = false;
        remaining_seconds = static_cast<uint32_t>(focus_minutes) * 60;
        update_timer();
        set_status("READY", 0x60D394);
    }

    if (now - last_sample_ms >= SAMPLE_MS) {
        last_sample_ms = now;
        sample_analog();
    }

    if (running && now - last_second_ms >= 1000) {
        const uint32_t elapsed = (now - last_second_ms) / 1000;
        last_second_ms += elapsed * 1000;
        remaining_seconds = elapsed >= remaining_seconds ? 0 : remaining_seconds - elapsed;
        update_timer();
        if (!remaining_seconds) {
            running = false;
            set_status("DONE", 0x60D394);
        }
    }

    if (screen_on && (now - last_activity_ms > SCREEN_TIMEOUT_MS)) {
        screen_sleep();
    }

    lv_timer_handler();
    delay(5);
}


#endif

#if 1
struct AppInfo {
    const char *name;
    const char *description;
    lv_color_t accent;
};

static const AppInfo APPS[] = {
    {"METEO", "Tiempo actual", lv_color_make(40, 170, 255)},
    {"HOMELAB", "CPU/RAM y estado", lv_color_make(70, 220, 130)},
    {"SISTEMA", "Ajustes y timer", lv_color_make(255, 165, 45)},
    {"OPENAI", "Gasto API y saldo", lv_color_make(175, 120, 255)},
};
static constexpr uint8_t APP_COUNT = sizeof(APPS) / sizeof(APPS[0]);

static uint8_t selected_app = 0;
static bool app_is_open = false;
static bool screen_on = true;
static unsigned long last_activity_ms = 0;
static unsigned long interaction_locked_until = 0;
static const unsigned long SCREEN_TIMEOUT_MS = 15000;
static const unsigned long TRANSITION_MS = 180;
static lv_obj_t *sleep_overlay = nullptr;

constexpr uint8_t TIMER_ANALOG_PIN = 1;
constexpr uint8_t BATTERY_ADC_PIN = 1;  // Provisional: pendiente confirmar pin dedicado de batería.
constexpr uint32_t TIMER_SAMPLE_MS = 40;
constexpr uint32_t BATTERY_SAMPLE_MS = 1000;
constexpr uint32_t BATTERY_SERIAL_LOG_MS = 5000;
constexpr float ADC_REF_VOLTAGE = 3.3f;
constexpr float BATTERY_DIVIDER_GAIN = 2.0f;  // Ajustar tras validar divisor en hardware.
constexpr float BATTERY_EMPTY_V = 3.30f;
constexpr float BATTERY_FULL_V = 4.20f;
constexpr float BATTERY_VALID_MIN_V = 2.50f;
constexpr float BATTERY_VALID_MAX_V = 4.50f;
constexpr uint32_t BATTERY_PROBE_SCAN_MS = 10000;
constexpr uint8_t BATTERY_PROBE_PINS[] = {0, 1, 2, 3, 4};


static lv_obj_t *launcher_battery_label = nullptr;
static lv_obj_t *system_battery_label = nullptr;
static uint16_t battery_raw = 0;
static float battery_voltage = 0.0f;
static uint8_t battery_percent = 0;
static uint32_t battery_last_sample_ms = 0;
static uint32_t battery_last_log_ms = 0;
static uint32_t battery_last_probe_scan_ms = 0;
static bool battery_estimate_valid = false;


static lv_obj_t *timer_voltage_label = nullptr;
static lv_obj_t *timer_minutes_label = nullptr;
static lv_obj_t *timer_countdown_label = nullptr;
static lv_obj_t *timer_status_label = nullptr;
static lv_obj_t *timer_gauge_arc = nullptr;
static lv_obj_t *timer_progress_bar = nullptr;
static float timer_filtered_adc = 0.0f;
static uint16_t timer_focus_minutes = 25;
static uint32_t timer_remaining_seconds = 25 * 60;
static uint32_t timer_last_sample_ms = 0;
static uint32_t timer_last_second_ms = 0;
static bool timer_running = false;

static lv_obj_t *weather_sky_layer = nullptr;
static lv_obj_t *weather_temperature_label = nullptr;
static lv_obj_t *weather_condition_label = nullptr;
static lv_obj_t *weather_humidity_label = nullptr;
static lv_obj_t *weather_humidity_bar = nullptr;
static lv_obj_t *weather_status_label = nullptr;
static lv_obj_t *weather_chart_min_label = nullptr;
static lv_obj_t *weather_chart_max_label = nullptr;
static lv_obj_t *weather_chart_caption_label = nullptr;
static lv_obj_t *weather_temperature_chart = nullptr;
static lv_chart_series_t *weather_temperature_series = nullptr;
static uint32_t weather_displayed_revision = UINT32_MAX;
static uint32_t weather_displayed_age_minutes = UINT32_MAX;
static weather_view_model::SkyCondition weather_displayed_sky =
    weather_view_model::SkyCondition::Unknown;
static bool weather_sky_drawn = false;
static lv_obj_t *homelab_cpu_value = nullptr;
static lv_obj_t *homelab_cpu_bar = nullptr;
static lv_obj_t *homelab_ram_value = nullptr;
static lv_obj_t *homelab_ram_bar = nullptr;
static lv_obj_t *homelab_status_label = nullptr;
static lv_obj_t *homelab_service_leds[homelab_service::MAX_SERVICES] = {};
static lv_obj_t *homelab_service_labels[homelab_service::MAX_SERVICES] = {};
static uint32_t homelab_displayed_revision = UINT32_MAX;
static uint32_t homelab_displayed_age_minutes = UINT32_MAX;
static lv_obj_t *openai_balance_label = nullptr;
static lv_obj_t *openai_spend_label = nullptr;
static lv_obj_t *openai_status_label = nullptr;
static uint32_t openai_displayed_revision = UINT32_MAX;


static lv_obj_t *make_label(lv_obj_t *parent, const char *text, const lv_font_t *font,
                            lv_color_t color) {
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, color, 0);
    return label;
}

static void style_screen(lv_obj_t *screen) {
    lv_obj_set_style_bg_color(screen, lv_color_make(7, 10, 16), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

    sleep_overlay = lv_obj_create(screen);
    lv_obj_remove_style_all(sleep_overlay);
    lv_obj_set_size(sleep_overlay, 128, 128);
    lv_obj_set_pos(sleep_overlay, 0, 0);
    lv_obj_set_style_bg_color(sleep_overlay, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(sleep_overlay, LV_OPA_COVER, 0);
    if (screen_on) {
        lv_obj_add_flag(sleep_overlay, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(sleep_overlay, LV_OBJ_FLAG_HIDDEN);
    }
}

static void finalize_screen_state() {
    if (!sleep_overlay) return;
    lv_obj_move_foreground(sleep_overlay);
    if (screen_on) {
        lv_obj_add_flag(sleep_overlay, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(sleep_overlay, LV_OBJ_FLAG_HIDDEN);
    }
}

static lv_obj_t *make_icon_block(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t color) {
    lv_obj_t *px = lv_obj_create(parent);
    lv_obj_remove_style_all(px);
    lv_obj_set_size(px, w, h);
    lv_obj_set_pos(px, x, y);
    lv_obj_set_style_bg_color(px, color, 0);
    lv_obj_set_style_bg_opa(px, LV_OPA_COVER, 0);
    return px;
}

// Mini icono estilo "Enter" dibujado por bloques (sin depender de glifos Unicode).
static void make_enter_icon(lv_obj_t *parent, int x, int y, lv_color_t color) {
    lv_obj_t *icon = lv_obj_create(parent);
    lv_obj_remove_style_all(icon);
    lv_obj_set_size(icon, 10, 8);
    lv_obj_set_pos(icon, x, y);

    make_icon_block(icon, 1, 1, 6, 1, color);  // tramo horizontal
    make_icon_block(icon, 6, 1, 1, 4, color);  // bajada
    make_icon_block(icon, 1, 4, 5, 1, color);  // retorno
    make_icon_block(icon, 0, 3, 1, 1, color);  // punta izquierda
    make_icon_block(icon, 1, 2, 1, 1, color);
    make_icon_block(icon, 1, 5, 1, 1, color);
}

static void make_chevron_icon(lv_obj_t *parent, int x, int y, lv_color_t color, bool right) {
    lv_obj_t *icon = lv_obj_create(parent);
    lv_obj_remove_style_all(icon);
    lv_obj_set_size(icon, 5, 7);
    lv_obj_set_pos(icon, x, y);

    if (right) {
        make_icon_block(icon, 1, 1, 1, 1, color);
        make_icon_block(icon, 2, 2, 1, 1, color);
        make_icon_block(icon, 3, 3, 1, 1, color);
        make_icon_block(icon, 2, 4, 1, 1, color);
        make_icon_block(icon, 1, 5, 1, 1, color);
    } else {
        make_icon_block(icon, 3, 1, 1, 1, color);
        make_icon_block(icon, 2, 2, 1, 1, color);
        make_icon_block(icon, 1, 3, 1, 1, color);
        make_icon_block(icon, 2, 4, 1, 1, color);
        make_icon_block(icon, 3, 5, 1, 1, color);
    }
}

static bool label_is_valid(lv_obj_t *label) {
    return label != nullptr && lv_obj_is_valid(label);
}

static bool battery_voltage_is_plausible(float voltage) {
    return voltage >= BATTERY_VALID_MIN_V && voltage <= BATTERY_VALID_MAX_V;
}

static uint8_t battery_percent_from_voltage(float voltage) {

    if (voltage <= BATTERY_EMPTY_V) return 0;
    if (voltage >= BATTERY_FULL_V) return 100;
    const float normalized = (voltage - BATTERY_EMPTY_V) / (BATTERY_FULL_V - BATTERY_EMPTY_V);
    return static_cast<uint8_t>(normalized * 100.0f + 0.5f);
}

static void update_battery_labels() {
    char text[20];
        if (battery_estimate_valid) {
        snprintf(text, sizeof(text), "%u%%", static_cast<unsigned>(battery_percent));
    } else {
        snprintf(text, sizeof(text), "--%%");
    }


    if (label_is_valid(launcher_battery_label)) {
        lv_label_set_text(launcher_battery_label, text);
    }
    if (label_is_valid(system_battery_label)) {
        lv_label_set_text(system_battery_label, text);
    }
}

static void battery_log_probe_scan(uint32_t now_ms) {
    if (now_ms - battery_last_probe_scan_ms < BATTERY_PROBE_SCAN_MS) return;
    battery_last_probe_scan_ms = now_ms;

    Serial.print("BAT scan: ");
    for (size_t i = 0; i < sizeof(BATTERY_PROBE_PINS) / sizeof(BATTERY_PROBE_PINS[0]); ++i) {
        const uint8_t pin = BATTERY_PROBE_PINS[i];
        const uint16_t raw = analogRead(pin);
        const float adc_v = static_cast<float>(raw) * ADC_REF_VOLTAGE / 4095.0f;
        Serial.printf("p%u=%u(%.3fV)", static_cast<unsigned>(pin), static_cast<unsigned>(raw), adc_v);
        if (i + 1 < sizeof(BATTERY_PROBE_PINS) / sizeof(BATTERY_PROBE_PINS[0])) {
            Serial.print(", ");
        }
    }
    Serial.println();
}

static void sample_battery_if_due(uint32_t now_ms) {

    if (now_ms - battery_last_sample_ms < BATTERY_SAMPLE_MS) return;
    battery_last_sample_ms = now_ms;

    battery_raw = analogRead(BATTERY_ADC_PIN);
    const float adc_voltage = static_cast<float>(battery_raw) * ADC_REF_VOLTAGE / 4095.0f;
    battery_voltage = adc_voltage * BATTERY_DIVIDER_GAIN;

    battery_estimate_valid = battery_voltage_is_plausible(battery_voltage);
    if (battery_estimate_valid) {
        battery_percent = battery_percent_from_voltage(battery_voltage);
    }
    update_battery_labels();

        // No explorar GPIO0..GPIO4 con analogRead aquí: GPIO0, GPIO2, GPIO3 y
        // GPIO4 pertenecen al bus de la TFT. El escaneo reconfigura esos pines y
        // deja de llegar el refresco SPI a la pantalla.

        if (now_ms - battery_last_log_ms >= BATTERY_SERIAL_LOG_MS) {

        battery_last_log_ms = now_ms;
        Serial.printf("BAT probe: pin=%u raw=%u adc=%.3fV est=%.3fV %s",
                      static_cast<unsigned>(BATTERY_ADC_PIN),
                      static_cast<unsigned>(battery_raw),
                      adc_voltage,
                      battery_voltage,
                      battery_estimate_valid ? "" : "[INVALID_RANGE] ");
        if (battery_estimate_valid) {
            Serial.printf("pct=%u%%\n", static_cast<unsigned>(battery_percent));
        } else {
            Serial.printf("pct=--\n");
        }
    }
}


static void timer_set_status(const char *text, lv_color_t color) {

    if (!timer_status_label) return;
    lv_label_set_text(timer_status_label, text);
    lv_obj_set_style_text_color(timer_status_label, color, 0);
}

static void timer_update_widgets() {
    if (!timer_countdown_label || !timer_progress_bar) return;
    lv_label_set_text_fmt(timer_countdown_label, "%02lu:%02lu",
                          static_cast<unsigned long>(timer_remaining_seconds / 60),
                          static_cast<unsigned long>(timer_remaining_seconds % 60));
    const uint32_t total = static_cast<uint32_t>(timer_focus_minutes) * 60;
    const uint32_t progress = total ? (100UL * (total - timer_remaining_seconds) / total) : 0;
    lv_bar_set_value(timer_progress_bar, progress, LV_ANIM_ON);
}

static void timer_sample_analog() {
    if (!timer_gauge_arc || !timer_voltage_label) return;
        const uint16_t raw = analogRead(TIMER_ANALOG_PIN);
    timer_filtered_adc += 0.16f * (static_cast<float>(raw) - timer_filtered_adc);

    const int reading = constrain(static_cast<int>(timer_filtered_adc + 0.5f), 0, 4095);

    lv_arc_set_value(timer_gauge_arc, reading);
    lv_label_set_text_fmt(timer_voltage_label, "%.2f", timer_filtered_adc * 3.3f / 4095.0f);

    if (!timer_running && timer_minutes_label) {
        const uint16_t selected = 5 + reading * 55L / 4095;
        if (selected != timer_focus_minutes) {
            timer_focus_minutes = selected;
            timer_remaining_seconds = static_cast<uint32_t>(timer_focus_minutes) * 60;
            lv_label_set_text_fmt(timer_minutes_label, "%u",
                                  static_cast<unsigned>(timer_focus_minutes));
            timer_update_widgets();
        }
    }
}

static void timer_tick(uint32_t now_ms) {
    if (!timer_running) return;
    if (now_ms - timer_last_second_ms < 1000) return;

    const uint32_t elapsed = (now_ms - timer_last_second_ms) / 1000;
    timer_last_second_ms += elapsed * 1000;
    timer_remaining_seconds = timer_view_model::remaining_after_elapsed(timer_remaining_seconds,
                                                                       elapsed);
    timer_update_widgets();

    if (!timer_remaining_seconds) {
        timer_running = false;
        timer_set_status("DONE", lv_color_hex(0x60D394));
    }
}


static void add_dots(lv_obj_t *screen) {
    const int start_x = 52;
    for (uint8_t i = 0; i < APP_COUNT; ++i) {
        lv_obj_t *dot = lv_obj_create(screen);
        lv_obj_remove_style_all(dot);
        lv_obj_set_size(dot, i == selected_app ? 8 : 5, 5);
        lv_obj_set_pos(dot, start_x + (i * 12), 106);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(
            dot, i == selected_app ? APPS[selected_app].accent : lv_color_make(65, 70, 80), 0);
    }
}

static void build_launcher(lv_obj_t *screen) {
    style_screen(screen);

    lv_obj_t *header = make_label(screen, "APPS", &lv_font_montserrat_12,
                                  lv_color_make(150, 160, 175));
    lv_obj_align(header, LV_ALIGN_TOP_LEFT, 8, 5);

        lv_obj_t *position = make_label(screen, "", &lv_font_montserrat_12,
                                    lv_color_make(150, 160, 175));
    lv_label_set_text_fmt(position, "%u/%u", selected_app + 1, APP_COUNT);
    lv_obj_align(position, LV_ALIGN_TOP_RIGHT, -8, 5);

        launcher_battery_label = make_label(screen, "--%", &lv_font_montserrat_10,
                                        lv_color_make(150, 160, 175));

    lv_obj_align(launcher_battery_label, LV_ALIGN_TOP_MID, 0, 7);


    lv_obj_t *card = lv_obj_create(screen);
    lv_obj_set_size(card, 112, 77);
    lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 23);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(card, 10, 0);
    lv_obj_set_style_border_width(card, 2, 0);
    lv_obj_set_style_border_color(card, APPS[selected_app].accent, 0);
    lv_obj_set_style_bg_color(card, lv_color_make(18, 23, 32), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(card, 8, 0);

    lv_obj_t *title = make_label(card, APPS[selected_app].name, &lv_font_montserrat_20,
                                 APPS[selected_app].accent);
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, 0, 1);

    lv_obj_t *description = make_label(card, APPS[selected_app].description,
                                       &lv_font_montserrat_12, lv_color_white());
    lv_obj_set_width(description, 92);
    lv_label_set_long_mode(description, LV_LABEL_LONG_WRAP);
    lv_obj_align(description, LV_ALIGN_TOP_LEFT, 0, 29);

        add_dots(screen);

                const lv_color_t hint_color = lv_color_make(135, 145, 160);
        make_enter_icon(screen, 6, 116, hint_color);
                lv_obj_t *hint_boot = make_label(screen, "Abrir", &lv_font_montserrat_10, hint_color);
        lv_obj_set_pos(hint_boot, 18, 115);

        make_chevron_icon(screen, 54, 116, hint_color, false);
        lv_obj_t *hint_key1 = make_label(screen, "Key1", &lv_font_montserrat_10, hint_color);
        lv_obj_set_pos(hint_key1, 61, 115);

        make_chevron_icon(screen, 88, 116, hint_color, true);
        lv_obj_t *hint_key2 = make_label(screen, "Key2", &lv_font_montserrat_10, hint_color);
        lv_obj_set_pos(hint_key2, 95, 115);



    finalize_screen_state();
}

static void add_app_header(lv_obj_t *screen, const char *title, lv_color_t accent) {
    style_screen(screen);
    lv_obj_t *label = make_label(screen, title, &lv_font_montserrat_16, accent);
    lv_obj_align(label, LV_ALIGN_TOP_LEFT, 7, 5);

        const lv_color_t hint_color = lv_color_make(130, 140, 155);
        make_enter_icon(screen, 6, 116, hint_color);
                lv_obj_t *back = make_label(screen, "Volver", &lv_font_montserrat_10, hint_color);
        lv_obj_set_pos(back, 18, 115);

}

// --- Cielo de fondo de METEO ---------------------------------------------
// Dibujo por bloques LVGL (sin imágenes ni glifos Unicode), en una capa
// semitransparente detrás de los datos, en la esquina superior derecha.

static lv_obj_t *make_sky_block(lv_obj_t *parent, int x, int y, int w, int h,
                                lv_color_t color, lv_opa_t opa, int radius) {
    lv_obj_t *block = lv_obj_create(parent);
    lv_obj_remove_style_all(block);
    lv_obj_set_size(block, w, h);
    lv_obj_set_pos(block, x, y);
    lv_obj_set_style_bg_color(block, color, 0);
    lv_obj_set_style_bg_opa(block, opa, 0);
    lv_obj_set_style_radius(block, radius, 0);
    lv_obj_clear_flag(block, LV_OBJ_FLAG_CLICKABLE);
    return block;
}

static void draw_sky_sun(lv_obj_t *layer, int cx, int cy, int radius, lv_opa_t opa) {
    const lv_color_t sun = lv_color_hex(0xFFC857);
    make_sky_block(layer, cx - radius, cy - radius, radius * 2, radius * 2,
                   sun, opa, LV_RADIUS_CIRCLE);
    constexpr int RAY = 5;
    constexpr int GAP = 3;
    make_sky_block(layer, cx - 1, cy - radius - GAP - RAY, 2, RAY, sun, opa, 1);
    make_sky_block(layer, cx - 1, cy + radius + GAP, 2, RAY, sun, opa, 1);
    make_sky_block(layer, cx - radius - GAP - RAY, cy - 1, RAY, 2, sun, opa, 1);
    make_sky_block(layer, cx + radius + GAP, cy - 1, RAY, 2, sun, opa, 1);
    // Rayos diagonales escalonados.
    make_sky_block(layer, cx - radius - 4, cy - radius - 4, 3, 3, sun, opa, 1);
    make_sky_block(layer, cx + radius + 1, cy - radius - 4, 3, 3, sun, opa, 1);
    make_sky_block(layer, cx - radius - 4, cy + radius + 1, 3, 3, sun, opa, 1);
    make_sky_block(layer, cx + radius + 1, cy + radius + 1, 3, 3, sun, opa, 1);
}

static void draw_sky_cloud(lv_obj_t *layer, int x, int y, lv_color_t color, lv_opa_t opa) {
    // Base redondeada + dos bultos; x,y es la esquina superior izquierda
    // de una nube de unos 44x20 px.
    make_sky_block(layer, x + 4, y + 8, 36, 12, color, opa, 6);
    make_sky_block(layer, x + 8, y + 2, 18, 18, color, opa, LV_RADIUS_CIRCLE);
    make_sky_block(layer, x + 22, y, 16, 16, color, opa, LV_RADIUS_CIRCLE);
}

static void draw_weather_sky(weather_view_model::SkyCondition sky) {
    if (weather_sky_layer == nullptr) return;
    if (weather_sky_drawn && sky == weather_displayed_sky) return;
    weather_displayed_sky = sky;
    weather_sky_drawn = true;
    lv_obj_clean(weather_sky_layer);

    const lv_color_t cloud = lv_color_hex(0x8FA3B8);
    const lv_color_t cloud_dark = lv_color_hex(0x5E7186);
    using weather_view_model::SkyCondition;
    switch (sky) {
        case SkyCondition::Clear:
            draw_sky_sun(weather_sky_layer, 100, 42, 13, LV_OPA_50);
            break;
        case SkyCondition::PartlyCloudy:
            draw_sky_sun(weather_sky_layer, 88, 34, 9, LV_OPA_50);
            draw_sky_cloud(weather_sky_layer, 80, 44, cloud, LV_OPA_60);
            break;
        case SkyCondition::Cloudy:
            draw_sky_cloud(weather_sky_layer, 78, 36, cloud, LV_OPA_60);
            break;
        case SkyCondition::Fog:
            draw_sky_cloud(weather_sky_layer, 78, 30, cloud, LV_OPA_50);
            for (int i = 0; i < 3; ++i) {
                make_sky_block(weather_sky_layer, 84 + (i % 2) * 4, 54 + i * 6,
                               34, 2, cloud, LV_OPA_50, 1);
            }
            break;
        case SkyCondition::Rain:
            draw_sky_cloud(weather_sky_layer, 78, 30, cloud_dark, LV_OPA_70);
            for (int i = 0; i < 3; ++i) {
                const int drop_x = 88 + i * 12;
                make_sky_block(weather_sky_layer, drop_x, 54, 2, 5,
                               lv_color_hex(0x43B7FF), LV_OPA_80, 1);
                make_sky_block(weather_sky_layer, drop_x - 2, 60, 2, 5,
                               lv_color_hex(0x43B7FF), LV_OPA_80, 1);
            }
            break;
        case SkyCondition::Snow:
            draw_sky_cloud(weather_sky_layer, 78, 30, cloud, LV_OPA_60);
            for (int i = 0; i < 3; ++i) {
                const int flake_x = 88 + i * 12;
                make_sky_block(weather_sky_layer, flake_x, 56, 4, 4,
                               lv_color_hex(0xDFF4FF), LV_OPA_90, LV_RADIUS_CIRCLE);
                make_sky_block(weather_sky_layer, flake_x + 5, 64, 3, 3,
                               lv_color_hex(0xDFF4FF), LV_OPA_70, LV_RADIUS_CIRCLE);
            }
            break;
        case SkyCondition::Storm:
            draw_sky_cloud(weather_sky_layer, 78, 30, cloud_dark, LV_OPA_80);
            // Rayo escalonado bajo la nube.
            make_sky_block(weather_sky_layer, 100, 52, 5, 8,
                           lv_color_hex(0xFFD43B), LV_OPA_90, 1);
            make_sky_block(weather_sky_layer, 96, 59, 9, 4,
                           lv_color_hex(0xFFD43B), LV_OPA_90, 1);
            make_sky_block(weather_sky_layer, 94, 63, 5, 8,
                           lv_color_hex(0xFFD43B), LV_OPA_90, 1);
            break;
        case SkyCondition::Unknown:
            break;
    }
}

static void update_weather_chart(const weather_service::Snapshot &data) {
    if (weather_temperature_chart == nullptr || weather_temperature_series == nullptr) return;

    const weather_view_model::TemperatureRange range =
        weather_view_model::calculate_temperature_range(data.hourly_temperature,
                                                       data.has_data ? data.hourly_count : 0);
    lv_chart_set_range(weather_temperature_chart, LV_CHART_AXIS_PRIMARY_Y,
                       range.minimum_celsius, range.maximum_celsius);

    for (uint8_t index = 0; index < weather_service::HOURLY_COUNT; ++index) {
        const int32_t value = data.has_data && index < data.hourly_count
                                  ? data.hourly_temperature[index]
                                  : LV_CHART_POINT_NONE;
        lv_chart_set_value_by_id(weather_temperature_chart, weather_temperature_series,
                                  index, value);
    }
    lv_chart_refresh(weather_temperature_chart);

    if (data.has_data && range.has_values) {
        int16_t data_minimum = data.hourly_temperature[0];
        int16_t data_maximum = data.hourly_temperature[0];
        for (uint8_t index = 1; index < data.hourly_count; ++index) {
            if (data.hourly_temperature[index] < data_minimum) {
                data_minimum = data.hourly_temperature[index];
            }
            if (data.hourly_temperature[index] > data_maximum) {
                data_maximum = data.hourly_temperature[index];
            }
        }
        lv_label_set_text_fmt(weather_chart_min_label, "%dC",
                              static_cast<int>(data_minimum));
        lv_label_set_text_fmt(weather_chart_max_label, "%dC",
                              static_cast<int>(data_maximum));
    } else {
        lv_label_set_text(weather_chart_min_label, "--");
        lv_label_set_text(weather_chart_max_label, "--");
    }
}

static void update_weather_widgets() {
    const weather_service::Snapshot data = weather_service::get_snapshot();
    const bool stale = data.has_data && data.last_fetch_failed;
    const uint32_t age_minutes = data.updated_at_ms == 0
        ? UINT32_MAX
        : (millis() - data.updated_at_ms) / 60000UL;
    if (data.revision == weather_displayed_revision &&
        age_minutes == weather_displayed_age_minutes) return;
    weather_displayed_revision = data.revision;
    weather_displayed_age_minutes = age_minutes;

    update_weather_chart(data);
    draw_weather_sky(data.has_data
                         ? weather_view_model::sky_condition(data.weather_code)
                         : weather_view_model::SkyCondition::Unknown);

    // Datos antiguos tras un fallo: se atenúan para que no parezcan actuales.
    const lv_color_t temperature_color = stale
        ? lv_color_make(140, 148, 160) : lv_color_white();
    const lv_color_t accent_color = stale
        ? lv_color_make(90, 105, 120) : APPS[0].accent;
    lv_obj_set_style_text_color(weather_temperature_label, temperature_color, 0);
    lv_obj_set_style_text_color(weather_humidity_label, accent_color, 0);
    lv_obj_set_style_bg_color(weather_humidity_bar, accent_color, LV_PART_INDICATOR);
    lv_chart_set_series_color(weather_temperature_chart,
                              weather_temperature_series, accent_color);

    if (data.has_data) {
        char temperature[16];
        const int value = data.temperature_tenths;
        if (value < 0) {
            snprintf(temperature, sizeof(temperature), "-%d.%dC", (-value) / 10, (-value) % 10);
        } else {
            snprintf(temperature, sizeof(temperature), "%d.%dC", value / 10, value % 10);
        }
        lv_label_set_text(weather_temperature_label, temperature);
        lv_label_set_text(weather_condition_label,
                          weather_service::condition_text(data.weather_code));
        lv_label_set_text_fmt(weather_humidity_label, "%d%%", data.humidity);
        const int humidity = data.humidity < 0 ? 0 : (data.humidity > 100 ? 100 : data.humidity);
        lv_bar_set_value(weather_humidity_bar, humidity, LV_ANIM_OFF);
    } else {
        lv_label_set_text(weather_temperature_label, "--.-C");
        lv_label_set_text(weather_condition_label, data.message);
        lv_label_set_text(weather_humidity_label, "--%");
        lv_bar_set_value(weather_humidity_bar, 0, LV_ANIM_OFF);
    }

    if (stale) {
        lv_obj_set_style_text_color(weather_status_label,
                                    lv_color_hex(0xFFB84D), 0);
        lv_label_set_text(weather_status_label, "Sin conexion");
        if (age_minutes == UINT32_MAX) {
            lv_label_set_text(weather_chart_caption_label, "datos antiguos");
        } else if (age_minutes < 60) {
            lv_label_set_text_fmt(weather_chart_caption_label, "hace %lu min",
                                  static_cast<unsigned long>(age_minutes));
        } else {
            lv_label_set_text_fmt(weather_chart_caption_label, "hace %lu h",
                                  static_cast<unsigned long>(age_minutes / 60));
        }
    } else {
        lv_obj_set_style_text_color(weather_status_label,
                                    lv_color_make(130, 140, 155), 0);
        lv_label_set_text(weather_status_label, data.message);
        lv_label_set_text(weather_chart_caption_label, "6 h");
    }
    lv_obj_invalidate(weather_temperature_label);
    lv_obj_invalidate(weather_condition_label);
    lv_obj_invalidate(weather_humidity_label);
    lv_obj_invalidate(weather_status_label);
    lv_obj_invalidate(weather_temperature_chart);
}

static void build_weather_app(lv_obj_t *screen) {
    add_app_header(screen, "METEO", APPS[0].accent);

    // Capa del cielo de fondo, detrás del resto de widgets de la app.
    weather_sky_layer = lv_obj_create(screen);
    lv_obj_remove_style_all(weather_sky_layer);
    lv_obj_set_size(weather_sky_layer, 128, 128);
    lv_obj_set_pos(weather_sky_layer, 0, 0);
    lv_obj_clear_flag(weather_sky_layer, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(weather_sky_layer, LV_OBJ_FLAG_SCROLLABLE);
    weather_sky_drawn = false;

    weather_status_label = make_label(screen, "Conectando...", &lv_font_montserrat_10,
                                      lv_color_make(130, 140, 155));
    lv_obj_set_width(weather_status_label, 62);
    lv_obj_set_style_text_align(weather_status_label, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(weather_status_label, 58, 8);

    weather_temperature_label = make_label(screen, "--.-C", &lv_font_montserrat_24,
                                           lv_color_white());
    lv_obj_set_pos(weather_temperature_label, 7, 27);

    weather_condition_label = make_label(screen, "Esperando datos", &lv_font_montserrat_10,
                                         lv_color_make(170, 180, 195));
    lv_obj_set_width(weather_condition_label, 72);
    lv_label_set_long_mode(weather_condition_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(weather_condition_label, 8, 57);

    weather_humidity_label = make_label(screen, "--%", &lv_font_montserrat_16,
                                        APPS[0].accent);
    lv_obj_set_pos(weather_humidity_label, 90, 58);
    lv_obj_t *humidity_caption = make_label(screen, "HUM", &lv_font_montserrat_10,
                                            lv_color_make(130, 140, 155));
    lv_obj_set_pos(humidity_caption, 92, 77);

    weather_humidity_bar = lv_bar_create(screen);
    lv_obj_set_size(weather_humidity_bar, 38, 6);
    lv_obj_set_pos(weather_humidity_bar, 84, 90);
    lv_bar_set_range(weather_humidity_bar, 0, 100);
    lv_bar_set_value(weather_humidity_bar, 0, LV_ANIM_OFF);
    lv_obj_set_style_radius(weather_humidity_bar, 3, LV_PART_MAIN);
    lv_obj_set_style_radius(weather_humidity_bar, 3, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(weather_humidity_bar, lv_color_make(35, 42, 54), LV_PART_MAIN);
    lv_obj_set_style_bg_color(weather_humidity_bar, APPS[0].accent, LV_PART_INDICATOR);

    weather_temperature_chart = lv_chart_create(screen);
    lv_obj_set_size(weather_temperature_chart, 72, 18);
    lv_obj_set_pos(weather_temperature_chart, 8, 86);
    lv_chart_set_type(weather_temperature_chart, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(weather_temperature_chart, weather_service::HOURLY_COUNT);
    lv_chart_set_div_line_count(weather_temperature_chart, 2, 0);
    lv_obj_set_style_bg_opa(weather_temperature_chart, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(weather_temperature_chart, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(weather_temperature_chart, 0, LV_PART_MAIN);
    lv_obj_set_style_line_width(weather_temperature_chart, 2, LV_PART_ITEMS);
    lv_obj_set_style_size(weather_temperature_chart, 3, 3, LV_PART_INDICATOR);
    weather_temperature_series = lv_chart_add_series(
        weather_temperature_chart, APPS[0].accent, LV_CHART_AXIS_PRIMARY_Y);

    const lv_color_t caption_color = lv_color_make(130, 140, 155);
    weather_chart_min_label = make_label(screen, "--", &lv_font_montserrat_10, caption_color);
    lv_obj_set_pos(weather_chart_min_label, 8, 104);
    weather_chart_caption_label = make_label(screen, "6 h", &lv_font_montserrat_10, caption_color);
    lv_obj_set_width(weather_chart_caption_label, 44);
    lv_obj_set_style_text_align(weather_chart_caption_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(weather_chart_caption_label, 22, 104);
    weather_chart_max_label = make_label(screen, "--", &lv_font_montserrat_10, caption_color);
    lv_obj_set_width(weather_chart_max_label, 24);
    lv_obj_set_style_text_align(weather_chart_max_label, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(weather_chart_max_label, 56, 104);

    weather_displayed_revision = UINT32_MAX;
    weather_displayed_age_minutes = UINT32_MAX;
    update_weather_widgets();
    finalize_screen_state();
}

static void add_metric_bar(lv_obj_t *screen, const char *name, int y,
                           lv_color_t color, lv_obj_t **value_label_out,
                           lv_obj_t **bar_out) {
    lv_obj_t *label = make_label(screen, name, &lv_font_montserrat_12, lv_color_white());
    lv_obj_set_pos(label, 8, y);

    lv_obj_t *value_label = make_label(screen, "--%", &lv_font_montserrat_12, color);
    lv_obj_set_width(value_label, 36);
    lv_obj_set_style_text_align(value_label, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(value_label, 84, y);

    lv_obj_t *bar = lv_bar_create(screen);
    lv_obj_set_size(bar, 112, 7);
    lv_obj_set_pos(bar, 8, y + 15);
    lv_bar_set_range(bar, 0, 100);
    lv_bar_set_value(bar, 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(bar, lv_color_make(40, 45, 55), LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar, color, LV_PART_INDICATOR);
    *value_label_out = value_label;
    *bar_out = bar;
}

static void update_homelab_widgets() {
    const homelab_service::Snapshot data = homelab_service::get_snapshot();
    const bool stale = data.has_data && data.last_fetch_failed;
    const uint32_t age_minutes = data.updated_at_ms == 0
        ? UINT32_MAX
        : (millis() - data.updated_at_ms) / 60000UL;
    if (data.revision == homelab_displayed_revision &&
        age_minutes == homelab_displayed_age_minutes) return;
    homelab_displayed_revision = data.revision;
    homelab_displayed_age_minutes = age_minutes;

    const lv_color_t cpu_color = stale ? lv_color_make(90, 105, 100)
                                       : lv_color_make(70, 220, 130);
    const lv_color_t ram_color = stale ? lv_color_make(115, 105, 80)
                                       : lv_color_make(255, 190, 60);
    lv_obj_set_style_text_color(homelab_cpu_value, cpu_color, 0);
    lv_obj_set_style_bg_color(homelab_cpu_bar, cpu_color, LV_PART_INDICATOR);
    lv_obj_set_style_text_color(homelab_ram_value, ram_color, 0);
    lv_obj_set_style_bg_color(homelab_ram_bar, ram_color, LV_PART_INDICATOR);

    if (data.has_data) {
        lv_label_set_text_fmt(homelab_cpu_value, "%u%%", data.cpu_percent);
        lv_bar_set_value(homelab_cpu_bar, data.cpu_percent, LV_ANIM_OFF);
        lv_label_set_text_fmt(homelab_ram_value, "%u%%", data.ram_percent);
        lv_bar_set_value(homelab_ram_bar, data.ram_percent, LV_ANIM_OFF);
    } else {
        lv_label_set_text(homelab_cpu_value, "--%");
        lv_bar_set_value(homelab_cpu_bar, 0, LV_ANIM_OFF);
        lv_label_set_text(homelab_ram_value, "--%");
        lv_bar_set_value(homelab_ram_bar, 0, LV_ANIM_OFF);
    }

    for (uint8_t index = 0; index < homelab_service::MAX_SERVICES; ++index) {
        const bool visible = data.has_data && index < data.display_count;
        if (!visible) {
            lv_obj_add_flag(homelab_service_leds[index], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(homelab_service_labels[index], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_clear_flag(homelab_service_leds[index], LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(homelab_service_labels[index], LV_OBJ_FLAG_HIDDEN);
        const bool up = data.services[index].up;
        lv_obj_set_style_bg_color(
            homelab_service_leds[index],
            up ? lv_color_make(70, 220, 130) : lv_color_make(255, 80, 80), 0);
        lv_obj_set_style_text_color(
            homelab_service_labels[index],
            up ? lv_color_make(200, 210, 220) : lv_color_make(255, 120, 120), 0);
        lv_label_set_text(homelab_service_labels[index], data.services[index].name);
    }

    if (stale) {
        lv_obj_set_style_text_color(homelab_status_label,
                                    lv_color_hex(0xFFB84D), 0);
        if (age_minutes == UINT32_MAX) {
            lv_label_set_text(homelab_status_label, "Sin conexion");
        } else if (age_minutes < 60) {
            lv_label_set_text_fmt(homelab_status_label, "hace %lu min",
                                  static_cast<unsigned long>(age_minutes));
        } else {
            lv_label_set_text_fmt(homelab_status_label, "hace %lu h",
                                  static_cast<unsigned long>(age_minutes / 60));
        }
    } else if (data.has_data && data.service_count > 0) {
        const bool all_up = data.services_up >= data.service_count;
        lv_obj_set_style_text_color(
            homelab_status_label,
            all_up ? lv_color_make(70, 220, 130)
                   : lv_color_make(255, 80, 80),
            0);
        lv_label_set_text_fmt(homelab_status_label, "%u/%u UP",
                              data.services_up, data.service_count);
    } else {
        lv_obj_set_style_text_color(homelab_status_label,
                                    lv_color_make(130, 140, 155), 0);
        lv_label_set_text(homelab_status_label, data.message);
    }
}

static void build_homelab_app(lv_obj_t *screen) {
    add_app_header(screen, "HOMELAB", APPS[1].accent);

    homelab_status_label = make_label(screen, "Conectando...", &lv_font_montserrat_10,
                                      lv_color_make(130, 140, 155));
    lv_obj_set_width(homelab_status_label, 52);
    lv_obj_set_style_text_align(homelab_status_label, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(homelab_status_label, 68, 8);

    add_metric_bar(screen, "CPU", 26, lv_color_make(70, 220, 130),
                   &homelab_cpu_value, &homelab_cpu_bar);
    add_metric_bar(screen, "RAM", 50, lv_color_make(255, 190, 60),
                   &homelab_ram_value, &homelab_ram_bar);

    // Rejilla de servicios: 2 columnas x 3 filas, LED + nombre.
    for (uint8_t index = 0; index < homelab_service::MAX_SERVICES; ++index) {
        const int x = 8 + (index % 2) * 62;
        const int y = 78 + (index / 2) * 12;
        lv_obj_t *led = lv_obj_create(screen);
        lv_obj_remove_style_all(led);
        lv_obj_set_size(led, 7, 7);
        lv_obj_set_pos(led, x, y + 2);
        lv_obj_set_style_radius(led, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(led, lv_color_make(70, 220, 130), 0);
        lv_obj_set_style_bg_opa(led, LV_OPA_COVER, 0);
        lv_obj_add_flag(led, LV_OBJ_FLAG_HIDDEN);
        homelab_service_leds[index] = led;

        lv_obj_t *label = make_label(screen, "", &lv_font_montserrat_10,
                                     lv_color_make(200, 210, 220));
        lv_obj_set_width(label, 50);
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
        lv_obj_set_pos(label, x + 11, y);
        lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
        homelab_service_labels[index] = label;
    }

    homelab_displayed_revision = UINT32_MAX;
    homelab_displayed_age_minutes = UINT32_MAX;
    update_homelab_widgets();
    finalize_screen_state();
}

static void build_system_app(lv_obj_t *screen) {
    style_screen(screen);

    lv_obj_t *header = make_label(screen, "SISTEMA", &lv_font_montserrat_12,
                                  APPS[2].accent);
    lv_obj_set_pos(header, 7, 4);

        lv_obj_t *subtitle = make_label(screen, "TIMER", &lv_font_montserrat_10,
                                    lv_color_make(120, 132, 148));
    lv_obj_set_pos(subtitle, 58, 5);

        system_battery_label = make_label(screen, "--%", &lv_font_montserrat_10,
                                      lv_color_make(120, 132, 148));

    lv_obj_set_pos(system_battery_label, 58, 17);

        const lv_color_t hint_color = lv_color_make(130, 140, 155);

        make_enter_icon(screen, 82, 6, hint_color);
                lv_obj_t *back = make_label(screen, "Volver", &lv_font_montserrat_10, hint_color);
        lv_obj_set_pos(back, 94, 5);


    timer_gauge_arc = lv_arc_create(screen);
    lv_obj_set_size(timer_gauge_arc, 48, 48);
    lv_obj_set_pos(timer_gauge_arc, 6, 21);
    lv_arc_set_rotation(timer_gauge_arc, 135);
    lv_arc_set_bg_angles(timer_gauge_arc, 0, 270);
    lv_arc_set_range(timer_gauge_arc, 0, 4095);
    lv_obj_remove_style(timer_gauge_arc, nullptr, LV_PART_KNOB);
    lv_obj_set_style_arc_width(timer_gauge_arc, 5, LV_PART_MAIN);
    lv_obj_set_style_arc_width(timer_gauge_arc, 5, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(timer_gauge_arc, lv_color_hex(0x242B36), LV_PART_MAIN);
    lv_obj_set_style_arc_color(timer_gauge_arc, lv_color_hex(0xFFB020), LV_PART_INDICATOR);

    static constexpr int8_t tick_xy[][2] = {{7, 57}, {4, 33}, {28, 18}, {52, 33}, {49, 57}};
    for (const auto &point : tick_xy) {
        lv_obj_t *tick = lv_obj_create(screen);
        lv_obj_remove_style_all(tick);
        lv_obj_set_size(tick, 2, 3);
        lv_obj_set_pos(tick, point[0], point[1]);
        lv_obj_set_style_bg_color(tick, lv_color_hex(0x687386), 0);
        lv_obj_set_style_bg_opa(tick, LV_OPA_COVER, 0);
    }

    timer_voltage_label = make_label(screen, "0.00", &lv_font_montserrat_12, lv_color_white());
    lv_obj_set_pos(timer_voltage_label, 14, 38);
    lv_obj_t *v_unit = make_label(screen, "V", &lv_font_montserrat_10,
                                  lv_color_make(124, 135, 152));
    lv_obj_set_pos(v_unit, 40, 40);

    lv_obj_t *duration = make_label(screen, "DURATION", &lv_font_montserrat_10,
                                    lv_color_make(124, 135, 152));
    lv_obj_set_pos(duration, 65, 24);
    timer_minutes_label = make_label(screen, "25", &lv_font_montserrat_24,
                                     lv_color_hex(0xFFB020));
    lv_obj_set_pos(timer_minutes_label, 63, 34);
    lv_obj_t *min_unit = make_label(screen, "MIN", &lv_font_montserrat_10,
                                    lv_color_make(124, 135, 152));
    lv_obj_set_pos(min_unit, 101, 49);

    lv_obj_t *divider = lv_obj_create(screen);
    lv_obj_remove_style_all(divider);
    lv_obj_set_size(divider, 116, 1);
    lv_obj_set_pos(divider, 6, 72);
    lv_obj_set_style_bg_color(divider, lv_color_hex(0x202631), 0);
    lv_obj_set_style_bg_opa(divider, LV_OPA_COVER, 0);

    timer_countdown_label = make_label(screen, "25:00", &lv_font_montserrat_24,
                                       lv_color_hex(0xF5F7FA));
    lv_obj_set_pos(timer_countdown_label, 27, 76);

    timer_progress_bar = lv_bar_create(screen);
    lv_obj_set_size(timer_progress_bar, 116, 5);
    lv_obj_set_pos(timer_progress_bar, 6, 105);
    lv_bar_set_range(timer_progress_bar, 0, 100);
    lv_obj_set_style_radius(timer_progress_bar, 3, LV_PART_MAIN);
    lv_obj_set_style_radius(timer_progress_bar, 3, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(timer_progress_bar, lv_color_hex(0x242B36), LV_PART_MAIN);
    lv_obj_set_style_bg_color(timer_progress_bar, lv_color_hex(0xFFB020), LV_PART_INDICATOR);

    timer_status_label = make_label(screen, "READY", &lv_font_montserrat_10,
                                    lv_color_hex(0x60D394));
    lv_obj_set_pos(timer_status_label, 7, 115);

        const lv_color_t timer_hint_color = lv_color_make(124, 135, 152);
    make_chevron_icon(screen, 48, 116, timer_hint_color, false);
    lv_obj_t *k1_hint = make_label(screen, "Key1 Play", &lv_font_montserrat_10,
                                   timer_hint_color);
    lv_obj_set_pos(k1_hint, 55, 115);

    make_chevron_icon(screen, 92, 116, timer_hint_color, true);
    lv_obj_t *k2_hint = make_label(screen, "Key2 Reset", &lv_font_montserrat_10,
                                   timer_hint_color);
    lv_obj_set_pos(k2_hint, 99, 115);


        timer_update_widgets();
    timer_sample_analog();
    update_battery_labels();
    finalize_screen_state();
}


static void format_openai_usd(char *output, size_t output_size, float amount) {
    if (!std::isfinite(amount) || amount < 0.0f) {
        snprintf(output, output_size, "--.--");
        return;
    }

    const double rounded_cents = std::round(static_cast<double>(amount) * 100.0);
    if (rounded_cents > 4294967295.0) {
        snprintf(output, output_size, ">$42M");
        return;
    }

    const uint32_t total_cents = static_cast<uint32_t>(rounded_cents);
    snprintf(output, output_size, "$%lu.%02lu",
             static_cast<unsigned long>(total_cents / 100U),
             static_cast<unsigned long>(total_cents % 100U));
}

static void update_openai_widgets() {
    const openai_metrics::Snapshot data = openai_metrics::get_snapshot();
    if (data.revision == openai_displayed_revision) return;
    openai_displayed_revision = data.revision;

    if (data.loading) {
        lv_label_set_text(openai_status_label, "ACTUALIZANDO...");
        lv_obj_set_style_text_color(openai_status_label, lv_color_hex(0xFFB020), 0);
    } else if (data.has_data) {
        char balance_value[16];
        char spend_value[16];
        char deposit_value[16];
        char balance_text[18];
        char spend_text[36];
        format_openai_usd(balance_value, sizeof(balance_value), data.estimated_balance_usd);
        format_openai_usd(spend_value, sizeof(spend_value), data.period_spend_usd);
        format_openai_usd(deposit_value, sizeof(deposit_value), data.deposit_reference_usd);
        snprintf(balance_text, sizeof(balance_text), "%s*", balance_value);
        snprintf(spend_text, sizeof(spend_text), "%s / %s", spend_value, deposit_value);
        lv_label_set_text(openai_balance_label, balance_text);
        lv_label_set_text(openai_spend_label, spend_text);
        lv_label_set_text(openai_status_label,
                          data.stale ? data.message : "ESTIMACION DIARIA");
        lv_obj_set_style_text_color(openai_status_label,
                                     data.stale ? lv_color_hex(0xFFB020)
                                                : lv_color_hex(0x60D394), 0);
    } else {
        lv_label_set_text(openai_balance_label, "--.-- USD");
        lv_label_set_text(openai_spend_label, "-- / -- USD");
        lv_label_set_text(openai_status_label, data.message);
        lv_obj_set_style_text_color(openai_status_label, lv_color_hex(0xFF6B6B), 0);
    }
    lv_obj_invalidate(openai_balance_label);
    lv_obj_invalidate(openai_spend_label);
    lv_obj_invalidate(openai_status_label);
}

static void build_openai_app(lv_obj_t *screen) {
    add_app_header(screen, "OPENAI", APPS[3].accent);

    lv_obj_t *balance_title = make_label(screen, "SALDO ESTIMADO", &lv_font_montserrat_10,
                                         lv_color_make(150, 160, 175));
    lv_obj_set_pos(balance_title, 8, 29);

    openai_balance_label = make_label(screen, "--.-- USD", &lv_font_montserrat_20,
                                      lv_color_white());
    lv_obj_set_pos(openai_balance_label, 8, 42);

    lv_obj_t *spend_title = make_label(screen, "GASTO / INGRESO", &lv_font_montserrat_10,
                                       lv_color_make(150, 160, 175));
    lv_obj_set_pos(spend_title, 8, 72);

    openai_spend_label = make_label(screen, "-- / -- USD", &lv_font_montserrat_12,
                                    APPS[3].accent);
    lv_obj_set_pos(openai_spend_label, 8, 85);

    openai_status_label = make_label(screen, "Configura Admin key", &lv_font_montserrat_10,
                                     lv_color_make(255, 190, 80));
    lv_obj_set_pos(openai_status_label, 8, 101);

    openai_displayed_revision = UINT32_MAX;
    update_openai_widgets();
    finalize_screen_state();
}

static lv_obj_t *create_launcher_screen() {
    lv_obj_t *screen = lv_obj_create(nullptr);
    build_launcher(screen);
    return screen;
}

static lv_obj_t *create_app_screen() {
    lv_obj_t *screen = lv_obj_create(nullptr);
        switch (selected_app) {
        case 0: build_weather_app(screen); break;
        case 1: build_homelab_app(screen); break;
        case 2: build_system_app(screen); break;
                case 3: build_openai_app(screen); break;
        default: build_system_app(screen); break;
    }
    return screen;
}

static void load_animated(lv_obj_t *screen, lv_screen_load_anim_t animation) {
    // Sin animación, pero con borrado de la pantalla anterior. lv_screen_load()
    // no libera la pantalla anterior y agotaba la RAM tras varias navegaciones.
    (void)animation;
    interaction_locked_until = 0;
    lv_screen_load_anim(screen, LV_SCR_LOAD_ANIM_NONE, 0, 0, true);
}

static void navigate_launcher(int8_t direction) {
    selected_app = (selected_app + APP_COUNT + direction) % APP_COUNT;
    lv_screen_load_anim_t animation = direction > 0
        ? LV_SCR_LOAD_ANIM_MOVE_LEFT
        : LV_SCR_LOAD_ANIM_MOVE_RIGHT;
    load_animated(create_launcher_screen(), animation);
    Serial.printf("Launcher: %s\n", APPS[selected_app].name);
}

static void open_selected_app() {
    app_is_open = true;
    if (selected_app == 0) weather_service::refresh_if_due();
    if (selected_app == 1) homelab_service::refresh_if_due();
    if (selected_app == 3) openai_metrics::refresh_if_due();
    load_animated(create_app_screen(), LV_SCR_LOAD_ANIM_FADE_IN);
    timer_last_second_ms = millis();
    Serial.printf("App abierta: %s\n", APPS[selected_app].name);
}

static void return_to_launcher() {
    app_is_open = false;
    load_animated(create_launcher_screen(), LV_SCR_LOAD_ANIM_FADE_IN);
    Serial.println("Vuelta al launcher");
}

static void screen_wake() {
    if (!screen_on) {
        screen_on = true;
        display_panel_sleep(false);
        if (sleep_overlay) {
            lv_obj_add_flag(sleep_overlay, LV_OBJ_FLAG_HIDDEN);
        }
        lv_obj_invalidate(lv_screen_active());
        Serial.println("Pantalla ENCENDIDA");
    }
    last_activity_ms = millis();
}

static bool fetch_in_progress() {
    return weather_service::get_snapshot().loading ||
           openai_metrics::get_snapshot().loading ||
           homelab_service::get_snapshot().loading;
}

// Light sleep, no deep sleep: los botones están en GPIO8/9/10 y solo
// los GPIO0-5 (RTC, ocupados por la pantalla y el ADC) pueden despertar
// de deep sleep. De light sleep despierta cualquier GPIO y se conserva
// el estado (app abierta, datos, temporizador).
static void enter_light_sleep() {
    if (Serial) {
        // Con el USB conectado, el light sleep cortaría el monitor
        // serie y complicaría flashear; en batería sí entra.
        Serial.println("[SLEEP] USB conectado: sin light sleep");
        return;
    }

    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);

    const gpio_num_t wake_pins[] = {GPIO_NUM_8, GPIO_NUM_9, GPIO_NUM_10};
    for (gpio_num_t pin : wake_pins) {
        gpio_set_direction(pin, GPIO_MODE_INPUT);
        gpio_set_pull_mode(pin, GPIO_PULLUP_ONLY);
        gpio_wakeup_enable(pin, GPIO_INTR_LOW_LEVEL);
    }
    esp_sleep_enable_gpio_wakeup();

    Serial.println("[SLEEP] Light sleep; despierta con cualquier boton");
    Serial.flush();
    esp_light_sleep_start();

    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
    for (gpio_num_t pin : wake_pins) {
        gpio_wakeup_disable(pin);
    }
    buttons_init();
    Serial.printf("[SLEEP] Despierto, causa %d\n",
                  static_cast<int>(esp_sleep_get_wakeup_cause()));
}

static void screen_sleep() {
    if (!screen_on) return;
    screen_on = false;
    if (sleep_overlay) {
        lv_obj_move_foreground(sleep_overlay);
        lv_obj_clear_flag(sleep_overlay, LV_OBJ_FLAG_HIDDEN);
    }
    // Pintar el overlay negro antes de dormir el panel: sin pin BLK la
    // retroiluminación sigue encendida y el negro es lo que la tapa.
    lv_timer_handler();
    display_panel_sleep(true);
    Serial.println("Pantalla APAGADA (inactividad)");
    enter_light_sleep();
}

static bool interaction_is_locked() {
    return static_cast<int32_t>(millis() - interaction_locked_until) < 0;
}

void setup() {
    Serial.begin(115200);
    delay(1500);
        Serial.println("=== Fase 3: launcher LVGL ===");
    weather_service::log_configuration();

    buttons_init();
    analogReadResolution(12);
        analogSetPinAttenuation(TIMER_ANALOG_PIN, ADC_11db);
        analogSetPinAttenuation(BATTERY_ADC_PIN, ADC_11db);
        for (size_t i = 0; i < sizeof(BATTERY_PROBE_PINS) / sizeof(BATTERY_PROBE_PINS[0]); ++i) {
            analogSetPinAttenuation(BATTERY_PROBE_PINS[i], ADC_11db);
        }
        timer_filtered_adc = analogRead(TIMER_ANALOG_PIN);



        display_driver_init();
    build_launcher(lv_screen_active());

    last_activity_ms = millis();
    timer_last_second_ms = last_activity_ms;
    sample_battery_if_due(last_activity_ms);

    Serial.println("KEY1/KEY2 navegan; BOOT abre la app");
}

void loop() {
    buttons_update();

    const bool p_key1 = button_was_pressed(ButtonId::KEY1);
    const bool p_key2 = button_was_pressed(ButtonId::KEY2);
    const bool p_boot = button_was_pressed(ButtonId::BOOT);
    const bool any_press = p_key1 || p_key2 || p_boot;

    if (any_press) {
        const bool was_off = !screen_on;
        screen_wake();

                // Primera pulsacion tras sleep: solo despertar.
        if (was_off) {
            lv_timer_handler();
            delay(5);
            return;
        }

        // Ignorar entradas durante transicion para no acumular pantallas LVGL.
                if (!interaction_is_locked()) {
            if (app_is_open) {
                if (selected_app == 2) {
                    if (p_key1) {
                        if (!timer_remaining_seconds) {
                            timer_remaining_seconds = static_cast<uint32_t>(timer_focus_minutes) * 60;
                        }
                        timer_running = !timer_running;
                        timer_last_second_ms = millis();
                        timer_set_status(timer_running ? "RUN" : "PAUSE",
                                         timer_running ? lv_color_hex(0xFFB020)
                                                      : lv_color_hex(0xFF6B6B));
                    }
                    if (p_key2) {
                        timer_running = false;
                        timer_remaining_seconds = static_cast<uint32_t>(timer_focus_minutes) * 60;
                        timer_update_widgets();
                        timer_set_status("READY", lv_color_hex(0x60D394));
                    }
                }

                if (p_boot) {
                    return_to_launcher();
                }
            } else if (p_key1) {
                navigate_launcher(-1);
            } else if (p_key2) {
                navigate_launcher(1);
            } else if (p_boot) {
                open_selected_app();
            }
        }
    }

        const uint32_t now = millis();
                weather_service::refresh_if_due();
        if (app_is_open && selected_app == 1) homelab_service::refresh_if_due();
        openai_metrics::refresh_if_due();
        if (app_is_open && selected_app == 0) {
            update_weather_widgets();
        }
        if (app_is_open && selected_app == 1) {
            update_homelab_widgets();
        }
        if (app_is_open && selected_app == 3) {
            update_openai_widgets();
        }
        if (app_is_open && selected_app == 2) {
        if (now - timer_last_sample_ms >= TIMER_SAMPLE_MS) {
            timer_last_sample_ms = now;
            timer_sample_analog();
        }
        timer_tick(now);
    }

        sample_battery_if_due(now);

    // Apagado por inactividad. No dormir con el temporizador en marcha
    // (la cuenta atrás y el DONE deben seguir) ni a mitad de una
    // consulta WiFi; en esos casos se reintenta en el siguiente loop.
    if (screen_on && !timer_running && !fetch_in_progress() &&
        now - last_activity_ms > SCREEN_TIMEOUT_MS) {
        screen_sleep();
    }

    lv_timer_handler();
    delay(5);
}
#endif