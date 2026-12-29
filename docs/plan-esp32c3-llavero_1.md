# Plan de proyecto — ESP32-C3 Llavero Inteligente (Spotpear Mini TV)

> Última actualización: 21 noviembre 2026 (Fase 4 implementada y probada por serie; queda revisar visualmente la pantalla; fases 3 y 5 requieren hardware/servidor)

## 1. Resumen del hardware

| Componente | Detalle |
|---|---|
| Placa | Spotpear ESP32-C3 Desktop Trinket / Mini TV Portable Pendant |
| Chip | ESP32-C3 (RISC-V, single-core, WiFi) |
| Flash | W25Q128, 16MB |
| Pantalla | ST7735S, 128×128 px, SPI |
| Batería | LiPo, carga vía PL4054 |
| Conector PC | micro-USB |

### Pinout confirmado

| Función | Pin |
|---|---|
| SPI CLK | GPIO3 |
| SPI MOSI | GPIO4 (MISO no conectado) |
| SPI DC | GPIO0 |
| SPI CS | GPIO2 |
| Reset pantalla | GPIO5 |
| Botón BOOT | GPIO9 (pull-up, activo en bajo) |
| Botón KEY1 | GPIO8 (pull-up, activo en bajo) |
| Botón KEY2 | GPIO10 (pull-up, activo en bajo) |
| LED rojo | GPIO11 |

### Recursos de referencia

- Firmware original Spotpear (Arduino + TFT_eSPI): https://github.com/Spotpear/ESP32C3_1.44inch
- Wiki oficial del fabricante: https://spotpear.com/wiki/ESP32-C3-desktop-trinket-Mini-TV-Portable-Pendant-LVGL-1.44inch-LCD-ST7735.html
- Nota de la comunidad: TFT_eSPI da problemas en este módulo; mejor usar **Adafruit GFX + Adafruit ST7735/ST7789**

## 2. Decisiones de diseño tomadas

- [x] **Stack**: PlatformIO + Arduino C++ (no MicroPython, por límite de RAM en ESP32-C3 con LVGL)
- [x] **Librería de pantalla**: Adafruit GFX + Adafruit ST7735/ST7789 (no TFT_eSPI)
- [x] **GUI**: LVGL, con gráficos nativos (`lv_chart`, `lv_arc`, `lv_bar`, `lv_led`) para todas las apps
- [x] **Arquitectura**: launcher con varias pantallas (apps), navegación con KEY1 (anterior) / KEY2 (siguiente) / BOOT (seleccionar)
- [x] **Reescribir desde cero**, no reutilizar el firmware de fábrica como base
- [ ] Definir API/origen de datos para el monitor de homelab (pendiente: ¿REST propio, Prometheus, otro?)
- [x] Definir origen para la pantalla OpenAI: conexión directa desde el ESP32-C3 a la API de organización; saldo estimado a partir del último ingreso manual (normalmente $10) menos costes posteriores; no equivale al `API credit balance` exacto de Billing.

## 3. Fases del proyecto

### Fase 0 — Montaje físico ✅ COMPLETADO
- [x] Verificar conexión del flex de pantalla
- [x] Conectar batería LiPo
- [x] Montar carcasa, marco y anillas de llavero
- [x] Conectar al PC por micro-USB

### Fase 1 — Entorno de desarrollo ✅ COMPLETADO
- [x] Instalar PlatformIO (extensión VS Code 1.126 en Windows 11)
- [x] Crear proyecto `esp32c3-llavero`, board `esp32-c3-devkitm-1`, framework Arduino
- [x] Verificar puerto serie: **COM5** (VID_303A&PID_1001, USB-Serial-JTAG nativo Espressif)
- [x] Subir sketch mínimo de prueba (LED en GPIO11 + mensajes por Serial) — **funciona correctamente**
- [x] Instalar librerías: Adafruit GFX, Adafruit ST7735/ST7789 y LVGL

**Hardware real confirmado por build de PlatformIO**: ESP32-C3 (QFN32) rev v0.4, 160MHz, **320KB RAM, 4MB Flash**, WiFi+BLE. *(Nota: las reseñas de compradores mencionaban PSRAM de 16MB en algunas unidades; esta unidad concreta NO reporta PSRAM en el build — usamos `qio_qspi` por precaución pero puede no ser necesario. Revisar si da problemas más adelante.)*

