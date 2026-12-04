#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "databull_http.h"
#include "market_logic.h"

#define TEST_EPOCH_VALID 1772000000LL

/* ------------------------------------------------------------------ */
/* 用例 1-11: Tick JSON 解析、计算、A 股配色与空对象处理               */
/* ------------------------------------------------------------------ */
static void test_tick_json_parse_calc_and_colors(void)
{
    market_quote_t q = {0};

    /* 1. 正常 Tick JSON 解析（忽略开盘/最高/最低/成交量等不必要字段） */
    const char *ok_down_json =
        "{\"lastPrice\":3888.11,\"lastClose\":3934.63,"
        "\"open\":3920.0,\"high\":3940.1,\"low\":3880.0,\"volume\":123456789}";
    assert(market_parse_databull_tick_json(ok_down_json, strlen(ok_down_json),
                                           "000001", "index", "上证指数",
                                           TEST_EPOCH_VALID, &q) == MARKET_PARSE_OK);
    assert(strcmp(q.symbol, "000001") == 0);
    assert(strcmp(q.tick_type, "index") == 0);
    assert(strcmp(q.display_name, "上证指数") == 0);
    assert(fabs(q.last_price - 3888.11) < 1e-6);
    assert(fabs(q.last_close - 3934.63) < 1e-6);

    /* 7. 涨跌额负数计算 & 9. 涨跌幅计算 */
    assert(fabs(q.change_amount - (-46.52)) < 1e-6);
    double expected_down_pct = ((-46.52) / 3934.63) * 100.0;
    assert(fabs(q.change_percent - expected_down_pct) < 1e-6);

    char buf[48] = {0};
    assert(market_format_price(q.last_price, buf, sizeof(buf)) &&
           strcmp(buf, "3888.11") == 0);
    assert(market_format_change_amount(q.change_amount, buf, sizeof(buf)) &&
           strcmp(buf, "-46.52") == 0);
    assert(market_format_change_percent(q.change_percent, buf, sizeof(buf)) &&
           strcmp(buf, "-1.18%") == 0);
    assert(market_format_delta_pair(q.change_amount, q.change_percent, buf, sizeof(buf)) &&
           strcmp(buf, "-46.52  -1.18%") == 0);

    /* 6. 涨跌额正数计算 & 9. 涨跌幅正数计算 */
    const char *ok_up_json = "{\"lastPrice\":3981.15,\"lastClose\":3934.63}";
    assert(market_parse_databull_tick_json(ok_up_json, strlen(ok_up_json),
                                           "000001", "index", "上证指数",
                                           TEST_EPOCH_VALID, &q) == MARKET_PARSE_OK);
    assert(fabs(q.change_amount - 46.52) < 1e-6);
    assert(q.change_percent > 1.18 && q.change_percent < 1.19);
    assert(market_format_change_amount(q.change_amount, buf, sizeof(buf)) &&
           strcmp(buf, "+46.52") == 0);
    assert(market_format_change_percent(q.change_percent, buf, sizeof(buf)) &&
           strcmp(buf, "+1.18%") == 0);

    /* 8. 涨跌额为零计算 */
    const char *ok_flat_json = "{\"lastPrice\":3934.63,\"lastClose\":3934.63}";
    assert(market_parse_databull_tick_json(ok_flat_json, strlen(ok_flat_json),
                                           "000001", "index", "上证指数",
                                           TEST_EPOCH_VALID, &q) == MARKET_PARSE_OK);
    assert(q.change_amount == 0.0);
    assert(q.change_percent == 0.0);
    assert(market_format_delta_pair(q.change_amount, q.change_percent, buf, sizeof(buf)) &&
           strcmp(buf, "0.00  0.00%") == 0);

    /* 10. A 股红涨绿跌中性平盘颜色逻辑（严格由 change_amount 正负决定） */
    assert(market_direction_from_change(0.01) == MARKET_DIR_UP);
    assert(market_cn_color_hex(0.01) == MARKET_COLOR_RED);
    assert(market_direction_from_change(-0.01) == MARKET_DIR_DOWN);
    assert(market_cn_color_hex(-0.01) == MARKET_COLOR_GREEN);
    assert(market_direction_from_change(0.0) == MARKET_DIR_FLAT);
    assert(market_cn_color_hex(0.0) == MARKET_COLOR_FLAT);

    /* 2. lastPrice 缺失 */
    const char *miss_last = "{\"lastClose\":3934.63}";
    assert(market_parse_databull_tick_json(miss_last, strlen(miss_last),
                                           "000001", "index", "上证指数",
                                           TEST_EPOCH_VALID, &q) == MARKET_PARSE_ERROR);

    /* 3. lastClose 缺失 */
    const char *miss_close = "{\"lastPrice\":3888.11}";
    assert(market_parse_databull_tick_json(miss_close, strlen(miss_close),
                                           "000001", "index", "上证指数",
                                           TEST_EPOCH_VALID, &q) == MARKET_PARSE_ERROR);

    /* 4. lastClose = 0 或负数 */
    const char *zero_close = "{\"lastPrice\":3888.11,\"lastClose\":0}";
    assert(market_parse_databull_tick_json(zero_close, strlen(zero_close),
                                           "000001", "index", "上证指数",
                                           TEST_EPOCH_VALID, &q) == MARKET_PARSE_ERROR);
    const char *neg_close = "{\"lastPrice\":3888.11,\"lastClose\":-10.5}";
    assert(market_parse_databull_tick_json(neg_close, strlen(neg_close),
                                           "000001", "index", "上证指数",
                                           TEST_EPOCH_VALID, &q) == MARKET_PARSE_ERROR);

    /* 5. 非法数值：字符串 / null / bool / 负价格 / 溢出无穷大 / 非对象 */
    const char *bad_inputs[] = {
        "{\"lastPrice\":\"3888.11\",\"lastClose\":3934.63}",
        "{\"lastPrice\":null,\"lastClose\":3934.63}",
        "{\"lastPrice\":true,\"lastClose\":3934.63}",
        "{\"lastPrice\":-1.25,\"lastClose\":3934.63}",
        "{\"lastPrice\":1e309,\"lastClose\":3934.63}",
        "[3888.11, 3934.63]",
        "{broken json",
    };
    for (size_t i = 0; i < sizeof(bad_inputs) / sizeof(bad_inputs[0]); i++) {
        assert(market_parse_databull_tick_json(bad_inputs[i], strlen(bad_inputs[i]),
                                               "000001", "index", "上证指数",
                                               TEST_EPOCH_VALID, &q) == MARKET_PARSE_ERROR);
    }

    /* 11. 空对象 {} 判定为 MARKET_PARSE_EMPTY_OBJECT -> DATA_UNAVAILABLE */
    const char *empty_obj = "{}";
    assert(market_parse_databull_tick_json(empty_obj, strlen(empty_obj),
                                           "000001", "index", "上证指数",
                                           TEST_EPOCH_VALID, &q) == MARKET_PARSE_EMPTY_OBJECT);
    assert(market_classify_http_result(0, 200, false, false, MARKET_PARSE_EMPTY_OBJECT) ==
           MARKET_FETCH_DATA_UNAVAILABLE);
}

