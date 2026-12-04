# ANYUE Pixel Buddy — 后端 API 契约（V1）

> **适用范围：量产阶段的迁移目标，非当前样机形态。**
> 当前 `main` 分支为样机直连模式：天气走 ShowAPI 3540-1、行情走 DataBull `/cn/stock/tick`，密钥保存在本地 `*_secrets.h`（已被 `.gitignore` 忽略）。本文档描述的是后续把密钥收敛到自建网关时的契约，样机验收请以 `HARDWARE_VERIFICATION_CHECKLIST.md`（直连版）为准。
> 现状：日历「宜忌」仍走本文档的 `GET /v1/calendar`，默认 `CONFIG_ANYUE_API_BASE_URL=""` 时该能力不可用，界面不得伪造数据。

设备端只访问**自建 HTTPS 网关**。DeepSeek、天气、行情供应商的密钥全部留在服务端，固件中不出现任何凭据。

- 设备侧契约常量：`anyue-pixel-buddy/main/services/api_contract.h`
- 设备侧传输实现：`anyue-pixel-buddy/main/services/api_client.c`
- 网关地址由编译期 `CONFIG_ANYUE_API_BASE_URL` 注入，必须为 `https://`

---

## 1. 通用约定

| 项目 | 约定 |
|---|---|
| 传输 | 仅 HTTPS，TLS 1.2+，服务器证书使用 ESP-IDF CA bundle 校验 |
| 编码 | 请求与响应均为 UTF-8 JSON（语音接口除外，见 §2.4） |
| 时间戳 | 一律为 **Unix 秒（UTC）**，整数字段 |
| 金额 | 一律为 **定点整数**：价格与涨跌额 ×1000，涨跌幅用基点（1% = 100） |
| 响应大小 | 单次响应体不超过 **8 KB**，超出会被设备截断 |
| 超时 | 设备端单次请求 8 s |
| 重试 | 设备对 `429` 与 `5xx` 最多重试 3 次（0.5 s / 1 s 退避）；`4xx` 不重试 |

### 1.1 鉴权

```
Authorization: Bearer <device_token>
X-Device-Id: <32 位十六进制设备标识>
```

`device_token` 按设备签发，可单独吊销。网关侧需按设备做速率限制（建议每设备 60 次/分钟，行情类单独限流）。

### 1.2 错误响应

非 2xx 时返回：

```json
{ "error": { "code": "rate_limited", "message": "too many requests" } }
```

设备只根据 HTTP 状态码决策（是否重试），`code` 用于服务端排障与日志。

---

## 2. 接口

### 2.1 天气（V1.1 标准化契约，兼容 V1.0 字段）

```
GET /v1/weather?city_id=guangzhou
```

```json
{
  "city": "guangzhou",
  "city_name": "广州",
  "temperature_c": 26,
  "temp_c": 26,
  "condition_code": "04d",
  "icon": "04d",
  "condition_text_zh": "多云",
  "condition": "多云",
  "temp_max_c": 28,
  "temp_min_c": 19,
  "feels_like_c": 28,
  "humidity_pct": 72,
  "observed_at": 1796054100,
  "forecast_date": "2026-12-01",
  "updated_at": 1796054400,
  "source": "QWeather",
  "attribution": "QWeather",
  "is_stale": false,
  "data_status": "ok"
}
```

