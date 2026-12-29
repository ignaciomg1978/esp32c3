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
import time
import urllib.request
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


def service_is_up(service):
    url = service.get("url")
    if url:
        try:
            request = urllib.request.Request(url, method="GET")
            with urllib.request.urlopen(request, timeout=CHECK_TIMEOUT_SECONDS) as response:
                return response.status < 500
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
    return {
        "cpu": cpu_percent(),
        "ram": ram_percent(),
        "services": [
            {"name": str(service.get("name", "?"))[:16], "up": service_is_up(service)}
            for service in SERVICES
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