/* ------------------------------------------------------------------ */
/* 用例 12-18: 状态模型、HTTP 错误码、Token 未配置、NVS 缓存与故障保留 */
/* ------------------------------------------------------------------ */
static void test_http_errors_nvs_cache_and_snapshot_states(void)
{
    /* 16. Token 未配置 -> NOT_CONFIGURED */
    market_snapshot_t snap;
    market_snapshot_init(&snap, false, true);
    assert(snap.state == MARKET_STATE_NOT_CONFIGURED);
    assert(!snap.has_data);

    /* 配置好 Token 且已有合法缓存 */
    market_quote_t seed_q = {0};
    const char *seed_json = "{\"lastPrice\":3888.11,\"lastClose\":3934.63}";
    assert(market_parse_databull_tick_json(seed_json, strlen(seed_json),
                                           "000001", "index", "上证指数",
                                           TEST_EPOCH_VALID, &seed_q) == MARKET_PARSE_OK);

    /* 17. NVS 缓存编解码、CRC32 篡改校验与版本号校验 */
    market_nvs_blob_t blob;
    assert(market_cache_encode(&seed_q, &blob));
    assert(blob.magic == MARKET_NVS_MAGIC);
    assert(blob.cache_version == MARKET_NVS_CACHE_VERSION);

    market_quote_t decoded_q = {0};
    assert(market_cache_decode(&blob, &decoded_q));
    assert(strcmp(decoded_q.symbol, "000001") == 0);
    assert(strcmp(decoded_q.tick_type, "index") == 0);
    assert(strcmp(decoded_q.display_name, "上证指数") == 0);
    assert(fabs(decoded_q.last_price - 3888.11) < 1e-6);
    assert(fabs(decoded_q.change_amount - (-46.52)) < 1e-6);
    assert(decoded_q.fetch_timestamp == TEST_EPOCH_VALID);

    market_nvs_blob_t tampered = blob;
    tampered.last_price = 9999.99;
    assert(!market_cache_decode(&tampered, &decoded_q));

    market_nvs_blob_t old_ver = blob;
    old_ver.cache_version = 99U;
    assert(!market_cache_decode(&old_ver, &decoded_q));

    /* 开机恢复缓存 -> CACHED */
    market_snapshot_init(&snap, true, false);
    assert(snap.state == MARKET_STATE_WAITING_FOR_WIFI);
    market_snapshot_restore_cache(&snap, &decoded_q);
    assert(snap.has_data);
    assert(snap.from_cache);
    assert(snap.state == MARKET_STATE_CACHED);

    /* 12. HTTP 401 -> AUTH_ERROR，保留缓存 */
    market_fetch_outcome_t o401 = market_classify_http_result(0, 401, false, false, MARKET_PARSE_ERROR);
    assert(o401 == MARKET_FETCH_AUTH_ERROR);
    market_snapshot_apply_fetch(&snap, o401, 401, 0U, NULL, 1000000LL);
    assert(snap.state == MARKET_STATE_AUTH_ERROR);
    assert(snap.has_data && fabs(snap.quote.last_price - 3888.11) < 1e-6);

    /* 13. HTTP 403 -> PERMISSION_ERROR，保留缓存 */
    market_fetch_outcome_t o403 = market_classify_http_result(0, 403, false, false, MARKET_PARSE_ERROR);
    assert(o403 == MARKET_FETCH_PERMISSION_ERROR);
    market_snapshot_apply_fetch(&snap, o403, 403, 0U, NULL, 2000000LL);
    assert(snap.state == MARKET_STATE_PERMISSION_ERROR);
    assert(snap.has_data && fabs(snap.quote.last_price - 3888.11) < 1e-6);

    /* 14. HTTP 429 -> RATE_LIMITED + Retry-After，保留缓存 */
    assert(databull_http_parse_retry_after(" 180 ") == 180U);
    assert(databull_http_parse_retry_after("99999") == 3600U);
    market_fetch_outcome_t o429 = market_classify_http_result(0, 429, false, false, MARKET_PARSE_ERROR);
    assert(o429 == MARKET_FETCH_RATE_LIMITED);
    market_snapshot_apply_fetch(&snap, o429, 429, 180U, NULL, 3000000LL);
    assert(snap.state == MARKET_STATE_RATE_LIMITED);
    assert(snap.retry_after_sec == 180U);
    assert(snap.has_data && fabs(snap.quote.last_price - 3888.11) < 1e-6);

    /* 15. HTTP 500 -> NETWORK_ERROR，保留缓存不归零 */
    market_fetch_outcome_t o500 = market_classify_http_result(0, 500, false, false, MARKET_PARSE_ERROR);
    assert(o500 == MARKET_FETCH_NETWORK_ERROR);
    market_snapshot_apply_fetch(&snap, o500, 500, 0U, NULL, 4000000LL);
    assert(snap.state == MARKET_STATE_NETWORK_ERROR);
    assert(snap.has_data && fabs(snap.quote.last_price - 3888.11) < 1e-6);
    assert(fabs(snap.quote.change_percent) > 1.0);

    /* 18. 断网 / 网络故障保留有效缓存 */
    market_snapshot_apply_fetch(&snap, MARKET_FETCH_OFFLINE, 0, 0U, NULL, 5000000LL);
    assert(snap.state == MARKET_STATE_CACHED);
    assert(!snap.wifi_connected);
    assert(snap.has_data && fabs(snap.quote.last_price - 3888.11) < 1e-6);

    /* 空对象 {} -> DATA_UNAVAILABLE，同样保留缓存 */
    market_snapshot_apply_fetch(&snap, MARKET_FETCH_DATA_UNAVAILABLE, 200, 0U, NULL, 6000000LL);
    assert(snap.state == MARKET_STATE_DATA_UNAVAILABLE);
    assert(snap.has_data && fabs(snap.quote.last_price - 3888.11) < 1e-6);

    /* JSON 解析失败 -> PARSE_ERROR，同样保留缓存 */
    market_snapshot_apply_fetch(&snap, MARKET_FETCH_PARSE_ERROR, 200, 0U, NULL, 7000000LL);
    assert(snap.state == MARKET_STATE_PARSE_ERROR);
    assert(snap.has_data && fabs(snap.quote.last_price - 3888.11) < 1e-6);

    /* 正常获取 -> FRESH，超时 -> STALE */
    market_snapshot_apply_fetch(&snap, MARKET_FETCH_OK, 200, 0U, &decoded_q, 10000000LL);
    assert(snap.state == MARKET_STATE_FRESH);
    assert(!snap.from_cache);
    market_snapshot_refresh_derived(&snap, true, TEST_EPOCH_VALID + 700LL,
                                    10000000LL + 700LL * 1000000LL);
    assert(snap.state == MARKET_STATE_STALE);

    /* 北京时间最近获取 HH:MM 格式化检查 */
    char hhmm[8] = {0};
    assert(market_format_fetch_hhmm_cst(1772000000LL, hhmm, sizeof(hhmm)));
    assert(strlen(hhmm) == 5U && hhmm[2] == ':');
}