#### Troubleshooting USB resuelto (27 junio 2026)
- El firmware de fábrica original **no inicializaba el USB-CDC correctamente** en uso normal → no aparecía ningún puerto COM con el firmware de fábrica puesto
- En modo BOOT (bootloader de ROM), el USB sí era estable → confirmó que era un problema de firmware, no de cable/hardware/driver
- **Secuencia correcta para modo descarga**: mantener BOOT pulsado → pulsar y soltar RESET (con BOOT aún pulsado) → esperar 1-2s → soltar BOOT
- Tras flashear nuestro propio firmware, el USB-CDC funciona con normalidad en uso diario (no hace falta modo BOOT salvo para volver a flashear)
- Al pulsar RESET con el monitor abierto, es **normal** ver `Disconnected (ClearCommError...)` seguido de reconexión automática — no es un fallo
- **Usar el terminal "PlatformIO Core CLI"** (o `pio device monitor` desde ahí) en vez de depender solo de la terminal de tareas integrada de VS Code, que a veces no refresca la salida en streaming hasta que se cierra con Ctrl+C
- `platformio.exe` no está en el PATH del sistema; solo disponible vía el entorno de la extensión (`C:\Users\ignac\.platformio\penv\Scripts\platformio.exe`) o el terminal "PlatformIO Core CLI" que lo añade automáticamente

#### `platformio.ini` final de esta fase
```ini platformio.ini
[env:esp32-c3-llavero]
platform = espressif32
board = esp32-c3-devkitm-1
framework = arduino
board_build.flash_mode = qio
board_build.psram_type = qio_qspi
board_build.arduino.memory_type = qio_qspi
monitor_speed = 115200
build_flags =
    -DARDUINO_USB_MODE=1
    -DARDUINO_USB_CDC_ON_BOOT=1
```

### Fase 2 — Driver de pantalla + botones ✅ COMPLETADO Y VERIFICADO
- [x] Investigar y validar API de LVGL v9 + Adafruit ST7735/GFX (constructores, `writePixels`, `lv_display_*`)
- [x] Escribir `platformio.ini` con librerías (Adafruit GFX, Adafruit ST7735/ST7789, LVGL v9.2.2)
- [x] Escribir `lv_conf.h` (memoria interna, sin PSRAM, gráficos habilitados: chart/arc/bar/led)
- [x] Escribir `display_driver.h` (puente Adafruit_ST7735 ↔ LVGL v9 vía flush callback, con `SPI.begin()` correcto)
- [x] Escribir `buttons.h` (debounce de BOOT/KEY1/KEY2, detección de flanco de pulsación)
- [x] **Resuelto bug de compilación LVGL+RISC-V** (ver troubleshooting abajo)
- [x] **Resuelto bug de pantalla en blanco** (ver troubleshooting abajo)
- [x] **VERIFICADO visualmente**: título "Llavero ESP32-C3", texto de estado, gráfico de líneas naranja, todo visible correctamente
- [x] **VERIFICADO**: los 3 botones (KEY1/KEY2/BOOT) responden con cambio de color de fondo y texto de estado actualizado
- [x] Rotación (`setRotation(2)`) correcta, no hace falta ajuste adicional

#### 🔧 Troubleshooting mayor de esta fase — Bug de compilación LVGL + RISC-V
**Síntoma**: error de compilación `unrecognized opcode` en cientos de líneas de `_default_types.h`/`stdint.h`, apuntando siempre a un fichero `lv_blend_helium.S.o` o `lv_blend_neon.S.o`.

**Causa real**: LVGL incluye ficheros `.S` (ensamblador) con rutinas SIMD específicas de ARM (carpetas `draw/sw/blend/helium/` y `draw/sw/blend/neon/`). El sistema de build de la librería para PlatformIO **no las excluye automáticamente en RISC-V** (probado en LVGL 9.2.2 y 9.5.0, mismo bug en ambas versiones). El ensamblador `riscv32-esp-elf` intenta procesar sintaxis ARM y falla de forma críptica.

**Solución que funcionó**: script Python (`extra_scripts` en `platformio.ini`) que **borra físicamente** (no renombra — el renombrado no bastó, PlatformIO los seguía encontrando) las carpetas `helium/` y `neon/` de la librería LVGL ya descargada en `.pio/libdeps/<env>/lvgl/...`, ejecutado como paso `pre:` antes de cada build. Ver fichero `strip_lvgl_arm_asm.py` en la raíz del proyecto.

