#include "api_portal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api_config.h"
#include "chat_config.h"
#include "weather_service.h"
#include "esp_err.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "api_portal";

static bool s_active;
static httpd_handle_t s_server;
static char s_ssid[32];
static char s_pass[16];
static char s_token[17];
static bool s_netif_created;

const char *api_portal_ssid(void) { return s_ssid; }
const char *api_portal_password(void) { return s_pass; }
const char *api_portal_url(void) { return "http://192.168.4.1"; }
bool api_portal_is_active(void) { return s_active; }

static void make_password(char *out, size_t cap)
{
    static const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    size_t n = (cap > 13U) ? 12U : cap - 1U;
    for (size_t i = 0; i < n; i++) {
        out[i] = alphabet[esp_random() % (sizeof(alphabet) - 1U)];
    }
    out[n] = '\0';
}

static void make_token(char *out, size_t cap)
{
    static const char hex[] = "0123456789abcdef";
    size_t n = (cap > 17U) ? 16U : cap - 1U;
    for (size_t i = 0; i < n; i++) {
        out[i] = hex[esp_random() & 0x0FU];
    }
    out[n] = '\0';
}

static const char k_html[] =
"<!doctype html><html><head><meta charset='utf-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>ANYUE API</title><style>"
"body{font-family:-apple-system,Roboto,sans-serif;background:#0b1620;color:#faf7f0;margin:0;padding:16px}"
"h1{font-size:20px;margin:8px 0 16px}.c{background:#162433;border:1px solid #243447;border-radius:14px;padding:14px;margin:12px 0}"
".n{font-size:16px;font-weight:600;margin-bottom:8px}.s{font-size:12px;color:#94a3b8;margin-bottom:10px}"
"input{width:100%;box-sizing:border-box;background:#0f1b26;border:1px solid #2f455c;color:#faf7f0;border-radius:8px;padding:10px;margin:6px 0;font-size:14px}"
"button{background:#ed0006;color:#fff;border:0;border-radius:8px;padding:10px 14px;font-size:14px;margin-top:6px}"
"button.g{background:#1d2a38;border:1px solid #6ed3c5}.msg{font-size:13px;margin-top:8px;color:#7cffd6}"
"</style></head><body><h1>ANYUE Pixel Buddy API</h1>"
"<div class='s'>连接测试可能产生少量 API 费用；Key 不会回显。</div><div id='list'></div>"
"<script>const TOKEN='__TOKEN__';const SVC=['weather','stock','asr','chat','tts'];"
"const NAME={weather:'天气 Weather',stock:'股票 Stock',asr:'语音识别 ASR',chat:'对话 Chat',tts:'语音合成 TTS'};function esc(v){return String(v).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/\x22/g,'&quot;').replace(/\x27/g,'&#39;');}"
"async function load(){const r=await fetch('/api/status',{headers:{'X-Token':TOKEN}});const j=await r.json();"
"document.getElementById('list').innerHTML=j.map((x,i)=>`<div class='c'><div class='n'>${NAME[x.name]}</div>"
"<div class='s'>${x.configured?'已配置':'未配置'} · ${esc(x.endpoint)}</div>"
"<input id='k${i}' placeholder='新 API Key（留空保持不变）'>"
"<input id='e${i}' value='${esc(x.endpoint)}' placeholder='Endpoint'>"
"<input id='m${i}' value='${esc(x.model)}' placeholder='Model（可留空）'>"
"<button onclick='save(${i})'>测试并保存</button>"
"<div class='msg' id='r${i}'></div></div>`).join('');}"
"async function save(i){const r=document.getElementById('r'+i);r.textContent='测试中…';"
"const body='key='+encodeURIComponent(document.getElementById('k'+i).value)+"
"'&endpoint='+encodeURIComponent(document.getElementById('e'+i).value)+"
"'&model='+encodeURIComponent(document.getElementById('m'+i).value);"
"const x=await fetch('/api/save?svc='+SVC[i],{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded','X-Token':TOKEN},body});"
"const j=await x.json();r.textContent=j.ok?'测试通过，已保存':'失败：'+j.error;if(j.ok)setTimeout(load,800);}"
"load();</script></body></html>";