/* ------------------------------------------------------------------ */
/* 用例 16, 19-22: 5 分钟刷新策略、离开停表、并发去重、重入缓存判断    */
/* ------------------------------------------------------------------ */
static void test_refresh_scheduler_rules(void)
{
    assert(MARKET_REFRESH_INTERVAL_MS == 300000U);
    int64_t t = 1000000LL; /* 1s mono */
    int64_t utc = TEST_EPOCH_VALID;

    /* 16. Token 未配置禁止发起请求 */
    market_scheduler_t uncfg;
    market_scheduler_init(&uncfg, false);
    assert(!market_scheduler_on_enter(&uncfg, true, utc, t));
    assert(!market_scheduler_on_tick(&uncfg, true, utc, t + 400000000LL));

    /* 19 & 21. 首次进入且无缓存 + 已联网 -> 立即触发一次；进行中禁止二次触发 */
    market_scheduler_t s;
    market_scheduler_init(&s, true);
    assert(market_scheduler_on_enter(&s, true, utc, t));
    market_scheduler_mark_started(&s);
    assert(!market_scheduler_on_tick(&s, true, utc, t + 1000000LL));
    assert(!market_scheduler_on_enter(&s, true, utc, t + 2000000LL));
    assert(!market_scheduler_on_wifi_connected(&s, utc, t + 3000000LL));

    /* 完成成功拉取后进入 5 分钟缓存期 */
    t += 5000000LL;
    utc += 5LL;
    market_scheduler_mark_finished(&s, MARKET_FETCH_OK, 0U, utc, t);

    /* 22. 5 分钟内反复离开与重新进入，不得重复拉取 */
    assert(!market_scheduler_on_tick(&s, true, utc + 299LL, t + 299000000LL));
    market_scheduler_on_leave(&s);
    assert(!market_scheduler_on_enter(&s, true, utc + 120LL, t + 120000000LL));

    /* 20. 离开前台后即便超过 5 分钟，on_tick 也必须保持沉默 */
    market_scheduler_on_leave(&s);
    assert(!market_scheduler_on_tick(&s, true, utc + 305LL, t + 305000000LL));

    /* 22. 缓存超过 5 分钟后重新进入 Market 页面 -> 立即触发一次 */
    assert(market_scheduler_on_enter(&s, true, utc + 305LL, t + 305000000LL));
    market_scheduler_mark_started(&s);
    t += 306000000LL;
    utc += 306LL;
    market_scheduler_mark_finished(&s, MARKET_FETCH_OK, 0U, utc, t);

    /* 规则 5: 在前台且缓存未超过 5 分钟时 Wi-Fi GOT_IP -> 不触发；超过 5 分钟 -> 触发一次 */
    assert(!market_scheduler_on_wifi_connected(&s, utc + 60LL, t + 60000000LL));
    assert(market_scheduler_on_wifi_connected(&s, utc + 301LL, t + 301000000LL));

    /* 12/13. 401 / 403 后停止自动重试 */
    market_scheduler_mark_started(&s);
    market_scheduler_mark_finished(&s, MARKET_FETCH_AUTH_ERROR, 0U, utc + 302LL, t + 302000000LL);
    assert(!market_scheduler_on_tick(&s, true, utc + 2000LL, t + 2000000000LL));
    assert(!market_scheduler_on_enter(&s, true, utc + 2000LL, t + 2000000000LL));

    /* 14. 429 遵守 Retry-After */
    market_scheduler_t s429;
    market_scheduler_init(&s429, true);
    assert(market_scheduler_on_enter(&s429, true, utc, t));
    market_scheduler_mark_started(&s429);
    market_scheduler_mark_finished(&s429, MARKET_FETCH_RATE_LIMITED, 600U, utc, t);
    assert(!market_scheduler_on_tick(&s429, true, utc + 599LL, t + 599000000LL));
    assert(!market_scheduler_on_wifi_connected(&s429, utc + 599LL, t + 599000000LL));
    assert(market_scheduler_on_tick(&s429, true, utc + 600LL, t + 600000000LL));

    /* 15. 500 网络错误有限退避（30s -> 60s），且 Wi-Fi GOT_IP 可立即尝试一次 */
    market_scheduler_t s500;
    market_scheduler_init(&s500, true);
    assert(market_scheduler_on_enter(&s500, true, utc, t));
    market_scheduler_mark_started(&s500);
    market_scheduler_mark_finished(&s500, MARKET_FETCH_NETWORK_ERROR, 0U, utc, t);
    assert(!market_scheduler_on_tick(&s500, true, utc + 29LL, t + 29000000LL));
    assert(market_scheduler_on_tick(&s500, true, utc + 30LL, t + 30000000LL));
    assert(market_scheduler_on_wifi_connected(&s500, utc + 5LL, t + 5000000LL));
}