**Importante para el futuro**: si se borra `.pio` por completo o se actualiza la versión de LVGL, el script se reejecuta solo en el siguiente build y vuelve a limpiar esas carpetas — no requiere intervención manual repetida.

#### 🔧 Troubleshooting mayor de esta fase — Pantalla en blanco persistente
**Síntoma**: el código compilaba y ejecutaba sin crashear (LED parpadeando con normalidad, logs por Serial correctos tras solucionar también un problema de timing del monitor), pero la pantalla física se quedaba completamente en blanco incluso tras `tft.fillScreen(ST77XX_RED)`.

**Pistas falsas investigadas y descartadas**: backlight sin alimentar (descartado, esta placa no tiene pin BLK separado, va a 3.3V fijo), offset de columna/fila incorrecto (descartado, `INITR_144GREENTAB` ya aplica `_colstart=2, _rowstart=3` internamente en la librería Adafruit).

**Causa real**: faltaba **`SPI.begin(CLK, MISO, MOSI, CS)` explícito** antes de `tft.initR()`. El objeto `SPI` global de ESP32 no adopta automáticamente los pines pasados al constructor de `Adafruit_ST7735` — sin esa llamada explícita, el bus SPI arranca con los pines por defecto de la placa genérica `esp32-c3-devkitm-1`, que no son los que están físicamente cableados al panel de este módulo. El código se ejecuta sin errores porque el SPI "funciona", solo que escribe en pines que no van a ningún sitio útil.

**Fix aplicado**:
```cpp include/display_driver.h
SPI.begin(TFT_CLK, -1, TFT_MOSI, TFT_CS);  // MISO no conectado, -1
// ...DESPUÉS de esto:
tft.initR(INITR_144GREENTAB);
```
**Aplicado y verificado**: el mismo fix ya está incluido dentro de `display_driver_init()` en `display_driver.h`, antes de `tft.initR()`.

#### Decisiones técnicas de esta fase
- **NO se usa `Adafruit_LvGL_Glue`**: esa librería está pensada para LVGL v8.x y está descontinuada para v9.x. Integración manual vía flush callback.
- **`lv_conf.h` fuerza memoria interna** (sin PSRAM) y renderizado por software puro (`LV_DRAW_SW_ASM_NONE`), aunque el problema real de compilación resultó ser el de los ficheros `.S` de arquitectura incorrecta, no solo la configuración del `#define`.
- **Buffer de LVGL parcial** (32 de 128 líneas) para no comprometer los 320KB de RAM totales del chip.
- Gráficos habilitados desde ya en `lv_conf.h`: `lv_chart`, `lv_arc`, `lv_bar`, `lv_led`.

#### Ficheros del proyecto al finalizar esta fase
```text docs/plan-esp32c3-llavero_1.md
platformio.ini               (con lib_deps + extra_scripts)
strip_lvgl_arm_asm.py        (raíz del proyecto, junto a platformio.ini)
include/lv_conf.h
include/display_driver.h     (con SPI.begin() y puente LVGL v9)
include/buttons.h            (debounce y detección de flancos)
src/main.cpp                 (launcher LVGL y pantallas iniciales de las apps)
```

### Fase 3 — Launcher / menú principal + temporizador analógico 🟡 EN CURSO
- [x] Crear launcher LVGL con tres herramientas: METEO, HOMELAB y SISTEMA
- [x] Navegación entre herramientas con KEY1 (anterior) y KEY2 (siguiente)
- [x] Apertura de la herramienta seleccionada con BOOT
- [x] Indicador visual de herramienta activa (posición, tarjeta y dots)
- [x] Transiciones animadas simples entre pantallas
- [x] Crear pantallas provisionales para las tres herramientas
- [x] Implementar temporizador de inactividad de 15 segundos y despertar con cualquier botón
- [x] Integrar pantalla de temporizador analógico con arco, barra de progreso y estados RUN/PAUSE/READY/DONE
- [x] Habilitar `LV_FONT_MONTSERRAT_10` en `include/lv_conf.h` para los textos de UI de 10 px
- [x] Ajustar constructor principal de `DebouncedButton` con inicialización explícita (`stable`, `previous`, `changed_ms`) para evitar estados ambiguos
- [x] Compilar y validar en hardware tras los últimos cambios (`LV_FONT_MONTSERRAT_10`, constructor de `DebouncedButton`, UI y countdown del temporizador)
- [x] Cubrir la lógica pura del countdown con Unity: menos de 1 s, decremento por segundos enteros y saturación a cero
- [ ] Conseguir un **apagado real de bajo consumo**: timeout + sleep visual ya operativos, pero falta medir y reducir consumo real (retroiluminación parece seguir alimentada)
- [x] Corregir el retorno desde una herramienta: BOOT vuelve al launcher sin pantalla en blanco (validado en hardware)
- [x] Añadir un indicador global **provisional** de batería (`BAT?`) en cabecera del launcher y en SISTEMA (pendiente validar ADC/divisor/calibración)
- [ ] Implementar **opción A (mod hardware)** para batería: divisor resistivo BAT+→ADC (p.ej. 100k/100k), seleccionar GPIO ADC libre y validar rango seguro
- [ ] Calibrar la conversión tensión → porcentaje tras opción A y contemplar estados de carga/batería baja
- [ ] Verificar en hardware el ciclo completo: navegar → abrir app → volver al menú → inactividad → apagado → despertar

