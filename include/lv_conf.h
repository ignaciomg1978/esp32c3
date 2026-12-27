/**
 * lv_conf.h - Configuración de LVGL para el llavero ESP32-C3 + ST7735 128x128
 *
 * IMPORTANTE: esta placa NO tiene PSRAM real (confirmado en Fase 1: 320KB RAM).
 * Usamos memoria interna estándar (malloc) para evitar el crash típico de
 * lv_tlsf_create()/lv_mem_init() que aparece cuando LVGL espera PSRAM y no la
 * encuentra, o cuando el modo de PSRAM configurado no coincide con el hardware.
 */

#ifndef LV_CONF_H
#define LV_CONF_H

#include <stdint.h>

/*-------------------
 * Color settings
 *-----------------*/
#define LV_COLOR_DEPTH 16

/*-------------------
 * Memory settings
 *-----------------*/
/* Usar el allocator estándar de C (malloc/free) en RAM interna.
   Nada de PSRAM: evita el problema documentado en ESP32 + LVGL. */
#define LV_MEM_CUSTOM 1
#define LV_MEM_CUSTOM_INCLUDE <stdlib.h>
#define LV_MEM_CUSTOM_ALLOC   malloc
#define LV_MEM_CUSTOM_FREE    free
#define LV_MEM_CUSTOM_REALLOC realloc

/*-------------------
 * CPU / draw acceleration
 *-----------------*/
/* IMPORTANTE: en ESP32-C3 (RISC-V) hay que forzar el renderizado por
   software puro. Si se deja en "auto", LVGL puede detectar mal la
   arquitectura e intentar compilar rutinas ARM Helium/Neon (ficheros
   .S en ensamblador ARM), que el ensamblador RISC-V no puede procesar
   y produce errores crípticos de "unrecognized opcode" en archivos
   que ni siquiera son los .S (p.ej. machine/_default_types.h). */
#define LV_USE_DRAW_SW 1
#define LV_DRAW_SW_ASM LV_DRAW_SW_ASM_NONE

/*-------------------
 * HAL settings
 *-----------------*/
#define LV_DEF_REFR_PERIOD 33   /* ~30 FPS, suficiente para 128x128 y ahorra CPU */
#define LV_DPI_DEF 130

/*-------------------
 * Operating System
 *-----------------*/
#define LV_USE_OS LV_OS_NONE   /* sin RTOS, loop() simple de Arduino */

/*-------------------
 * Feature configuration
 *-----------------*/

/* Gráficos que vamos a usar en las apps (meteo, monitor homelab) */
#define LV_USE_CHART     1   /* lv_chart: líneas/área para temperatura, CPU/RAM */
#define LV_USE_ARC       1   /* lv_arc: gauge circular para humedad */
#define LV_USE_BAR       1   /* lv_bar: barras de progreso */
#define LV_USE_LED       1   /* lv_led: indicadores Up/Down de contenedores */
#define LV_USE_LABEL     1
#define LV_USE_IMG       1
#define LV_USE_LINE      1
#define LV_USE_TABLE     0   /* no la necesitamos, ahorra flash */

/* Navegación tipo "menú" entre apps */
#define LV_USE_TILEVIEW  1

/* Animaciones suaves entre pantallas */
#define LV_USE_ANIMIMG   0

/* Fuentes: solo las que vamos a usar, para ahorrar flash */
#define LV_FONT_MONTSERRAT_8  0
#define LV_FONT_MONTSERRAT_10 1
#define LV_FONT_MONTSERRAT_12 1

#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_24 1   /* para temperatura grande */
#define LV_FONT_DEFAULT &lv_font_montserrat_14

/* Logging: útil mientras depuramos, lo bajamos luego */
#define LV_USE_LOG 1
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF 1

/* Widgets de demo de LVGL: los desactivamos, no los necesitamos y ahorran flash */
#define LV_USE_DEMO_WIDGETS 0
#define LV_USE_DEMO_BENCHMARK 0

/* Snprintf estándar de C (Arduino lo tiene) */
#define LV_SPRINTF_CUSTOM 0
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_BUILTIN

#endif /* LV_CONF_H */