static bool token_ok(httpd_req_t *req)
{
    char buf[32];
    if (httpd_req_get_hdr_value_str(req, "X-Token", buf, sizeof(buf)) != ESP_OK) {
        return false;
    }
    return strcmp(buf, s_token) == 0;
}

static int http_call(const char *method, const char *url, const char *key,
                     const char *body, const char *ctype,
                     char *out, size_t out_cap, char *ct_out, size_t ct_cap)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .method = strcmp(method, "POST") == 0 ? HTTP_METHOD_POST : HTTP_METHOD_GET,
        .timeout_ms = 15000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size_tx = 2048,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (c == NULL) {
        return -1;
    }
    if (key != NULL && key[0] != '\0') {
        char auth[API_CFG_KEY_MAX + 16];
        snprintf(auth, sizeof(auth), "Bearer %s", key);
        esp_http_client_set_header(c, "Authorization", auth);
    }
    if (body != NULL) {
        esp_http_client_set_header(c, "Content-Type", ctype != NULL ? ctype : "application/json");
        esp_http_client_set_post_field(c, body, (int)strlen(body));
    }
    int status = -1;
    if (esp_http_client_perform(c) == ESP_OK) {
        status = esp_http_client_get_status_code(c);
        if (ct_out != NULL) {
            char *hv = NULL;
            if (esp_http_client_get_header(c, "Content-Type", &hv) == ESP_OK && hv != NULL) {
                snprintf(ct_out, ct_cap, "%s", hv);
            }
        }
        if (out != NULL && out_cap > 0U) {
            int r = esp_http_client_read_response(c, out, (int)out_cap - 1);
            if (r > 0) {
                out[r] = '\0';
            } else {
                out[0] = '\0';
            }
        }
    }
    esp_http_client_cleanup(c);
    return status;
}

