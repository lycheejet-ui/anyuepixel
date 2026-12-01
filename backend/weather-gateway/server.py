#!/usr/bin/env python3
"""ANYUE Pixel Buddy Reference HTTPS Backend Weather Gateway.

Run behind a TLS 1.2+ reverse proxy (Caddy/Nginx/Cloudflare) on port 8080.
"""

from __future__ import annotations

import json
import logging
import os
import threading
import time
import urllib.parse
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from typing import Any

from cache import WeatherCityCache
from providers import CITY_REGISTRY, QWeatherProvider, WeatherApiProvider, WeatherProvider, WeatherUpstreamError

logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(name)s: %(message)s")
LOG = logging.getLogger("weather_gateway")


class DeviceRateLimiter:
    def __init__(self, max_per_min: int = 60) -> None:
        self.max_per_min = max_per_min
        self._lock = threading.Lock()
        self._buckets: dict[str, list[float]] = {}

    def allow(self, key: str) -> bool:
        now = time.monotonic()
        with self._lock:
            hits = [t for t in self._buckets.get(key, []) if (now - t) < 60.0]
            if len(hits) >= self.max_per_min:
                self._buckets[key] = hits
                return False
            hits.append(now)
            self._buckets[key] = hits
            return True


def build_provider_from_env() -> WeatherProvider:
    choice = os.environ.get("WEATHER_PROVIDER", "qweather").strip().lower()
    if choice == "weatherapi":
        return WeatherApiProvider(api_key=os.environ.get("WEATHERAPI_KEY", ""))
    pem = os.environ.get("QWEATHER_JWT_PRIVATE_KEY_PEM", "").replace("\\n", "\n")
    return QWeatherProvider(
        api_host=os.environ.get("QWEATHER_API_HOST", ""),
        api_key=os.environ.get("QWEATHER_API_KEY", ""),
        jwt_private_key_pem=pem,
        jwt_key_id=os.environ.get("QWEATHER_JWT_KEY_ID", ""),
        jwt_project_id=os.environ.get("QWEATHER_JWT_PROJECT_ID", ""),
    )


def make_handler(
    cache: WeatherCityCache,
    allowed_tokens: set[str] | None = None,
    limiter: DeviceRateLimiter | None = None,
):
    rate_limiter = limiter or DeviceRateLimiter(60)

    class GatewayHandler(BaseHTTPRequestHandler):
        def _send_json(self, status: int, body: dict[str, Any]) -> None:
            raw = json.dumps(body, ensure_ascii=False).encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(raw)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(raw)

        def log_message(self, format: str, *args: Any) -> None:
            LOG.info("%s - %s", self.client_address[0], format % args)

        def do_GET(self) -> None:
            parsed = urllib.parse.urlparse(self.path)
            if parsed.path == "/healthz":
                self._send_json(HTTPStatus.OK, {"status": "ok", "provider": cache.provider.name})
                return

            if parsed.path != "/v1/weather":
                self._send_json(HTTPStatus.NOT_FOUND, {"error": {"code": "not_found", "message": "unknown path"}})
                return

            if allowed_tokens:
                auth = self.headers.get("Authorization", "")
                token = auth[7:].strip() if auth.startswith("Bearer ") else ""
                if token not in allowed_tokens:
                    self._send_json(HTTPStatus.UNAUTHORIZED, {"error": {"code": "unauthorized", "message": "invalid token"}})
                    return

            dev_id = self.headers.get("X-Device-Id") or self.client_address[0]
            if not rate_limiter.allow(dev_id):
                self._send_json(HTTPStatus.TOO_MANY_REQUESTS, {"error": {"code": "rate_limited", "message": "too many requests"}})
                return

            qs = urllib.parse.parse_qs(parsed.query)
            city_id = (qs.get("city_id") or ["guangzhou"])[0].strip().lower()
            if city_id not in CITY_REGISTRY:
                self._send_json(HTTPStatus.BAD_REQUEST, {"error": {"code": "invalid_city", "message": f"unsupported city_id: {city_id}"}})
                return

            try:
                weather = cache.get_weather(city_id)
                self._send_json(HTTPStatus.OK, weather.to_firmware_dict())
            except WeatherUpstreamError as exc:
                LOG.warning("upstream error city=%s err=%s", city_id, exc)
                self._send_json(HTTPStatus.BAD_GATEWAY, {"error": {"code": "upstream_error", "message": str(exc)}})

    return GatewayHandler


def main() -> None:
    bind_host = os.environ.get("GATEWAY_HOST", "127.0.0.1")
    bind_port = int(os.environ.get("GATEWAY_PORT", "8080"))
    tokens_raw = os.environ.get("ANYUE_DEVICE_TOKENS", "").strip()
    tokens = {t.strip() for t in tokens_raw.split(",") if t.strip()} if tokens_raw else None

    provider = build_provider_from_env()
    cache = WeatherCityCache(provider=provider, now_ttl_sec=1800.0, daily_ttl_sec=21600.0)
    srv = ThreadingHTTPServer((bind_host, bind_port), make_handler(cache, allowed_tokens=tokens))
    LOG.info("ANYUE Weather Gateway listening on %s:%d (provider=%s)", bind_host, bind_port, provider.name)
    srv.serve_forever()


if __name__ == "__main__":
    main()