/* ------------------------------------------------------------------ */
/* 用例 23: Token 不进 URL、不出现在脱敏日志，兼容校验回归             */
/* ------------------------------------------------------------------ */
static void test_token_redaction_and_url_security(void)
{
    const char *secret_tok = "db_secret_987654321_token";
    char url[DATABULL_URL_MAX_LEN] = {0};
    char auth_hdr[DATABULL_AUTH_HEADER_MAX_LEN] = {0};

    /* 只允许裸代码 (4-8 字符)，禁止带 SSE: 前缀 */
    assert(databull_symbol_is_valid("000001"));
    assert(!databull_symbol_is_valid("SSE:000001"));
    assert(!databull_symbol_is_valid("001"));
    assert(!databull_symbol_is_valid("123456789"));
    assert(databull_tick_type_is_valid("index"));
    assert(databull_tick_type_is_valid("stock"));
    assert(!databull_tick_type_is_valid("crypto"));

    assert(databull_http_build_url("000001", "index", url, sizeof(url)));
    assert(strcmp(url, "https://api.databull.cn/cn/stock/tick?symbol=000001&tick_type=index") == 0);
    assert(strstr(url, secret_tok) == NULL);

    assert(databull_token_is_valid(secret_tok));
    assert(!databull_token_is_valid(""));
    assert(!databull_token_is_valid("bad token\n"));

    assert(databull_http_build_auth_header(secret_tok, auth_hdr, sizeof(auth_hdr)));
    assert(strcmp(auth_hdr, "Bearer db_secret_987654321_token") == 0);

    char raw_log[256];
    snprintf(raw_log, sizeof(raw_log), "Authorization: Bearer %s failed", secret_tok);
    char safe_log[256] = {0};
    databull_redact_token(raw_log, secret_tok, safe_log, sizeof(safe_log));
    assert(strstr(safe_log, secret_tok) == NULL);
    assert(strcmp(safe_log, "Authorization: Bearer *** failed") == 0);

    /* settings_store.c 兼容回归校验 */
    assert(market_instrument_is_valid("SSE:000001"));
    assert(!market_instrument_is_valid("000001"));
}

int main(void)
{
    test_tick_json_parse_calc_and_colors();
    test_http_errors_nvs_cache_and_snapshot_states();
    test_refresh_scheduler_rules();
    test_token_redaction_and_url_security();
    printf("test_market_stage4 (23+ DataBull MVP assertions): ALL PASSED\n");
    return 0;
}