static bool test_service(api_svc_t svc, const api_cfg_t *cfg, char *err, size_t err_cap)
{
    char body[512];
    char out[512] = {0};
    char ct[96] = {0};
    int status = -1;

    if (svc == API_SVC_CHAT) {
        snprintf(body, sizeof(body),
                 "{\"model\":\"%s\",\"messages\":[{\"role\":\"user\",\"content\":\"ping\"}],"
                 "\"max_tokens\":4,\"stream\":false}",
                 cfg->model[0] ? cfg->model : "deepseek-chat");
        status = http_call("POST", cfg->endpoint, cfg->key, body, "application/json",
                           out, sizeof(out), ct, sizeof(ct));
        if (status == 200) return true;
    } else if (svc == API_SVC_TTS) {
        snprintf(body, sizeof(body),
                 "{\"text\":\"你好\",\"voice_id\":\"%s\",\"format\":\"pcm\"}",
                 cfg->model[0] ? cfg->model : "stella");
        status = http_call("POST", cfg->endpoint, cfg->key, body, "application/json",
                           out, sizeof(out), ct, sizeof(ct));
        if (status == 200 && strstr(ct, "audio") != NULL) return true;
    } else if (svc == API_SVC_WEATHER) {
        char url[512];
        snprintf(url, sizeof(url), "%s?appKey=%s&lon=113.26&lat=23.13",
                 cfg->endpoint, cfg->key);
        status = http_call("GET", url, NULL, NULL, NULL, out, sizeof(out), ct, sizeof(ct));
        if (status == 200) return true;
    } else if (svc == API_SVC_STOCK) {
        char url[512];
        snprintf(url, sizeof(url), "%s?symbol=SSE:000001&tick_type=index", cfg->endpoint);
        status = http_call("GET", url, cfg->key, NULL, NULL, out, sizeof(out), ct, sizeof(ct));
        if (status == 200) return true;
    } else if (svc == API_SVC_ASR) {
        /* 0.3 s 静音 WAV，验证鉴权与协议，不保证识别内容 */
        const size_t samples = 4800U;
        size_t wav_len = 44U + samples * 2U;
        uint8_t *wav = (uint8_t *)malloc(wav_len);
        if (wav == NULL) {
            snprintf(err, err_cap, "内存不足");
            return false;
        }
        memset(wav, 0, wav_len);
        memcpy(wav, "RIFF", 4); *(uint32_t *)(wav + 4) = (uint32_t)(wav_len - 8U);
        memcpy(wav + 8, "WAVEfmt ", 8); *(uint32_t *)(wav + 16) = 16U;
        *(uint16_t *)(wav + 20) = 1U; *(uint16_t *)(wav + 22) = 1U;
        *(uint32_t *)(wav + 24) = 16000U; *(uint32_t *)(wav + 28) = 32000U;
        *(uint16_t *)(wav + 32) = 2U; *(uint16_t *)(wav + 34) = 16U;
        memcpy(wav + 36, "data", 4); *(uint32_t *)(wav + 40) = (uint32_t)(samples * 2U);

        char head[256];
        int hn = snprintf(head, sizeof(head),
                          "--BOUND\r\nContent-Disposition: form-data; name=\"file\"; "
                          "filename=\"test.wav\"\r\nContent-Type: audio/wav\r\n\r\n");
        char tail[32];
        int tn = snprintf(tail, sizeof(tail), "\r\n--BOUND--\r\n");
        size_t total = (size_t)hn + wav_len + (size_t)tn;
        uint8_t *mp = (uint8_t *)malloc(total);
        if (mp == NULL) {
            free(wav);
            snprintf(err, err_cap, "内存不足");
            return false;
        }
        memcpy(mp, head, hn); memcpy(mp + hn, wav, wav_len); memcpy(mp + hn + wav_len, tail, tn);
        free(wav);

        esp_http_client_config_t c = {
            .url = cfg->endpoint, .method = HTTP_METHOD_POST, .timeout_ms = 20000,
            .crt_bundle_attach = esp_crt_bundle_attach, .buffer_size_tx = 4096,
        };
        esp_http_client_handle_t cl = esp_http_client_init(&c);
        if (cl == NULL) { free(mp); snprintf(err, err_cap, "初始化失败"); return false; }
        char auth[API_CFG_KEY_MAX + 16];
        snprintf(auth, sizeof(auth), "Bearer %s", cfg->key);
        esp_http_client_set_header(cl, "Authorization", auth);
        esp_http_client_set_header(cl, "Content-Type", "multipart/form-data; boundary=BOUND");
        esp_http_client_open(cl, (int)total);
        esp_http_client_write(cl, (const char *)mp, (int)total);
        free(mp);
        esp_http_client_fetch_headers(cl);
        status = esp_http_client_get_status_code(cl);
        esp_http_client_close(cl);
        esp_http_client_cleanup(cl);
        if (status == 200) return true;
    }

    snprintf(err, err_cap, "HTTP %d", status);
    return false;
}

static esp_err_t h_status(httpd_req_t *req)
{
    if (!token_ok(req)) {
        httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "token");
        return ESP_FAIL;
    }
    char json[1536];
    size_t used = 0U;
    used += snprintf(json + used, sizeof(json) - used, "[");
    for (int i = 0; i < API_SVC_COUNT; i++) {
        api_cfg_t c;
        api_config_get((api_svc_t)i, &c);
        used += snprintf(json + used, sizeof(json) - used,
                         "%s{\"name\":\"%s\",\"configured\":%s,"
                         "\"endpoint\":\"%s\",\"model\":\"%s\"}",
                         i ? "," : "", api_config_service_name((api_svc_t)i),
                         c.key[0] ? "true" : "false", c.endpoint, c.model);
        if (used >= sizeof(json) - 8U) break;
    }
    snprintf(json + used, sizeof(json) - used, "]");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, json);
}