### Fase 4 — App: Estación meteorológica 🟡 IMPLEMENTACIÓN COMPLETADA; REVISIÓN VISUAL PENDIENTE
- [x] Conexión WiFi y obtención de datos meteorológicos (la app funciona)
- [x] Mostrar temperatura
- [x] Mostrar porcentaje de humedad
- [x] Validar TLS de Open-Meteo con ISRG Root X1; la prueba embebida devuelve HTTP 200 sin `setInsecure()`
- [x] Añadir glifo meteorológico compacto por categoría WMO (`*`, `~`, `=`, `/`, `+`, `!`)
- [x] Añadir gráfico lineal LVGL de seis temperaturas horarias con rango Y adaptado a los datos
- [x] Añadir barra de humedad 0–100% (se eligió `lv_bar` en vez de `lv_arc` para la pantalla 128×128)
- [x] Añadir tests Unity de límites del gráfico y clasificación de glifos
- [ ] Revisar composición/legibilidad física de la nueva pantalla METEO

### Fase 5 — App: Monitor de homelab (TrueNAS / Docker) 🟡 IMPLEMENTADO; DESPLIEGUE Y PRUEBA EN HARDWARE PENDIENTES
- [x] Decidir origen de datos: contenedor propio en TrueNAS que sirve JSON en `GET /status` (`homelab-server/`), con token por cabecera y comprobación de servicios por TCP/HTTP sin montar el socket de Docker
- [ ] Desplegar `homelab-server/` en TrueNAS y configurar `include/homelab_secrets.h` (URL + token)
- [x] UI: barras de CPU/RAM reales, LEDs de estado Up/Down por servicio (máx. 6) y aviso de datos antiguos sin conexión
- [x] Alertas visuales (color rojo) si algún servicio cae

### Fase 6 — App: Gasto y créditos API OpenAI 🟡 CONSULTA VERIFICADA; RECONCILIACIÓN PENDIENTE
- [x] Precisar que el `API credit balance` es distinto del gasto del periodo y del límite organizacional
- [x] Revisar especificación oficial: no se encontró endpoint público para consultar saldo prepago; sí existe Costs API y API de límite organizacional
- [x] Elegir conexión directa del ESP32-C3 a la API de OpenAI; no desplegar ni depender de un proxy
- [x] Definir saldo estimado: saldo restante estimado antes de la recarga más el crédito neto añadido, menos los costes posteriores; no es el `API credit balance` exacto de Billing
- [x] Consultar `GET /v1/organization/costs` directamente por HTTPS; validar la cadena TLS con Google Trust Services GTS Root R4
- [x] Implementar almacenamiento local de la clave en `include/openai_metrics_secrets.h` (excluido por `.gitignore`); asumir que un atacante con acceso físico podría extraerla
- [x] Confirmar que la Admin API key disponible puede leer Costs (respuesta correcta); queda pendiente comprobar que sea dedicada, revocable y de permisos mínimos `Usage API: Read`
- [x] Configurar la recarga registrada el 20/11/2026 a las 19:46 CET: crédito añadido `$10.00` (no `$12.10`, que incluye impuestos), `LAST_DEPOSIT_UNIX = 1795200360`
- [x] Omitir el parámetro opcional `end_time` en Costs: enviarlo con la hora actual omitía el bucket del día UTC en curso; sin él, la respuesta incluye el bucket actual
- [x] Corregir el formato monetario LVGL: convierte a céntimos enteros porque el formateador de floats de LVGL está desactivado
- [x] Probar en hardware: consulta TLS y parseo correctos; con `end_time` omitido, Costs devolvió `$0.194137` desde la recarga en la prueba del 21/11/2026
- [ ] Reconciliar periódicamente Costs con Analytics/Spend usando el mismo instante y filtros; los datos pueden retrasarse
- [x] Mostrar saldo estimado y coste desde el último ingreso; el segundo importe de la UI es el ingreso de referencia, no un límite organizacional
- [x] Diseñar manejo seguro de errores, timeouts, caché/datos obsoletos y respuestas inválidas sin bloquear la UI
- [x] Adaptar la pantalla OPENAI para distinguir saldo estimado, coste desde recarga e ingreso de referencia
- [ ] Revisar opción de Secure Boot/cifrado de flash del ESP32-C3 como endurecimiento opcional; no asumir que elimina el riesgo de extracción

