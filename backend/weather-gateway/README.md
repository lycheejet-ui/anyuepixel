# ANYUE Pixel Buddy — Weather API Gateway

面向 2.16 英寸 `ANYUE Pixel Buddy` 的标准化天气网关参考实现，严格隔离第三方凭据、Gzip 解压与城市级双层缓存。

## 架构与缓存策略

```text
QWeather (/v7/weather/now & /v7/weather/3d, Gzip)
  └─▶ WeatherCityCache (now TTL = 30 min, daily TTL = 6 h, 异常降级保留 stale 缓存)
        └─▶ HTTPS Reverse Proxy (TLS 1.2+)
              └─▶ GET /v1/weather?city_id=guangzhou -> ESP32 Weather Service
```

- 默认固定广州站点 `101280101`（无需设备 GPS，不每次调用地理编码）。
- 支持和风天气 `X-QW-Api-Key` 与 **Ed25519 JWT** 鉴权，并支持切换到备选商业源 `WeatherAPI.com`（`WEATHER_PROVIDER=weatherapi`）。
- 设备端必须配置 `CONFIG_ANYUE_API_BASE_URL="https://<your-gateway-domain>"`。

## 本地运行与测试

```bash
cd backend/weather-gateway
python3 -m unittest discover -s tests -v

# 启动（前后端请挂在 Caddy/Nginx TLS 1.2+ 之后）
cp .env.example .env
set -a && source .env && set +a
python3 server.py
```
