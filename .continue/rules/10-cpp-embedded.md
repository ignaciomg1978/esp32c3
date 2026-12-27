---
name: C/C++ embebido (ESP32-C3)
globs: "**/*.{cpp,h,hpp,ino}"
alwaysApply: false
description: Convenciones de código para el firmware C/C++ del ESP32-C3
---

- ESP32-C3 RISC-V single-core: no usar ensamblador Xtensa/ARM.
- Usar `snake_case` en funciones y variables, `PascalCase` en tipos y `UPPER_CASE` en constantes; preferir `constexpr` a `#define`.
- Evitar `new`/`malloc` en el loop principal.
- Mantener SPI/ST7735S separado de la UI (LVGL) y la lógica de negocio.
