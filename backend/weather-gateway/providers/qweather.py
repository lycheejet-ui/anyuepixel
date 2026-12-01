from __future__ import annotations

import base64
import gzip
import json
import time
import urllib.error
import urllib.parse
import urllib.request
from datetime import datetime
from typing import Any, Callable

from .base import CITY_REGISTRY, DailyForecast, NowWeather, WeatherProvider, WeatherUpstreamError


def _parse_iso_unix(iso_str: str) -> int:
    try:
        dt = datetime.fromisoformat(iso_str)
        return int(dt.timestamp())
    except ValueError:
        return int(time.time())


def map_qweather_icon_to_owm(code: str, is_night: bool = False) -> str:
    """Normalize QWeather numeric icon codes to device OWM icon codes (01d..50n)."""
    c = (code or "").strip()
    suffix = "n" if is_night else "d"
    if c in ("100", "150"):
        return "01n" if (c == "150" or is_night) else "01d"
    if c in ("101", "102", "103", "151", "152", "153"):
        base = "02" if c in ("101", "151") else "03"
        return f"{base}{'n' if c.startswith('15') or is_night else 'd'}"
    if c in ("104", "154") or (c.isdigit() and 500 <= int(c) <= 515):
        return f"50{suffix}" if (c.isdigit() and int(c) >= 500) else f"04{suffix}"
    if c in ("302", "303", "304"):
        return f"11{suffix}"
    if c.startswith("3"):
        return f"09{suffix}" if c in ("300", "301", "309") else f"10{suffix}"
    if c.startswith("4"):
        return f"13{suffix}"
    return f"02{suffix}"


