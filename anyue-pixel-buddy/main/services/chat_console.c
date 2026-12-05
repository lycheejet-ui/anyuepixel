#include "chat_console.h"

#include "sdkconfig.h"

#if CONFIG_ANYUE_CHAT_DEV_CONSOLE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "chat_config.h"
#include "chat_service.h"
#include "esp_console.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#if CONFIG_ANYUE_VOICE_V2
#include "board_audio.h"
#include "deepseek_tts.h"
#include "tts_protocol.h"
#include "voice_pipeline.h"
#endif

static const char *TAG = "chat_console";

#define CONSOLE_LINE_MAX 512U
#define CONSOLE_PROMPT   "anyue> "

static int cmd_chat_send(int argc, char **argv)
{
    if (argc < 2) {
        printf("用法: chat.send <文本>\n");
        return 1;
    }

    char text[CHAT_MAX_USER_BYTES];
    size_t used = 0U;
    text[0] = '\0';

    for (int i = 1; i < argc; i++) {
        size_t n = strlen(argv[i]);
        size_t sep = (i > 1) ? 1U : 0U;
        if (used + n + sep + 1U >= sizeof(text)) {
            printf("错误: 文本过长（上限 %u 字节）\n", (unsigned)(CHAT_MAX_USER_BYTES - 1U));
            return 1;
        }
        if (sep > 0U) {
            text[used++] = ' ';
        }
        memcpy(text + used, argv[i], n);
        used += n;
        text[used] = '\0';
    }

    esp_err_t err = chat_service_submit_text(text);
    if (err == ESP_OK) {
        printf("已提交，等待屏幕显示结果（历史 %u 轮上限）\n",
               (unsigned)CHAT_HISTORY_TURNS);
        return 0;
    }
    if (err == ESP_ERR_INVALID_STATE) {
        printf("上一条还在处理中，请稍候\n");
        return 1;
    }
    printf("提交失败: %s\n", esp_err_to_name(err));
    return 1;
}

static int cmd_chat_clear(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    chat_service_clear_conversation();
    printf("已请求清空上下文\n");
    return 0;
}

static int cmd_chat_state(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    chat_snapshot_t snap;
    chat_service_get_snapshot(&snap);
    printf("state=%s configured=%d http=%d history=%u busy=%d\n",
           chat_state_name(snap.state),
           chat_service_is_configured() ? 1 : 0,
           snap.http_status,
           (unsigned)snap.history_turns,
           snap.busy ? 1 : 0);
    printf("tokens last=%u/%u/%u total=%u/%u/%u\n",
           (unsigned)snap.last_usage.prompt_tokens,
           (unsigned)snap.last_usage.completion_tokens,
           (unsigned)snap.last_usage.total_tokens,
           (unsigned)snap.total_usage.prompt_tokens,
           (unsigned)snap.total_usage.completion_tokens,
           (unsigned)snap.total_usage.total_tokens);
    return 0;
}

#if CONFIG_ANYUE_VOICE_V2
/* 开发用：直接把一段文字合成语音并播放，验证 TTS 与 ES8311 链路 */
static int cmd_voice_say(int argc, char **argv)
{
    if (argc < 2) {
        printf("用法: voice.say <文本>\n");
        return 1;
    }

    char text[TTS_MAX_TEXT_BYTES];
    size_t used = 0U;
    text[0] = '\0';
    for (int i = 1; i < argc; i++) {
        size_t n = strlen(argv[i]);
        size_t sep = (i > 1) ? 1U : 0U;
        if (used + n + sep + 1U >= sizeof(text)) {
            printf("错误: 文本过长\n");
            return 1;
        }
        if (sep > 0U) {
            text[used++] = ' ';
        }
        memcpy(text + used, argv[i], n);
        used += n;
        text[used] = '\0';
    }

    volatile bool stop = false;
    int16_t *pcm = NULL;
    size_t samples = 0U;
    esp_err_t err = deepseek_tts_synthesize(text, TTS_DEFAULT_VOICE, &pcm, &samples, &stop, NULL);
    if (err != ESP_OK || pcm == NULL || samples == 0U) {
        printf("TTS 失败: %s\n", esp_err_to_name(err));
        free(pcm);
        return 1;
    }

    printf("TTS 完成: %u samples @16k，开始播放...\n", (unsigned)samples);
    esp_err_t play = board_audio_play_pcm_mono(pcm, samples, &stop);
    free(pcm);
    printf("播放%s\n", play == ESP_OK ? "完成" : "失败");
    return play == ESP_OK ? 0 : 1;
}
#endif

static int cmd_voice_trace(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    voice_pipeline_dump_trace();
    return 0;
}

/* 预置问题：终端无法输入中文时的兜底验证入口 */static int cmd_chat_demo(int argc, char **argv)
{
    static const char *const k_demo[] = {
        "你好，你叫什么名字？",
        "你能做什么？",
        "刚才你说的功能里面，哪一个不需要联网？",
        "那你叫什么名字？",
    };
    static size_t s_index;
    (void)argc;
    (void)argv;

    const char *text = k_demo[s_index % (sizeof(k_demo) / sizeof(k_demo[0]))];
    s_index++;
    esp_err_t err = chat_service_submit_text(text);
    if (err == ESP_OK) {
        printf("已提交第 %u 条预置问题\n", (unsigned)s_index);
        return 0;
    }
    printf("提交失败: %s\n", esp_err_to_name(err));
    return 1;
}

