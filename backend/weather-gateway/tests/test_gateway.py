from __future__ import annotations

import gzip
import json
import sys
import unittest
from pathlib import Path

GATEWAY_DIR = Path(__file__).resolve().parents[1]
if str(GATEWAY_DIR) not in sys.path:
    sys.path.insert(0, str(GATEWAY_DIR))

from cache import WeatherCityCache
from providers import QWeatherProvider, WeatherApiProvider, WeatherUpstreamError


class WeatherGatewayTests(unittest.TestCase):
    def test_qweather_gzip_guangzhou_normalization_and_dual_ttl_cache(self):
        calls: list[str] = []
        fail_now = False

        def fake_get(url: str, headers: dict[str, str], timeout: float):
            self.assertEqual(headers.get("X-QW-Api-Key"), "test-key-not-real")
            self.assertIn("location=101280101", url)
            calls.append(url)
            if "/v7/weather/now" in url:
                if fail_now:
                    raise WeatherUpstreamError("simulated upstream 502")
                payload = {
                    "code": "200",
                    "updateTime": "2026-12-01T14:30+08:00",
                    "now": {
                        "obsTime": "2026-12-01T14:25+08:00",
                        "temp": "26",
                        "feelsLike": "27",
                        "icon": "101",
                        "text": "多云",
                        "humidity": "68",
                    },
                    "refer": {"sources": ["QWeather"]},
                }
                return 200, {"content-encoding": "gzip"}, gzip.compress(json.dumps(payload).encode("utf-8"))
            if "/v7/weather/3d" in url:
                payload = {
                    "code": "200",
                    "daily": [{"fxDate": "2026-12-01", "tempMax": "28", "tempMin": "19"}],
                }
                return 200, {}, json.dumps(payload).encode("utf-8")
            raise AssertionError(f"unexpected url: {url}")

        clock = {"mono": 100.0, "unix": 1796106600}
        provider = QWeatherProvider(api_host="https://example.qweatherapi.com", api_key="test-key-not-real", http_get=fake_get)
        cache = WeatherCityCache(provider, now_ttl_sec=1800.0, daily_ttl_sec=21600.0, mono_fn=lambda: clock["mono"], unix_fn=lambda: clock["unix"])

        # 1. Cold fetch hits both /now and /3d
        w1 = cache.get_weather("guangzhou").to_firmware_dict()
        self.assertEqual(len(calls), 2)
        self.assertEqual(w1["city"], "guangzhou")
        self.assertEqual(w1["city_name"], "广州")
        self.assertEqual(w1["temperature_c"], 26)
        self.assertEqual(w1["temp_c"], 26)
        self.assertEqual(w1["temp_max_c"], 28)
        self.assertEqual(w1["temp_min_c"], 19)
        self.assertEqual(w1["condition_code"], "02d")
        self.assertEqual(w1["condition_text_zh"], "多云")
        self.assertEqual(w1["forecast_date"], "2026-12-01")
        self.assertEqual(w1["source"], "QWeather")
        self.assertFalse(w1["is_stale"])
        self.assertEqual(w1["data_status"], "ok")

        # 2. Within 30 min -> pure city cache hit (0 upstream calls)
        clock["mono"] += 600.0
        cache.get_weather("guangzhou")
        self.assertEqual(len(calls), 2)

        # 3. After 31 min (<6h) -> only /now refreshes, /3d stays cached!
        clock["mono"] += 1260.0
        clock["unix"] += 1860
        cache.get_weather("guangzhou")
        self.assertEqual(len(calls), 3)
        self.assertIn("/v7/weather/now", calls[-1])

        # 4. Upstream fails after TTL -> stale-while-error fallback!
        clock["mono"] += 1900.0
        fail_now = True
        w_stale = cache.get_weather("guangzhou").to_firmware_dict()
        self.assertTrue(w_stale["is_stale"])
        self.assertEqual(w_stale["data_status"], "stale")
        self.assertEqual(w_stale["temperature_c"], 26)

    def test_weatherapi_fallback_adapter(self):
        def fake_get(url: str, headers: dict[str, str], timeout: float):
            payload = {
                "current": {
                    "temp_c": 24.4,
                    "feelslike_c": 25.1,
                    "humidity": 60,
                    "is_day": 1,
                    "last_updated_epoch": 1796106000,
                    "condition": {"code": 1000, "text": "Sunny"},
                },
                "forecast": {
                    "forecastday": [{"date": "2026-12-01", "day": {"maxtemp_c": 27.6, "mintemp_c": 18.2}}]
                },
            }
            return 200, {}, json.dumps(payload).encode("utf-8")

        provider = WeatherApiProvider(api_key="dummy", http_get=fake_get)
        cache = WeatherCityCache(provider)
        w = cache.get_weather("guangzhou").to_firmware_dict()
        self.assertEqual(w["source"], "WeatherAPI")
        self.assertEqual(w["temperature_c"], 24)
        self.assertEqual(w["condition_code"], "01d")
        self.assertEqual(w["condition_text_zh"], "晴")
        self.assertEqual(w["temp_max_c"], 28)
        self.assertEqual(w["temp_min_c"], 18)


if __name__ == "__main__":
    unittest.main()
