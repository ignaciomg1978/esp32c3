#!/usr/bin/env python3
"""Endpoint JSON para la app HOMELAB del llavero ESP32-C3.

Solo stdlib. Lee CPU/RAM del host desde /proc (en Docker, /proc refleja
el host) y comprueba servicios por TCP o HTTP según la configuración.
Sin acceso al socket de Docker: montar docker.sock daría control total
del host a este contenedor, y no hace falta para un semáforo de estado.

Variables de entorno:
  LLAVERO_TOKEN   Token compartido; si está definido, se exige la
                  cabecera X-Llavero-Token con ese valor.
  LLAVERO_SERVICES  JSON con los servicios a comprobar, p. ej.:
                  [{"name": "plex", "host": "192.168.1.10", "port": 32400},
                   {"name": "web", "url": "http://192.168.1.10:8080/"}]
  PORT            Puerto de escucha (por defecto 8787).

Respuesta GET /status:
  {"cpu": 34, "ram": 61,
   "services": [{"name": "plex", "up": true}, ...]}
"""

import json
import os
import socket
import ssl
import time
import urllib.error
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

TOKEN = os.environ.get("LLAVERO_TOKEN", "")
PORT = int(os.environ.get("PORT", "8787"))
CHECK_TIMEOUT_SECONDS = 2.0


def load_services():
    raw = os.environ.get("LLAVERO_SERVICES", "[]")
    try:
        services = json.loads(raw)
    except json.JSONDecodeError:
        return []
    return services if isinstance(services, list) else []


SERVICES = load_services()


def read_cpu_times():
    with open("/proc/stat", encoding="ascii") as handle:
        fields = handle.readline().split()[1:]
    values = [int(field) for field in fields]
    idle = values[3] + (values[4] if len(values) > 4 else 0)
    return sum(values), idle


def cpu_percent(sample_seconds=0.25):
    total_before, idle_before = read_cpu_times()
    time.sleep(sample_seconds)
    total_after, idle_after = read_cpu_times()
    total_delta = total_after - total_before
    if total_delta <= 0:
        return 0
    busy = 1.0 - (idle_after - idle_before) / total_delta
    return max(0, min(100, round(busy * 100)))


def ram_percent():
    info = {}
    with open("/proc/meminfo", encoding="ascii") as handle:
        for line in handle:
            key, _, rest = line.partition(":")
            parts = rest.split()
            if parts:
                info[key] = int(parts[0])
    total = info.get("MemTotal", 0)
    available = info.get("MemAvailable", info.get("MemFree", 0))
    if total <= 0:
        return 0
    used = 1.0 - available / total
    return max(0, min(100, round(used * 100)))


# Los servicios internos van tras el proxy inverso con dominios tipo
# *.workgroup, cuyo certificado no valida contra una CA pública. Solo
# se mira el código de estado y no se envía ninguna credencial, así que
# se acepta el certificado sin verificar: lo que distingue un servicio
# caído es que el proxy responde 502/503/504, no el certificado.
UNVERIFIED_TLS = ssl.create_default_context()
UNVERIFIED_TLS.check_hostname = False
UNVERIFIED_TLS.verify_mode = ssl.CERT_NONE


def service_is_up(service):
    url = service.get("url")
    if url:
        try:
            request = urllib.request.Request(
                url, method="GET", headers={"User-Agent": "llavero-homelab"}
            )
            context = UNVERIFIED_TLS if url.startswith("https://") else None
            with urllib.request.urlopen(
                request, timeout=CHECK_TIMEOUT_SECONDS, context=context
            ) as response:
                return response.status < 500
        except urllib.error.HTTPError as error:
            # 401/403/404 también prueban que el servicio responde;
            # solo un 5xx (p. ej. 502 del proxy sin backend) es caída.
            return error.code < 500
        except Exception:
            return False
    host = service.get("host")
    port = service.get("port")
    if not host or not port:
        return False
    try:
        with socket.create_connection((host, int(port)), timeout=CHECK_TIMEOUT_SECONDS):
            return True
    except OSError:
        return False


def status_payload():
    # En paralelo: con 18 servicios en serie, unos pocos caídos
    # agotarían el timeout HTTP de 5 s del llavero.
    if SERVICES:
        workers = min(16, len(SERVICES))
        with ThreadPoolExecutor(max_workers=workers) as pool:
            results = list(pool.map(service_is_up, SERVICES))
    else:
        results = []
    return {
        "cpu": cpu_percent(),
        "ram": ram_percent(),
        "services": [
            {"name": str(service.get("name", "?"))[:16], "up": up}
            for service, up in zip(SERVICES, results)
        ],
    }


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path != "/status":
            self.send_json(404, {"error": "not found"})
            return
        if TOKEN and self.headers.get("X-Llavero-Token") != TOKEN:
            self.send_json(401, {"error": "unauthorized"})
            return
        self.send_json(200, status_payload())

    def send_json(self, code, payload):
        body = json.dumps(payload).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass


if __name__ == "__main__":
    ThreadingHTTPServer(("0.0.0.0", PORT), Handler).serve_forever()