/*
 * 自建行读取循环。
 *
 * 不使用 linenoise：其粘贴/按键分支在部分终端下会丢弃多字节 UTF-8，
 * 导致 chat.send 只收到命令名。这里按字节累积，>=0x20 的字节原样入行，
 * 中文可正常送达；Ctrl+U 清行，Ctrl+C 忽略。
 */
static void console_reader_task(void *arg)
{
    (void)arg;
    char line[CONSOLE_LINE_MAX];
    size_t len = 0U;

    printf("\n" CONSOLE_PROMPT);
    fflush(stdout);

    for (;;) {
        int c = fgetc(stdin);
        if (c == EOF) {
            clearerr(stdin);
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        if (c == '\r' || c == '\n') {
            if (len > 0U) {
                line[len] = '\0';
                printf("\n");
                fflush(stdout);
                int ret = 0;
                esp_err_t err = esp_console_run(line, &ret);
                if (err == ESP_ERR_NOT_FOUND) {
                    printf("Unrecognized command\n");
                } else if (err != ESP_OK) {
                    printf("命令执行失败: %s\n", esp_err_to_name(err));
                }
                len = 0U;
            }
            printf(CONSOLE_PROMPT);
            fflush(stdout);
            continue;
        }

        if (c == 0x15) { /* Ctrl+U：清空当前行 */
            len = 0U;
            printf("\r\x1b[K" CONSOLE_PROMPT);
            fflush(stdout);
            continue;
        }

        if (c == 0x08 || c == 0x7F) {
            if (len > 0U) {
                len--;
                printf("\b \b");
                fflush(stdout);
            }
            continue;
        }

        if (c >= 0x20 && len + 1U < sizeof(line)) {
            line[len++] = (char)c;
            fputc(c, stdout);
            fflush(stdout);
        }
    }
}

esp_err_t chat_console_init(void)
{
    esp_console_config_t cfg = ESP_CONSOLE_CONFIG_DEFAULT();
    cfg.max_cmdline_length = CONSOLE_LINE_MAX;
    cfg.max_cmdline_args = 12;
    cfg.hint_color = 39;

    esp_err_t err = esp_console_init(&cfg);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "控制台初始化失败: %s", esp_err_to_name(err));
        return err;
    }

    const esp_console_cmd_t send_cmd = {
        .command = "chat.send",
        .help = "提交一条文本给 DeepSeek（走正式 Chat Service）",
        .hint = "<文本>",
        .func = cmd_chat_send,
    };
    const esp_console_cmd_t clear_cmd = {
        .command = "chat.clear",
        .help = "清空 RAM 中的多轮上下文",
        .func = cmd_chat_clear,
    };
    const esp_console_cmd_t state_cmd = {
        .command = "chat.state",
        .help = "打印对话状态与 token 计数",
        .func = cmd_chat_state,
    };
    const esp_console_cmd_t demo_cmd = {
        .command = "chat.demo",
        .help = "依次提交 4 条预置中文问题（终端无法输入中文时使用）",
        .func = cmd_chat_demo,
    };
#if CONFIG_ANYUE_VOICE_V2
    const esp_console_cmd_t say_cmd = {
        .command = "voice.say",
        .help = "把一段文字合成为语音并从扬声器播放（验证 TTS/ES8311）",
        .hint = "<文本>",
        .func = cmd_voice_say,
    };
    const esp_console_cmd_t trace_cmd = {
        .command = "voice.trace",
        .help = "打印最近一次语音交互的阶段时间线",
        .func = cmd_voice_trace,
    };
#endif

    ESP_ERROR_CHECK(esp_console_cmd_register(&send_cmd));
    ESP_ERROR_CHECK(esp_console_cmd_register(&clear_cmd));
    ESP_ERROR_CHECK(esp_console_cmd_register(&state_cmd));
    ESP_ERROR_CHECK(esp_console_cmd_register(&demo_cmd));
#if CONFIG_ANYUE_VOICE_V2
    ESP_ERROR_CHECK(esp_console_cmd_register(&say_cmd));
    ESP_ERROR_CHECK(esp_console_cmd_register(&trace_cmd));
#endif
    ESP_ERROR_CHECK(esp_console_register_help_command());

    if (xTaskCreate(console_reader_task, "chat_con", 10240, NULL, 3, NULL) != pdPASS) {
        ESP_LOGW(TAG, "控制台任务创建失败");
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "开发控制台就绪：chat.send / chat.demo / chat.clear / chat.state");
    return ESP_OK;
}

#else /* !CONFIG_ANYUE_CHAT_DEV_CONSOLE */

esp_err_t chat_console_init(void)
{
    return ESP_OK;
}

#endif
