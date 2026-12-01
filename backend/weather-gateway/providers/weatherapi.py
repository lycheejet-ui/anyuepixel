from __future__ import annotations

import json
import time
import urllib.error
import urllib.parse
import urllib.request
from typing import Any, Callable

from .base import CITY_REGISTRY, DailyForecast, NowWeather, WeatherProvider, WeatherUpstreamError


def _map_weatherapi_code(code: int, is_day: int) -> tuple[str, str]:
    suffix = "d" if is_day else "n"
    if code == 1000:
        return (f"01{suffix}", "晴" if is_day else "晴夜")
    if code == 1003:
        return (f"02{suffix}", "少云")
    if code in (1006, 1009):
        return (f"04{suffix}", "多云" if code == 1006 else "阴")
    if code in (1030, 1135, 1147):
        return (f"50{suffix}", "雾")
    if code in (1087, 1273, 1276, 1279, 1282):
        return (f"11{suffix}", "雷阵雨")
    if code in (1066, 1114, 1117, 1210, 1213, 1216, 1219, 1222, 1225, 1255, 1258):
        return (f"13{suffix}", "雪")
    if code in (1063, 1150, 1153, 1180, 1183, 1186, 1189, 1192, 1195, 1240, 1243, 1246):
        return (f"10{suffix}", "雨")
    return (f"02{suffix}", "多云")


class WeatherApiProvider(WeatherProvider):
    """Commercial-friendly fallback adapter using WeatherAPI.com Free/Paid forecast API."""

    name = "weatherapi"
    BASE_URL = "https://api.weatherapi.com/v1/forecast.json"

    def __init__(
        self,
        api_key: str,
        timeout_sec: float = 6.0,
        http_get: Callable[[str, dict[str, str], float], tuple[int, dict[str, str], bytes]] | None = None,
    ) -> None:
        self.api_key = api_key.strip()
        self.timeout_sec = timeout_sec
        self._http_get = http_get or self._default_http_get
        self._last_payload: dict[str, tuple[float, dict[str, Any]]] = {}

    @staticmethod
    def _default_http_get(url: str, headers: dict[str, str], timeout: float) -> tuple[int, dict[str, str], bytes]:
        req = urllib.request.Request(url, headers=headers, method="GET")
        try:
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                return resp.status, {k.lower(): v for k, v in resp.headers.items()}, resp.read()
        except urllib.error.HTTPError as exc:
            raise WeatherUpstreamError(f"WeatherAPI HTTP {exc.code}") from exc
        except (urllib.error.URLError, TimeoutError) as exc:
            raise WeatherUpstreamError(f"WeatherAPI network error: {exc}") from exc

    def _get_forecast(self, city_id: str) -> dict[str, Any]:
        if not self.api_key:
            raise WeatherUpstreamError("WEATHERAPI_KEY is not configured")
        info = CITY_REGISTRY.get(city_id)
        if not info:
            raise WeatherUpstreamError(f"Unsupported city_id: {city_id}")
        cached = self._last_payload.get(city_id)
        if cached and (time.monotonic() - cached[0]) < 10.0:
            return cached[1]
        qs = urllib.parse.urlencode({"key": self.api_key, "q": info["weatherapi_q"], "days": 1, "aqi": "no", "alerts": "no"})
        status, _, raw = self._http_get(f"{self.BASE_URL}?{qs}", {"Accept": "application/json"}, self.timeout_sec)
        if status != 200:
            raise WeatherUpstreamError(f"WeatherAPI HTTP {status}")
        data = json.loads(raw.decode("utf-8"))
        self._last_payload[city_id] = (time.monotonic(), data)
        return data

    def fetch_now(self, city_id: str) -> NowWeather:
        data = self._get_forecast(city_id)
        cur = data.get("current") or {}
        cond = cur.get("condition") or {}
        icon_code, zh_text = _map_weatherapi_code(int(cond.get("code", 1003)), int(cur.get("is_day", 1)))
        return NowWeather(
            temperature_c=int(round(float(cur["temp_c"]))),
            condition_code=icon_code,
            condition_text_zh=zh_text,
            feels_like_c=int(round(float(cur.get("feelslike_c", cur["temp_c"])))),
            humidity_pct=max(0, min(100, int(round(float(cur.get("humidity", 0)))))),
            observed_at=int(cur.get("last_updated_epoch", time.time())),
            source="WeatherAPI",
            attribution="Powered by WeatherAPI.com",
        )

    def fetch_daily(self, city_id: str) -> DailyForecast:
        data = self._get_forecast(city_id)
        days = ((data.get("forecast") or {}).get("forecastday")) or []
        if not days:
            raise WeatherUpstreamError("WeatherAPI missing forecastday")
        day_obj = days[0].get("day") or {}
        t_max = int(round(float(day_obj["maxtemp_c"])))
        t_min = int(round(float(day_obj["mintemp_c"])))
        if t_max < t_min:
            t_max, t_min = t_min, t_max
        return DailyForecast(
            forecast_date=str(days[0].get("date", "")),
            temp_max_c=t_max,
            temp_min_c=t_min,
        )
