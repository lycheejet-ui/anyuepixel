from __future__ import annotations

from abc import ABC, abstractmethod
from dataclasses import asdict, dataclass
from typing import Any

CITY_REGISTRY: dict[str, dict[str, str]] = {
    "guangzhou": {
        "city_name": "广州",
        "qweather_id": "101280101",
        "weatherapi_q": "Guangzhou",
    },
    "shenzhen": {
        "city_name": "深圳",
        "qweather_id": "101280601",
        "weatherapi_q": "Shenzhen",
    },
    "beijing": {
        "city_name": "北京",
        "qweather_id": "101010100",
        "weatherapi_q": "Beijing",
    },
    "shanghai": {
        "city_name": "上海",
        "qweather_id": "101020100",
        "weatherapi_q": "Shanghai",
    },
    "hangzhou": {
        "city_name": "杭州",
        "qweather_id": "101210101",
        "weatherapi_q": "Hangzhou",
    },
    "chengdu": {
        "city_name": "成都",
        "qweather_id": "101270101",
        "weatherapi_q": "Chengdu",
    },
    "wuhan": {
        "city_name": "武汉",
        "qweather_id": "101200101",
        "weatherapi_q": "Wuhan",
    },
    "hongkong": {
        "city_name": "香港",
        "qweather_id": "101320101",
        "weatherapi_q": "Hong Kong",
    },
}


class WeatherUpstreamError(RuntimeError):
    """Raised when the upstream weather provider fails or returns an invalid payload."""


@dataclass(frozen=True)
class NowWeather:
    temperature_c: int
    condition_code: str
    condition_text_zh: str
    feels_like_c: int
    humidity_pct: int
    observed_at: int
    source: str
    attribution: str


@dataclass(frozen=True)
class DailyForecast:
    forecast_date: str
    temp_max_c: int
    temp_min_c: int


@dataclass(frozen=True)
class NormalizedWeather:
    city: str
    city_name: str
    temperature_c: int
    condition_code: str
    condition_text_zh: str
    temp_max_c: int
    temp_min_c: int
    feels_like_c: int
    humidity_pct: int
    observed_at: int
    forecast_date: str
    updated_at: int
    source: str
    attribution: str
    is_stale: bool
    data_status: str

    def to_firmware_dict(self) -> dict[str, Any]:
        payload = asdict(self)
        # V1.0 兼容别名字段，确保旧/新固件均可严格校验解析
        payload["temp_c"] = self.temperature_c
        payload["icon"] = self.condition_code
        payload["condition"] = self.condition_text_zh
        return payload


class WeatherProvider(ABC):
    name: str

    @abstractmethod
    def fetch_now(self, city_id: str) -> NowWeather:
        raise NotImplementedError

    @abstractmethod
    def fetch_daily(self, city_id: str) -> DailyForecast:
        raise NotImplementedError
