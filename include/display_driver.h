/**
 * display_driver.h - Puente entre Adafruit_ST7735 y LVGL v9
 *
 * Pinout confirmado en Fase 0 (Spotpear ESP32-C3 1.44" ST7735):
 *   CLK  = GPIO3   (SPI)
 *   MOSI = GPIO4   (SPI, MISO no conectado)
 *   DC   = GPIO0
 *   CS   = GPIO2
 *   RST  = GPIO5
 *
 * Usamos hardware SPI (no software SPI) porque la comunidad reportó
 * ~30x más velocidad: 470ms vs 16000ms en fillScreen().
 */

#pragma once

#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <SPI.h>
#include <lvgl.h>

// --- Pines confirmados ---
#define TFT_CLK  3
#define TFT_MOSI 4
#define TFT_DC   0
#define TFT_CS   2
#define TFT_RST  5

#define SCREEN_W 128
#define SCREEN_H 128

// Buffer de dibujo de LVGL. Con 16-bit color, una pantalla completa de
// 128x128 ocuparía 32KB; usamos 1/4 de pantalla (32 líneas) para no
// arriesgar con los 320KB de RAM totales del chip, ya repartidos con
// WiFi/buffers del sistema más adelante.
#define LVGL_BUF_LINES 32

static Adafruit_ST7735 tft(&SPI, TFT_CS, TFT_DC, TFT_RST);

static lv_display_t *lvgl_display = nullptr;
static lv_color_t lvgl_draw_buf[SCREEN_W * LVGL_BUF_LINES];

// --- Callback de "flush": LVGL nos da un área + píxeles, los mandamos al TFT ---
static void display_flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map) {
    uint32_t w = lv_area_get_width(area);
    uint32_t h = lv_area_get_height(area);

    tft.startWrite();
    tft.setAddrWindow(area->x1, area->y1, w, h);
    // px_map ya viene en formato RGB565 porque LV_COLOR_DEPTH=16
    tft.writePixels((uint16_t *)px_map, w * h, true, false);
    tft.endWrite();

    // Avisamos a LVGL que ya hemos terminado de pintar este bloque
    lv_display_flush_ready(disp);
}

// --- Sleep del controlador ST7735S (SLPIN/SLPOUT) ---
// Apaga oscilador y bomba de carga del panel; la retroiluminación de
// esta placa va fija a 3,3 V sin pin BLK, así que seguirá consumiendo
// y puede verse un leve resplandor. Al despertar hay que esperar a que
// la bomba de carga se estabilice antes de repintar.
inline void display_panel_sleep(bool sleep) {
    tft.enableSleep(sleep);
    if (!sleep) {
        delay(120);
    }
}

// --- Inicialización completa: TFT físico + registro en LVGL ---
inline void display_driver_init() {
    SPI.begin(TFT_CLK, -1, TFT_MOSI, TFT_CS);
    // 1) Inicializar el panel físico ST7735S (variante con tab "verde" 1.44")
    tft.initR(INITR_144GREENTAB);
    tft.setRotation(2); // ajustar si la imagen sale invertida/rotada
    tft.fillScreen(ST77XX_BLACK);

    // 2) Inicializar LVGL y registrar nuestro display
    lv_init();

    // LVGL v9 necesita saber cómo medir el tiempo transcurrido (para
    // animaciones, timers, etc.). En Arduino usamos millis().
    lv_tick_set_cb(millis);

    lvgl_display = lv_display_create(SCREEN_W, SCREEN_H);
    lv_display_set_flush_cb(lvgl_display, display_flush_cb);
    lv_display_set_buffers(
        lvgl_display,
        lvgl_draw_buf,
        nullptr,                 // sin segundo buffer (no double-buffering)
        sizeof(lvgl_draw_buf),
        LV_DISPLAY_RENDER_MODE_PARTIAL
    );
}