/**
 * buttons.h - Lectura de los 3 botones físicos con antirrebote (debounce)
 *
 * Pinout confirmado:
 *   BOOT = GPIO9   (también usado por el bootloader, pero usable tras arrancar)
 *   KEY1 = GPIO8
 *   KEY2 = GPIO10
 *
 * Los 3 son pull-up, activos en bajo (presionado = LOW).
 *
 * Uso típico en el launcher (Fase 3):
 *   KEY1 -> app anterior
 *   KEY2 -> app siguiente
 *   BOOT -> seleccionar / acción
 */

#pragma once

#include <Arduino.h>

#define PIN_BOOT 9
#define PIN_KEY1 8
#define PIN_KEY2 10

#define DEBOUNCE_MS 30

enum class ButtonId : uint8_t {
    BOOT = 0,
    KEY1 = 1,
    KEY2 = 2,
    COUNT = 3
};

struct ButtonState {
    uint8_t pin;
    bool lastRawState   = true;  // true = no presionado (pull-up)
    bool stableState    = true;
    unsigned long lastChangeMs = 0;
    bool pressedEdge     = false; // flag: hubo flanco de "se acaba de pulsar" desde la última lectura

    ButtonState(uint8_t p) : pin(p) {}
};

static ButtonState g_buttons[3] = {
    ButtonState(PIN_BOOT), ButtonState(PIN_KEY1), ButtonState(PIN_KEY2)
};

inline void buttons_init() {
    pinMode(PIN_BOOT, INPUT_PULLUP);
    pinMode(PIN_KEY1, INPUT_PULLUP);
    pinMode(PIN_KEY2, INPUT_PULLUP);
}

/** Llamar en cada loop(). Actualiza el estado estable de cada botón. */
inline void buttons_update() {
    unsigned long now = millis();
    for (auto &b : g_buttons) {
        bool raw = digitalRead(b.pin); // HIGH = suelto, LOW = pulsado

        if (raw != b.lastRawState) {
            b.lastChangeMs = now;
            b.lastRawState = raw;
        }

        if ((now - b.lastChangeMs) > DEBOUNCE_MS) {
            if (b.stableState != raw) {
                bool wasPressed = (b.stableState == LOW);
                bool isPressed  = (raw == LOW);
                b.stableState = raw;

                if (!wasPressed && isPressed) {
                    b.pressedEdge = true; // flanco de pulsación detectado
                }
            }
        }
    }
}

/** true si el botón está pulsado AHORA (nivel, no flanco) */
inline bool button_is_pressed(ButtonId id) {
    return g_buttons[(uint8_t)id].stableState == LOW;
}

/**
 * true una sola vez justo después de pulsar (flanco de bajada).
 * Consume el evento: la siguiente llamada devolverá false hasta la próxima pulsación.
 */
inline bool button_was_pressed(ButtonId id) {
    auto &b = g_buttons[(uint8_t)id];
    if (b.pressedEdge) {
        b.pressedEdge = false;
        return true;
    }
    return false;
}