#### Procedimiento al añadir fondos
1. Justo antes de recargar, anotar el saldo estimado que muestra el llavero. Si Billing ofrece un saldo restante más fiable, usar ese valor como saldo anterior.
2. Sumar al saldo anterior **el crédito neto que se añade a la cuenta**, no el total cobrado con impuestos. Por ejemplo, una recarga que añade `$10.00` y cobra `$12.10` se contabiliza como `$10.00` de crédito.
3. En `include/openai_metrics_config.h`, actualizar `INITIAL_BALANCE_USD` con `saldo anterior + crédito neto añadido` y `LAST_DEPOSIT_UNIX` con la fecha/hora en que el crédito quedó disponible, convertida a Unix UTC en segundos (no milisegundos). Si el saldo estimado previo era `$9.81` y se añaden `$10.00`, la nueva referencia sería `$19.81`.
4. Guardar los dos cambios juntos, compilar y flashear desde el proyecto activo (`pio run -t upload`). No copiar ni compartir la Admin API key.
5. La app vuelve a consultar automáticamente. `Costs` solo ofrece buckets diarios UTC: el bucket del día de una recarga a mitad del día puede incluir costes anteriores a ella; los costes recientes también pueden tardar en aparecer. Por eso el saldo sigue siendo una estimación, no un balance en tiempo real.

La carpeta canónica de código y Git es `C:\Users\ignac\PlatfformIO-IDE\esp32c3-llavero`. La copia antigua `C:\Users\ignac\HermesWorkspace\esp32c3-llavero` queda fuera del flujo de trabajo; no seguir editándola.

- [ ] Referencias iniciales:
  - https://platform.openai.com/settings/organization/billing/overview
  - https://platform.openai.com/settings/organization/usage

### Fase 7 — Apps adicionales (opcional / futuro)
- [ ] Autenticador TOTP físico
- [ ] Monitor de red / pfSense
- [ ] Interfaz para IA local (Hermes / AnythingLLM)
- [ ] Dashboard de vehículo eléctrico (si aplica)

### Fase 8 — Pulido final
- [ ] OTA (actualización por WiFi) para no depender siempre del cable
- [ ] Gestión avanzada de batería y bajo consumo (sleep del ESP32-C3, reducción de consumo WiFi y mediciones de autonomía)
- [ ] Caso/carcasa final ajustado

## 4. Notas y decisiones pendientes