static void url_decode(char *s)
{
    char *o = s;
    for (char *p = s; *p; p++) {
        if (*p == '%' && p[1] && p[2]) {
            char h[3] = {p[1], p[2], 0};
            char *end = NULL;
            long v = strtol(h, &end, 16);
            if (end == h + 2 && v >= 0x20 && v != 0x7F) {
                *o++ = (char)v;
            }
            p += 2;
        } else if (*p == '+') {
            *o++ = ' ';
        } else if ((unsigned char)*p >= 0x20 && (unsigned char)*p != 0x7F) {
            *o++ = *p;
        }
    }
    *o = '\0';
}

static bool form_value(const char *body, const char *name, char *out, size_t cap)
{
    char pat[32];
    snprintf(pat, sizeof(pat), "%s=", name);
    const char *p = strstr(body, pat);
    if (p == NULL) return false;
    p += strlen(pat);
    const char *end = strchr(p, '&');
    size_t n = end ? (size_t)(end - p) : strlen(p);
    if (n >= cap) n = cap - 1U;
    memcpy(out, p, n);
    out[n] = '\0';
    url_decode(out);
    return true;
}

static esp_err_t h_save(httpd_req_t *req)
{
    if (!token_ok(req)) {
        httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "token");
        return ESP_FAIL;
    }
    char q[32];
    char svc_name[16] = {0};
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK ||
        httpd_query_key_value(q, "svc", svc_name, sizeof(svc_name)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "svc");
        return ESP_FAIL;
    }
    int svc = -1;
    for (int i = 0; i < API_SVC_COUNT; i++) {
        if (strcmp(svc_name, api_config_service_name((api_svc_t)i)) == 0) svc = i;
    }
    if (svc < 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "svc");
        return ESP_FAIL;
    }
    char body[1024];
    if (req->content_len >= sizeof(body)) {
        httpd_resp_send_err(req, HTTPD_413_CONTENT_TOO_LARGE, "body");
        return ESP_FAIL;
    }
    size_t received = 0U;
    while (received < req->content_len) {
        int n = httpd_req_recv(req, body + received, req->content_len - received);
        if (n <= 0) {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "body");
            return ESP_FAIL;
        }
        received += (size_t)n;
    }
    body[received] = '\0';

    api_cfg_t cfg;
    api_config_get((api_svc_t)svc, &cfg);
    char key[API_CFG_KEY_MAX] = {0};
    char ep[API_CFG_ENDPOINT_MAX] = {0};
    char model[API_CFG_MODEL_MAX] = {0};
    if (form_value(body, "key", key, sizeof(key)) && key[0]) {
        snprintf(cfg.key, sizeof(cfg.key), "%s", key);
    }
    if (form_value(body, "endpoint", ep, sizeof(ep)) && ep[0]) {
        snprintf(cfg.endpoint, sizeof(cfg.endpoint), "%s", ep);
    }
    if (form_value(body, "model", model, sizeof(model))) {
        snprintf(cfg.model, sizeof(cfg.model), "%s", model);
    }
    if (cfg.key[0] == '\0') {
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Key 为空\"}");
    }
    if (strncmp(cfg.endpoint, "https://", 8) != 0) {
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Endpoint 必须是 https://\"}");
    }

    char err[64] = {0};
    bool ok = test_service((api_svc_t)svc, &cfg, err, sizeof(err));
    if (!ok) {
        char json[160];
        snprintf(json, sizeof(json), "{\"ok\":false,\"error\":\"%s\"}", err);
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, json);
    }
    esp_err_t e = api_config_save((api_svc_t)svc, &cfg);
    if (e != ESP_OK) {
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"NVS 写入失败\"}");
    }
    if (svc == API_SVC_CHAT) {
        chat_set_model(cfg.model);
    } else if (svc == API_SVC_WEATHER) {
        weather_service_request_refresh_if_stale();
    }
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static esp_err_t h_root(httpd_req_t *req)
{
    char *page = (char *)malloc(sizeof(k_html) + 32U);
    if (page == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "mem");
    }
    const char *p = strstr(k_html, "__TOKEN__");
    if (p == NULL) {
        snprintf(page, sizeof(k_html) + 32U, "%s", k_html);
    } else {
        size_t pre = (size_t)(p - k_html);
        memcpy(page, k_html, pre);
        snprintf(page + pre, sizeof(k_html) + 32U - pre, "%s%s", s_token, p + 9);
    }
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    esp_err_t e = httpd_resp_sendstr(req, page);
    free(page);
    return e;
}

