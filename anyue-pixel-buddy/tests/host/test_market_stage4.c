#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "market_logic.h"

static void test_identifiers_and_formatting(void)
{
    assert(market_instrument_is_valid("SSE:000001"));
    assert(market_instrument_is_valid("HKEX:00700"));
    assert(market_instrument_is_valid("NASDAQ:QCOM"));
    assert(market_instrument_is_valid("NYSE:BRK.B"));
    assert(!market_instrument_is_valid(NULL));
    assert(!market_instrument_is_valid("000001"));
    assert(!market_instrument_is_valid("sse:000001"));
    assert(!market_instrument_is_valid("SSE:"));
    assert(!market_instrument_is_valid("SSE:000001/../../bad"));

    assert(market_code_is_valid("600000"));
    assert(market_code_is_valid("QCOM"));
    assert(!market_code_is_valid(""));
    assert(!market_code_is_valid("600000&bad=1"));

    assert(strcmp(market_extract_symbol("SSE:000001"), "000001") == 0);
    assert(strcmp(market_extract_symbol("NASDAQ:QCOM"), "QCOM") == 0);

    char buf[40] = {0};
    assert(market_format_price(3387450, buf, sizeof(buf)) && strcmp(buf, "3387.45") == 0);
    assert(market_format_price(170730, buf, sizeof(buf)) && strcmp(buf, "170.73") == 0);
    assert(market_format_price(412596, buf, sizeof(buf)) && strcmp(buf, "412.60") == 0);
    assert(!market_format_price(-10, buf, sizeof(buf)));

    assert(market_format_delta(28450, 86, buf, sizeof(buf)) &&
           strcmp(buf, "+28.45 (+0.86%)") == 0);
    assert(market_format_delta(-2150, -124, buf, sizeof(buf)) &&
           strcmp(buf, "-2.15 (-1.24%)") == 0);
    assert(market_format_delta(0, 0, buf, sizeof(buf)) &&
           strcmp(buf, "0.00 (0.00%)") == 0);
}

static void test_market_color_schemes(void)
{
    assert(market_color_scheme_for("SSE:000001") == MARKET_SCHEME_CN_HK);
    assert(market_color_scheme_for("SZSE:300750") == MARKET_SCHEME_CN_HK);
    assert(market_color_scheme_for("HKEX:00700") == MARKET_SCHEME_CN_HK);
    assert(market_color_scheme_for("NASDAQ:QCOM") == MARKET_SCHEME_US);
    assert(market_color_scheme_for("NYSE:TSM") == MARKET_SCHEME_US);

    /* A股/港股红涨绿跌，美股绿涨红跌，平盘中性灰 */
    assert(market_delta_color_hex("SSE:000001", MARKET_DIR_UP) == MARKET_COLOR_RED);
    assert(market_delta_color_hex("SSE:000001", MARKET_DIR_DOWN) == MARKET_COLOR_GREEN);
    assert(market_delta_color_hex("HKEX:00700", MARKET_DIR_UP) == MARKET_COLOR_RED);
    assert(market_delta_color_hex("HKEX:00700", MARKET_DIR_DOWN) == MARKET_COLOR_GREEN);

    assert(market_delta_color_hex("NASDAQ:QCOM", MARKET_DIR_UP) == MARKET_COLOR_GREEN);
    assert(market_delta_color_hex("NASDAQ:QCOM", MARKET_DIR_DOWN) == MARKET_COLOR_RED);

    assert(market_delta_color_hex("SSE:000001", MARKET_DIR_FLAT) == MARKET_COLOR_FLAT);
    assert(market_delta_color_hex("NASDAQ:QCOM", MARKET_DIR_FLAT) == MARKET_COLOR_FLAT);
}

