# Servidor HOMELAB para el llavero ESP32-C3

Contenedor mínimo (Python stdlib, sin dependencias) que sirve en
`GET /status` el JSON que consume la app HOMELAB del firmware:

```json
{"cpu": 34, "ram": 61, "services": [{"name": "plex", "up": true}]}
```

- CPU y RAM se leen de `/proc`, que en Docker refleja el host (TrueNAS).
- Los servicios se comprueban por TCP (`host` + `port`) o HTTP (`url`),
  configurados en `LLAVERO_SERVICES`, en paralelo. No se monta el
  socket de Docker. El `compose.yaml` trae los 18 servicios de
  Homepage tras el proxy inverso (`*.workgroup`): el llavero los
  cuenta todos (`18/18 UP`) y muestra primero los caídos, rellenando
  los 6 huecos con los primeros de la lista que respondan.
- En las comprobaciones HTTPS internas no se verifica el certificado
  (los dominios `*.workgroup` no validan contra una CA pública) y no
  se envía ninguna credencial: un servicio se da por caído si no
  responde o si el proxy devuelve un 5xx (502/503/504 sin backend);
  un 401/403/404 cuenta como vivo.
- Si `LLAVERO_TOKEN` está definido, se exige la cabecera
  `X-Llavero-Token` con ese valor. Es HTTP plano en la LAN: el token
  evita consultas casuales, no es seguridad fuerte. No expongas el
  puerto a Internet.

## Despliegue en TrueNAS

1. Copia esta carpeta a un dataset, p. ej. `/mnt/pool/apps/llavero-homelab`.
2. Edita `compose.yaml`: token propio y, si quieres, reordena la
   lista de servicios (los 6 primeros son los que se ven cuando
   está todo bien).
3. En TrueNAS: Apps → Discover Apps → Custom App → Install via YAML,
   o por SSH en la carpeta: `docker compose up -d --build`.
4. Comprueba desde otro equipo de la LAN:

   ```sh
   curl -H "X-Llavero-Token: tu-token" http://IP-DE-TRUENAS:8787/status
   ```

5. En el firmware, copia `include/homelab_secrets.example.h` a
   `include/homelab_secrets.h` y pon la URL
   `http://IP-DE-TRUENAS:8787/status` y el mismo token.
