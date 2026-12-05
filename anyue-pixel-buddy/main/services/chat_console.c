#include "chat_console.h"

#include "sdkconfig.h"

#if CONFIG_ANYUE_CHAT_DEV_CONSOLE

#include <stdio.h>
#include <string.h>

#include "chat_config.h"
#include "chat_service.h"
#include "esp_console.h"
#include "esp_log.h"

static const char *TAG = "chat_console";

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

esp_err_t chat_console_init(void)
{
    esp_console_repl_t *repl = NULL;
    esp_console_repl_config_t repl_cfg = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    repl_cfg.prompt = "anyue>";
    repl_cfg.max_cmdline_length = 512; /* 留足 UTF-8 文本空间（chat.send 上限 383 字节） */
    repl_cfg.task_stack_size = 8192;
    repl_cfg.task_priority = 3;

    esp_err_t err;
#if defined(CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG) && CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
    /* 板载原生 USB-Serial-JTAG：与日志同一端口，monitor 内可直接输入 */
    esp_console_dev_usb_serial_jtag_config_t dev_cfg =
        ESP_CONSOLE_DEV_USB_SERIAL_JTAG_CONFIG_DEFAULT();
    err = esp_console_new_repl_usb_serial_jtag(&dev_cfg, &repl_cfg, &repl);
    const char *backend = "USB-Serial-JTAG";
#else
    esp_console_dev_uart_config_t dev_cfg = ESP_CONSOLE_DEV_UART_CONFIG_DEFAULT();
    err = esp_console_new_repl_uart(&dev_cfg, &repl_cfg, &repl);
    const char *backend = "UART";
#endif

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "控制台初始化失败(%s): %s", backend, esp_err_to_name(err));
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

    ESP_ERROR_CHECK(esp_console_cmd_register(&send_cmd));
    ESP_ERROR_CHECK(esp_console_cmd_register(&clear_cmd));
    ESP_ERROR_CHECK(esp_console_cmd_register(&state_cmd));
    ESP_ERROR_CHECK(esp_console_register_help_command());

    err = esp_console_start_repl(repl);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "控制台启动失败: %s", esp_err_to_name(err));
        return err;
    }

    ESP_LOGI(TAG, "开发控制台就绪(%s)：chat.send / chat.clear / chat.state", backend);
    return ESP_OK;
}

#else /* !CONFIG_ANYUE_CHAT_DEV_CONSOLE */

esp_err_t chat_console_init(void)
{
    return ESP_OK;
}

#endif