static void portal_stop_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(150));
    api_portal_stop();
    vTaskDelete(NULL);
}

static esp_err_t h_exit(httpd_req_t *req)
{
    if (!token_ok(req)) {
        httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "token");
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    xTaskCreate(portal_stop_task, "api_stop", 3072, NULL, 4, NULL);
    return ESP_OK;
}

esp_err_t api_portal_start(void)
{
    if (s_active) {
        return ESP_OK;
    }
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(s_ssid, sizeof(s_ssid), "ANYUE-Setup-%02X%02X", mac[4], mac[5]);
    make_password(s_pass, sizeof(s_pass));
    make_token(s_token, sizeof(s_token));

    if (!s_netif_created) {
        if (esp_netif_create_default_wifi_ap() == NULL) {
            return ESP_FAIL;
        }
        s_netif_created = true;
    }
    if (esp_wifi_set_mode(WIFI_MODE_APSTA) != ESP_OK) {
        return ESP_FAIL;
    }

    wifi_config_t ap = {0};
    snprintf((char *)ap.ap.ssid, sizeof(ap.ap.ssid), "%s", s_ssid);
    ap.ap.ssid_len = strlen(s_ssid);
    snprintf((char *)ap.ap.password, sizeof(ap.ap.password), "%s", s_pass);
    ap.ap.channel = 6;
    ap.ap.max_connection = 1;
    ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
    if (esp_wifi_set_config(WIFI_IF_AP, &ap) != ESP_OK) {
        return ESP_FAIL;
    }

    httpd_config_t hc = HTTPD_DEFAULT_CONFIG();
    hc.server_port = 80;
    hc.max_open_sockets = 3;
    hc.max_uri_handlers = 8;
    hc.lru_purge_enable = true;
    if (httpd_start(&s_server, &hc) != ESP_OK) {
        s_server = NULL;
        return ESP_FAIL;
    }
    httpd_uri_t u_root = { .uri = "/", .method = HTTP_GET, .handler = h_root };
    httpd_uri_t u_status = { .uri = "/api/status", .method = HTTP_GET, .handler = h_status };
    httpd_uri_t u_save = { .uri = "/api/save", .method = HTTP_POST, .handler = h_save };
    httpd_uri_t u_exit = { .uri = "/api/exit", .method = HTTP_POST, .handler = h_exit };
    httpd_register_uri_handler(s_server, &u_root);
    httpd_register_uri_handler(s_server, &u_status);
    httpd_register_uri_handler(s_server, &u_save);
    httpd_register_uri_handler(s_server, &u_exit);

    s_active = true;
    ESP_LOGI(TAG, "API 配置热点已启动: %s / %s", s_ssid, api_portal_url());
    return ESP_OK;
}

void api_portal_stop(void)
{
    if (!s_active && s_server == NULL) {
        return;
    }
    if (s_server != NULL) {
        httpd_stop(s_server);
        s_server = NULL;
    }
    esp_wifi_set_mode(WIFI_MODE_STA);
    s_active = false;
    memset(s_token, 0, sizeof(s_token));
    ESP_LOGI(TAG, "API 配置热点已关闭");
}