- **Fase 6 — métricas OpenAI:** el `API credit balance` exacto no está disponible por esta API. La pantalla calcula `saldo de referencia - Costs desde la última recarga`; el saldo de referencia al recargar es el saldo estimado anterior más el crédito neto nuevo (sin impuestos). `Costs` se consulta sin `end_time` para incluir el bucket UTC actual; sigue siendo diario y puede retrasarse. El bucket del día de recarga puede incluir consumo anterior a la hora de recarga. La última prueba devolvió `$0.194137` desde la recarga del 20/11/2026; el gasto mensual de Analytics no es comparable directamente con ese periodo. La clave puede extraerse del firmware y debe ser dedicada/revocable. Ver el procedimiento de recarga de la Fase 6.
- Fase 4: añadidos glifo de condición, gráfico de seis horas y barra de humedad; TLS usa ISRG Root X1 y el ESP32-C3 obtuvo HTTP 200. La pantalla no se ha inspeccionado visualmente con los nuevos elementos; revisar mañana en el llavero.
- Tests: `pio test -e esp32-c3-llavero` pasó 7 tests Unity en la placa (rangos/glifos meteorológicos y lógica del countdown). `pio run -t upload` compiló y flasheó por COM5; monitor confirmó METEO HTTP 200 y OpenAI `Estimacion diaria`.
- `pio check` normal no completa: cppcheck no expande macros RISC-V del framework (`RV_SET_CSR_FIELD`). Con `--skip-packages` devuelve `PASSED` pero todavía emite un error de preprocesador en ArduinoJson; el análisis queda parcial y no se considera limpio.
- La Fase 5 necesita URL y formato/credenciales del servicio homelab. La Fase 3 necesita modificación/medición física del divisor de batería y backlight. OTA queda pendiente de definir autenticación y el coste de mantener WiFi activo; no se inventaron endpoint, valores ni credenciales.
- Las tres opciones del launcher y la navegación básica ya funcionaban en una iteración previa del firmware.
- Validación 26/07 en hardware (build actual): compilación y flasheo correctos; pantalla de temporizador visible; duración mostrada (15 min en la prueba), estado `READY`, ayuda `K1 PLAY / K2 RST`, transición a `RUN` y cuenta atrás operativa.
- Resultado de la prueba de inactividad 26/07 (iteración actual): el timeout sí se dispara (logs correctos de apagado), pero visualmente el panel queda en blanco y la retroiluminación sigue encendida. Conclusión provisional: apagado lógico del controlador OK, **apagado energético real no resuelto**.
- Mitigación aplicada en firmware: "apagado visual" por overlay negro en LVGL (sin apagar backlight). Permite UX de pantalla oscura mientras se decide estrategia de bajo consumo real.
- Reintegración de launcher aplicada en `src/main.cpp` (rama activa) y validada en hardware: navegación KEY1/KEY2, abrir con BOOT, volver con BOOT desde app y primera pulsación tras sleep reservada para wake.
- Integrado el temporizador analógico dentro de la app `SISTEMA` (K1 play/pause, K2 reset, BOOT volver); pendiente validación final en hardware.
- Añadida telemetría provisional de batería en `src/main.cpp`: etiqueta `BAT?` en launcher/SISTEMA + log serie periódico (`BAT probe: raw/adc/est/pct`) para ayudar a identificar pin/divisor real antes de calibrar.
- El timeout de 15 segundos se había implementado en software en una versión previa; enviar el comando de apagado al ST7735 no garantiza que se apague la retroiluminación. Como en esta placa el backlight parece estar conectado directamente a 3,3 V y no hay un pin BLK confirmado, hay que comprobar esquema o medir consumo antes de considerar completado el ahorro de batería.
- Si no existe control de backlight por GPIO, valorar modificación de hardware con transistor/MOSFET. Como alternativa, usar sleep del panel y light/deep sleep del ESP32-C3, sabiendo que la retroiluminación podría seguir consumiendo.
- El PL4054 es un cargador, no un medidor de carga. Las pruebas reales de `BAT probe`/`BAT scan` no han mostrado un ADC útil de batería expuesto por la placa en la configuración actual, así que se adopta **opción A**: añadir divisor resistivo externo BAT+→ADC (estimación por tensión, no fuel gauge).
- Comportamiento esperado de BOOT: en el launcher abre la herramienta seleccionada; dentro de una herramienta vuelve al launcher conservando la selección. El retorno que deja la pantalla en blanco queda registrado como bug de cierre de Fase 3.

## 5. Próximo paso inmediato

Cerrar la Fase 3 en este orden:

1. ✅ Validado en hardware el parche de "apagado visual" en `src/main.cpp` (overlay negro + primera pulsación solo wake).
2. ✅ Validada en hardware la reintegración del launcher (navegar, abrir app, volver con BOOT) sin pantalla en blanco.
3. Validar en hardware el temporizador integrado dentro de `SISTEMA` (K1/K2/BOOT + countdown + estado).
4. Medir consumo para distinguir: overlay visual vs panel sleep real y confirmar impacto (probablemente bajo si backlight sigue fija).
5. Implementar opción A de hardware para batería (divisor resistivo BAT+→ADC y elección de GPIO ADC libre).
6. Adaptar firmware al nuevo pin/ganancia y calibrar conversión tensión → porcentaje.
7. Repetir prueba completa: navegación, entrada/salida, timeout, despertar y estabilidad.
8. Revisar visualmente en hardware el nuevo glifo, gráfico de seis horas y barra de humedad de METEO.
9. Continuar la Fase 6: validar scopes mínimos/revocabilidad de la Admin API key y reconciliar periódicamente Costs con Analytics/Spend; aplicar el procedimiento documentado cada vez que se añadan fondos.