要求与供应商架构（参考实现位于 [backend/weather-gateway/](file:///Users/JethroLai/agy-test/anyuepixel/backend/weather-gateway/README.md)）：

- **主供应商**：和风天气 QWeather（`QWeatherProvider`，`/v7/weather/now` + `/v7/weather/3d`，广州固定站 `101280101`）；网关负责 Gzip 解压、`X-QW-Api-Key` 或 **Ed25519 JWT** 鉴权与标准化映射，并保留 `refer` 来源归因。注意：免费额度为每月前 50,000 次请求 0 元，商业使用须遵守《和风天气开发者许可协议》并履行设备归因义务。
- **备选商业源**：WeatherAPI.com（`WeatherApiProvider`，免费档含每月 100,000 次且官网明确允许商业用途，须标明 `Powered by WeatherAPI.com`）。通过 `WeatherProvider` 适配器抽象隔离，可零固件改动切换。
- **双层城市缓存**：网关按 `city_id` 共享缓存，实况 TTL **30 分钟**、当日最高/最低预报 TTL **6 小时**；上游故障时允许降级返回缓存并标记 `is_stale=true` / `data_status="stale"`。
- **设备侧安全**：`api_client` 支持可选 `CONFIG_ANYUE_API_DEVICE_TOKEN` Bearer 鉴权与 `X-Device-Id`，但不得写入第三方天气凭据。`CONFIG_ANYUE_API_BASE_URL` 留空时设备安全进入 `WEATHER_NOT_CONFIGURED`，绝不阻断本地时间与日历显示。

### 2.1a 天气后端实现状态（anyue-weather-backend v0.1.0）

独立仓库：`/Users/JethroLai/anyuepixel/anyue-weather-backend`（不与固件同仓、不共享构建目录）。
本节只记录**已实现**的网关行为，供固件侧对齐；未部署、未联调的部分见该仓库 `REPORT.md`。

- **上游 API 版本**：生产后端使用 QWeather **Weather API v1**
  （`GET /weather/v1/current/{lat}/{lon}`、`GET /weather/v1/daily/{lat}/{lon}?days=3`，
  `lang=zh` + `localTime=true`），鉴权为 **Ed25519 JWT**（`alg=EdDSA` + `kid`，
  claims `iss`/`sub`/`iat`/`exp`，15 分钟自动续签）。旧版 `/v7/weather/now` 仅保留在
  `backend/weather-gateway/` 参考实现中，不再作为生产路径。
- **响应同时满足两套契约**：§2.1 的扁平字段（`city`、`temperature_c`/`temp_c`、
  `condition_code`/`icon`、`condition_text_zh`/`condition`、`observed_at`/`updated_at`
  为 Unix 秒、`data_status`）**全部保留**；另附加 `schema_version`、`current`/`today`/
  `forecast` 嵌套块与 ISO 8601 时间（`fetched_at`、`observed_at_iso`）。
  固件解析器按 key 取值、忽略未知 key，**无需修改即可解析**。单次响应约 1.1 KB。
- **`condition_code` 为供应商原始数字代码**（如 `102`、`305`），不是 OWM 代码；
  固件 `weather_theme_from_icon` 已同时识别两者，无需改动。
- **鉴权头**：网关同时接受 `Authorization: Bearer <token>`（固件现状）与
  `X-Device-Token: <token>`。二者都不等于 QWeather 凭证；服务端仅保存 token 的
  SHA-256，支持签发/轮换/吊销，并按设备限流（默认 60 次/分钟）。
- **缓存与时效**：所有设备共享同一份广州缓存，实况 30 分钟、预报 6 小时；
  由服务器 systemd timer 刷新，**设备请求不会触发上游调用**。上游故障时返回旧数据并
  置 `is_stale=true` / `data_status="stale"` / `status="stale"`。
- **错误语义**：`401`（凭证缺失/无效）、`429`（限流）、`400`（城市未配置）、
  `503`（`WEATHER_UNAVAILABLE` 从未成功 / `WEATHER_NOT_CONFIGURED` 未配置）。
  错误体同时包含 `error_code` 与固件约定的 `error.code`。
- **固件侧待办（最小改动）**：在 `api_client` 配置中写入网关签发的 device token
  （现有 `CONFIG_ANYUE_API_DEVICE_TOKEN` 机制即可），并把
  `CONFIG_ANYUE_API_BASE_URL` 指向网关 HTTPS 域名。**不要**关闭 TLS 校验，
  **不要**把 token 写入源码或提交到仓库。


### 2.1b 日历与权威黄历（拟新增，Stage 3）

```
GET /v1/calendar?date=2026-12-01&tz=Asia/Shanghai
```

- 用于下发经权威历书校验的当日极简 `yi`（`祭祀 · 出行`）与 `ji`（`动土 · 安葬`）文本；**严禁由 LLM 临时编造黄历内容**。若接口未配置或离线且本地无离线历书表，日历页面只显示公历、星期与确定性农历，并克制提示黄历不可用。
- `icon` 使用 OpenWeatherMap 图标代码体系（`01d`…`50n`），设备侧只做映射。
- 供应商许可：面向商业/宣传设备必须使用允许该用途的数据源，并在必要时履行署名义务。Open-Meteo 免费端点仅限非商业，不得直接用于量产出货。

### 2.2 行情报价

```
GET /v1/market/quote?instrument=SSE:000001
```

```json
{
  "instrument": "SSE:000001",
  "name": "上证指数",
  "last": 3387450,
  "change": 12450,
  "change_pct_bp": 37,
  "market_open": true,
  "delayed": false,
  "quote_at": 1796054400
}
```

- `last` / `change` 为 ×1000 定点整数：`3387450` 表示 `3387.450`。
- `change_pct_bp` 为基点：`37` 表示 `0.37%`。
- `delayed=true` 时设备必须显示「延迟」标记；**不得**把延迟数据当作实时数据展示。
- `quote_at` 为报价时间，设备直接显示，不做时区假设（按设备本地时区渲染）。
- 数据源必须有明确的展示与再分发授权；禁止使用未公开的抓取接口作为生产源。

### 2.3 代码解析

```
GET /v1/market/lookup?code=600000
```

```json
{ "instrument": "SSE:600000", "name": "浦发银行", "ambiguous": false }
```

同一代码在多个市场存在时返回 `ambiguous: true` 与候选项，设备需让用户确认：

```json
{
  "ambiguous": true,
  "candidates": [
    { "instrument": "SSE:600000", "name": "浦发银行" },
    { "instrument": "SZSE:600000", "name": "示例标的" }
  ]
}
```

### 2.4 语音助手

V1 采用**按住说话 → 整段上传**，不做流式。

```
POST /v1/assistant/turn
Content-Type: audio/wav
X-Device-Id: <id>
```

请求体为 16 kHz / 16-bit / 单声道 WAV（由设备 ES7210 双麦采集后下行混音）。

响应：

```json
{
  "display_title": "提醒已设置",
  "display_summary": "明早 08:30 · 喝早茶",
  "intent_status": "success",
  "reply_text": "好的，已经帮你设好明天早上八点半喝早茶的提醒啦。",
  "actions": [
    {
      "type": "todo_create",
      "status": "pending_confirmation",
      "payload": { "title": "开会", "due_at": 1796142000 }
    }
  ],
  "tts_url": "https://api.example.com/v1/tts/8f2c1a.wav",
  "tts_expires_at": 1796058000
}
```

- `display_title`、`display_summary`、`intent_status`（`answer` / `success`）为新版 Voice-First 屏幕摘要字段：端侧只展示简短核心结论（2–3 行以内），必须与 `reply_text` 语音播报事实一致，绝不显示语音转录原文或聊天气泡。

约束：

- `actions.type` 必须在白名单内：`todo_create` / `todo_list` / `todo_complete` / `reminder_create` / `reminder_list` / `reminder_cancel` / `note_create` / `note_list` / `note_delete`。设备会二次校验，未知类型一律丢弃。
- 破坏性操作（删除、取消）与歧义时间必须由 `status: "pending_confirmation"` 返回，设备确认后才落库。
- `tts_url` 需在 `tts_expires_at` 前有效；设备直接下载播放，不解析内容。
- 默认**不保留原始录音**；如为排障临时开启，须明确告知并设置短保留期。
- 模型不得直接下发设备控制指令，只能产出上述结构化动作提案。

---

## 3. 设备侧行为对照

| 场景 | 设备行为 |
|---|---|
| 后端地址为空 | `api_client` 保持禁用，天气/行情/语音显示「未配置」，本地功能不受影响 |
| 网络未连接 | 请求不发出，界面显示离线状态；Wi-Fi 恢复后自动重连并重新校时 |
| HTTP 4xx | 不重试，界面显示错误，保留上一次有效缓存 |
| HTTP 429 / 5xx | 退避重试 3 次，仍失败则显示离线并保留缓存 |
| 响应超过 8 KB | 截断并记录告警，交由 JSON 解析失败处理 |
| 证书校验失败 | 请求失败，不降级为明文 |

---

## 4. 上线前检查清单

- [ ] 网关强制 HTTPS，禁用弱套件，证书链完整
- [ ] 按设备签发并轮换 `device_token`，支持吊销
- [ ] 每设备限流已生效，异常流量有告警
- [ ] 天气/行情供应商许可覆盖「商业展示 + 再分发」
- [ ] 行情延迟数据在响应中如实标记 `delayed`
- [ ] 服务端日志不记录原始录音与笔记正文
- [ ] 网关缓存与超时配置已压测
