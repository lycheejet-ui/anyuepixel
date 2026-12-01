from __future__ import annotations

import threading
import time
from dataclasses import dataclass
from typing import Callable

from providers.base import (
    CITY_REGISTRY,
    DailyForecast,
    NormalizedWeather,
    NowWeather,
    WeatherProvider,
    WeatherUpstreamError,
)


@dataclass
class _CityCacheEntry:
    now_data: NowWeather | None = None
    now_fetched_mono: float = 0.0
    now_fetched_unix: int = 0
    daily_data: DailyForecast | None = None
    daily_fetched_mono: float = 0.0


class WeatherCityCache:
    """City-level dual-TTL weather cache (now=30min, daily=6h) with stale fallback."""

    def __init__(
        self,
        provider: WeatherProvider,
        now_ttl_sec: float = 1800.0,
        daily_ttl_sec: float = 21600.0,
        mono_fn: Callable[[], float] = time.monotonic,
        unix_fn: Callable[[], int] = lambda: int(time.time()),
    ) -> None:
        self.provider = provider
        self.now_ttl_sec = now_ttl_sec
        self.daily_ttl_sec = daily_ttl_sec
        self.mono_fn = mono_fn
        self.unix_fn = unix_fn
        self._lock = threading.Lock()
        self._entries: dict[str, _CityCacheEntry] = {}

    def get_weather(self, city_id: str) -> NormalizedWeather:
        info = CITY_REGISTRY.get(city_id)
        if not info:
            raise KeyError(f"unknown city_id: {city_id}")

        with self._lock:
            entry = self._entries.setdefault(city_id, _CityCacheEntry())
            now_mono = self.mono_fn()
            now_fresh = entry.now_data is not None and (now_mono - entry.now_fetched_mono) < self.now_ttl_sec
            daily_fresh = entry.daily_data is not None and (now_mono - entry.daily_fetched_mono) < self.daily_ttl_sec
            stale_used = False

            if not now_fresh:
                try:
                    entry.now_data = self.provider.fetch_now(city_id)
                    entry.now_fetched_mono = now_mono
                    entry.now_fetched_unix = self.unix_fn()
                except WeatherUpstreamError:
                    if entry.now_data is None:
                        raise
                    stale_used = True

            if not daily_fresh:
                try:
                    entry.daily_data = self.provider.fetch_daily(city_id)
                    entry.daily_fetched_mono = now_mono
                except WeatherUpstreamError:
                    if entry.daily_data is None:
                        raise
                    stale_used = True

            assert entry.now_data is not None and entry.daily_data is not None
            return NormalizedWeather(
                city=city_id,
                city_name=info["city_name"],
                temperature_c=entry.now_data.temperature_c,
                condition_code=entry.now_data.condition_code,
                condition_text_zh=entry.now_data.condition_text_zh,
                temp_max_c=entry.daily_data.temp_max_c,
                temp_min_c=entry.daily_data.temp_min_c,
                feels_like_c=entry.now_data.feels_like_c,
                humidity_pct=entry.now_data.humidity_pct,
                observed_at=entry.now_data.observed_at,
                forecast_date=entry.daily_data.forecast_date,
                updated_at=entry.now_fetched_unix,
                source=entry.now_data.source,
                attribution=entry.now_data.attribution,
                is_stale=stale_used,
                data_status="stale" if stale_used else "ok",
            )
