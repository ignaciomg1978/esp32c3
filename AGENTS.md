# AGENTS.md

## Proyecto
Firmware para un **ESP32-C3** con pantalla TFT **ST7735S** por SPI, desarrollado con PlatformIO y Arduino sobre VSCode. Incluye scripts Python auxiliares que no forman parte del firmware.

- Arquitectura: RISC-V, single-core; no asumir Xtensa ni portar ensamblador Xtensa/ARM.
- Gráficos: Adafruit GFX / LVGL.
- Build: PlatformIO.

## Comandos
- `pio run` — compilar
- `pio run -t upload` — compilar y flashear
- `pio device monitor` — monitor serie
- `pio run -t clean` — limpiar build
- `pio test` — tests, si existe `/test`
- `pio check` — análisis estático

## Estructura
- `src/` — firmware C++
- `include/` — cabeceras
- `lib/` — librerías locales
- `scripts/` — tooling Python
- `platformio.ini` — configuración de PlatformIO

## Convenciones
- C/C++: `snake_case` en funciones y variables, `PascalCase` en clases y structs, `UPPER_CASE` en constantes.
- Preferir `constexpr` a `#define` cuando sea posible.
- Evitar asignación dinámica en el loop principal.
- Separar el driver SPI/ST7735S de la UI y la lógica de negocio.
- Python: PEP8; preferir stdlib o dependencias ligeras.
- No añadir dependencias sin justificarlas frente a LVGL/Adafruit GFX.
- No modificar `platformio.ini` sin indicarlo explícitamente en la respuesta.

## Temas resueltos — no reabrir
- Pantalla blanca al iniciar: se corrigió el orden de inicialización SPI y los pines CS/DC/RST; no es un fallo del driver.
- El buffering del monitor serie de PlatformIO es normal, no un bug del firmware.

## Respuestas del agente
- Ser breve y accionable; ampliar solo si se solicita.
- No repetir código visible ni pegar ficheros completos por cambios acotados.
- Resumir logs largos y citar solo los errores relevantes.
- Referenciar código por ruta y línea cuando sea posible.
- No explicar conceptos asumidos ni generar boilerplate extenso sin confirmar el alcance.