static void test_quote_and_lookup_json_parsing(void)
{
    const char *q_json =
        "{\"instrument\":\"SSE:000001\",\"name\":\"上证指数\","
        "\"last\":3387450,\"change\":12450,\"change_pct_bp\":37,"
        "\"market_open\":true,\"delayed\":false,\"quote_at\":1796054400}";
    api_quote_t q = {0};
    assert(market_parse_quote_json(q_json, strlen(q_json), &q));
    assert(strcmp(q.instrument, "SSE:000001") == 0);
    assert(strcmp(q.name, "上证指数") == 0);
    assert(q.last == 3387450);
    assert(q.change == 12450);
    assert(q.change_pct_bp == 37);
    assert(q.market_open && !q.delayed);
    assert(market_quote_direction(&q) == MARKET_DIR_UP);

    /* 浮点或缺失字段拒绝 */
    const char *float_q =
        "{\"instrument\":\"SSE:000001\",\"name\":\"上证指数\","
        "\"last\":3387.45,\"change\":12450,\"change_pct_bp\":37,"
        "\"market_open\":true,\"delayed\":false,\"quote_at\":1796054400}";
    assert(!market_parse_quote_json(float_q, strlen(float_q), &q));

    /* lookup 唯一结果 */
    const char *l_single =
        "{\"instrument\":\"SSE:600000\",\"name\":\"浦发银行\",\"ambiguous\":false}";
    market_lookup_result_t lr = {0};
    assert(market_parse_lookup_json(l_single, strlen(l_single), &lr));
    assert(!lr.ambiguous && strcmp(lr.single.instrument, "SSE:600000") == 0);

    /* lookup 歧义候选数组 */
    const char *l_ambig =
        "{\"ambiguous\":true,\"candidates\":["
        "{\"instrument\":\"SSE:600000\",\"name\":\"浦发银行\"},"
        "{\"instrument\":\"SZSE:000001\",\"name\":\"平安银行\"}"
        "]}";
    assert(market_parse_lookup_json(l_ambig, strlen(l_ambig), &lr));
    assert(lr.ambiguous && lr.candidate_count == 2U);
    assert(strcmp(lr.candidates[1].instrument, "SZSE:000001") == 0);

    /* 空 candidates 拒绝 */
    const char *l_empty = "{\"ambiguous\":true,\"candidates\":[]}";
    assert(!market_parse_lookup_json(l_empty, strlen(l_empty), &lr));
}

static void test_snapshot_state_and_badges(void)
{
    market_snapshot_t s;
    market_snapshot_init(&s, "SSE:000001", true);
    assert(market_derive_badge(&s) == MARKET_BADGE_LOADING);

    api_quote_t q = {
        .instrument = "SSE:000001",
        .name = "上证指数",
        .last = 3348260,
        .change = 28450,
        .change_pct_bp = 86,
        .market_open = true,
        .delayed = false,
        .quote_at = 1796054400LL,
    };

    market_snapshot_apply_fetch(&s, MARKET_FETCH_OK, 200, &q, 1796054410LL, 1000LL);
    assert(market_derive_badge(&s) == MARKET_BADGE_LIVE);

    q.delayed = true;
    market_snapshot_apply_fetch(&s, MARKET_FETCH_OK, 200, &q, 1796054410LL, 2000LL);
    assert(market_derive_badge(&s) == MARKET_BADGE_DELAYED);

    q.market_open = false;
    market_snapshot_apply_fetch(&s, MARKET_FETCH_OK, 200, &q, 1796054410LL, 3000LL);
    assert(market_derive_badge(&s) == MARKET_BADGE_CLOSED);

    /* 断网保留缓存并展示 缓存 */
    market_snapshot_refresh_derived(&s, false, 1796054420LL, 4000LL);
    assert(s.has_data && s.status == MARKET_STATUS_OFFLINE);
    assert(market_derive_badge(&s) == MARKET_BADGE_CACHED);
}

int main(void)
{
    test_identifiers_and_formatting();
    test_market_color_schemes();
    test_quote_and_lookup_json_parsing();
    test_snapshot_state_and_badges();
    printf("test_market_stage4: ALL PASSED\n");
    return 0;
}