def _build_jwt_ed25519(private_key_pem: str, key_id: str, project_id: str) -> str:
    try:
        from cryptography.hazmat.primitives.serialization import load_pem_private_key
    except ImportError as exc:  # pragma: no cover - optional dependency unless JWT enabled
        raise WeatherUpstreamError("QWeather JWT auth requires 'cryptography' package") from exc

    private_key = load_pem_private_key(private_key_pem.encode("utf-8"), password=None)
    now = int(time.time()) - 30
    header = {"alg": "EdDSA", "kid": key_id}
    payload = {"sub": project_id, "iat": now, "exp": now + 300}

    def b64u(obj: dict[str, Any]) -> bytes:
        raw = json.dumps(obj, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
        return base64.urlsafe_b64encode(raw).rstrip(b"=")

    signing_input = b64u(header) + b"." + b64u(payload)
    signature = base64.urlsafe_b64encode(private_key.sign(signing_input)).rstrip(b"=")
    return (signing_input + b"." + signature).decode("ascii")


class QWeatherProvider(WeatherProvider):
    """Primary weather provider backed by QWeather v7 Web API (with Gzip decompression)."""

    name = "qweather"

    def __init__(
        self,
        api_host: str,
        api_key: str = "",
        jwt_private_key_pem: str = "",
        jwt_key_id: str = "",
        jwt_project_id: str = "",
        timeout_sec: float = 6.0,
        http_get: Callable[[str, dict[str, str], float], tuple[int, dict[str, str], bytes]] | None = None,
    ) -> None:
        self.api_host = api_host.strip().rstrip("/")
        if self.api_host and not self.api_host.startswith("https://"):
            self.api_host = f"https://{self.api_host}"
        self.api_key = api_key.strip()
        self.jwt_private_key_pem = jwt_private_key_pem.strip()
        self.jwt_key_id = jwt_key_id.strip()
        self.jwt_project_id = jwt_project_id.strip()
        self.timeout_sec = timeout_sec
        self._http_get = http_get or self._default_http_get

    @staticmethod
    def _default_http_get(url: str, headers: dict[str, str], timeout: float) -> tuple[int, dict[str, str], bytes]:
        req = urllib.request.Request(url, headers=headers, method="GET")
        try:
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                resp_headers = {k.lower(): v for k, v in resp.headers.items()}
                return resp.status, resp_headers, resp.read()
        except urllib.error.HTTPError as exc:
            raise WeatherUpstreamError(f"QWeather HTTP {exc.code}") from exc
        except (urllib.error.URLError, TimeoutError) as exc:
            raise WeatherUpstreamError(f"QWeather network error: {exc}") from exc

    def _auth_headers(self) -> dict[str, str]:
        headers = {"Accept": "application/json", "Accept-Encoding": "gzip"}
        if self.jwt_private_key_pem and self.jwt_key_id and self.jwt_project_id:
            token = _build_jwt_ed25519(self.jwt_private_key_pem, self.jwt_key_id, self.jwt_project_id)
            headers["Authorization"] = f"Bearer {token}"
        elif self.api_key:
            headers["X-QW-Api-Key"] = self.api_key
        else:
            raise WeatherUpstreamError("QWeather credentials are not configured")
        return headers

    def _get_json(self, endpoint: str, location_id: str) -> dict[str, Any]:
        if not self.api_host:
            raise WeatherUpstreamError("QWEATHER_API_HOST is not configured")
        qs = urllib.parse.urlencode({"location": location_id, "lang": "zh"})
        url = f"{self.api_host}{endpoint}?{qs}"
        status, resp_headers, raw = self._http_get(url, self._auth_headers(), self.timeout_sec)
        if status != 200:
            raise WeatherUpstreamError(f"QWeather returned HTTP {status}")
        if resp_headers.get("content-encoding", "").lower() == "gzip" or raw[:2] == b"\x1f\x8b":
            try:
                raw = gzip.decompress(raw)
            except OSError as exc:
                raise WeatherUpstreamError("QWeather gzip decompression failed") from exc
        try:
            data = json.loads(raw.decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError) as exc:
            raise WeatherUpstreamError("QWeather invalid JSON payload") from exc
        if str(data.get("code", "")) != "200":
            raise WeatherUpstreamError(f"QWeather API error code={data.get('code')}")
        return data

    def fetch_now(self, city_id: str) -> NowWeather:
        info = CITY_REGISTRY.get(city_id)
        if not info:
            raise WeatherUpstreamError(f"Unsupported city_id: {city_id}")
        data = self._get_json("/v7/weather/now", info["qweather_id"])
        now = data.get("now") or {}
        if "temp" not in now or "icon" not in now or "text" not in now:
            raise WeatherUpstreamError("QWeather now payload missing required fields")
        obs_unix = _parse_iso_unix(now.get("obsTime") or data.get("updateTime", ""))
        local_hour = time.localtime(obs_unix).tm_hour
        is_night = local_hour < 6 or local_hour >= 19
        sources = (data.get("refer") or {}).get("sources") or ["QWeather"]
        return NowWeather(
            temperature_c=int(round(float(now["temp"]))),
            condition_code=map_qweather_icon_to_owm(str(now["icon"]), is_night=is_night),
            condition_text_zh=str(now["text"])[:20],
            feels_like_c=int(round(float(now.get("feelsLike", now["temp"])))),
            humidity_pct=max(0, min(100, int(round(float(now.get("humidity", 0)))))),
            observed_at=obs_unix,
            source="QWeather",
            attribution=",".join(str(s) for s in sources[:2]),
        )

    def fetch_daily(self, city_id: str) -> DailyForecast:
        info = CITY_REGISTRY.get(city_id)
        if not info:
            raise WeatherUpstreamError(f"Unsupported city_id: {city_id}")
        data = self._get_json("/v7/weather/3d", info["qweather_id"])
        daily = data.get("daily") or []
        if not daily:
            raise WeatherUpstreamError("QWeather 3d payload missing daily list")
        today = daily[0]
        if "tempMax" not in today or "tempMin" not in today or "fxDate" not in today:
            raise WeatherUpstreamError("QWeather daily[0] missing tempMax/tempMin/fxDate")
        t_max = int(round(float(today["tempMax"])))
        t_min = int(round(float(today["tempMin"])))
        if t_max < t_min:
            t_max, t_min = t_min, t_max
        return DailyForecast(
            forecast_date=str(today["fxDate"]),
            temp_max_c=t_max,
            temp_min_c=t_min,
        )
