#include "assistant_ui_adapter.h"

#include <stdio.h>
#include <string.h>

#include "sdkconfig.h"

#if CONFIG_ANYUE_VOICE_V2

#include "voice_pipeline.h"

bool assistant_ui_is_text_mode(void)
{
    return false;
}

void assistant_ui_get_snapshot(voice_snapshot_t *out)
{
    voice_pipeline_get_snapshot(out);
}

void assistant_ui_on_enter(void)
{
}

void assistant_ui_on_leave(void)
{
    voice_pipeline_cancel();
}

void assistant_ui_tick(void)
{
    voice_pipeline_tick();
}

void assistant_ui_ptt_press(void)
{
    voice_pipeline_start_listening();
}

void assistant_ui_ptt_release(void)
{
    voice_pipeline_stop_and_submit();
}

void assistant_ui_ptt_cancel(void)
{
    voice_pipeline_cancel();
}

#elif CONFIG_ANYUE_CHAT_V1

#include "chat_service.h"

static void set_title(voice_snapshot_t *out, const char *text)
{
    snprintf(out->display_title, sizeof(out->display_title), "%s", text);
}

static void set_summary(voice_snapshot_t *out, const char *text)
{
    snprintf(out->display_summary, sizeof(out->display_summary), "%s", text);
}

bool assistant_ui_is_text_mode(void)
{
    return true;
}

void assistant_ui_get_snapshot(voice_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));

    chat_snapshot_t chat;
    chat_service_get_snapshot(&chat);

    out->state_seq = chat.seq;
    out->live_rms = 0U;
    out->has_pending_action = false;
    out->pending_action_type = VOICE_ACTION_NONE;
    out->tts_failed = false;

    switch (chat.state) {
    case CHAT_STATE_SUCCESS:
        out->state = VOICE_STATE_SUCCESS;
        set_title(out, "笑虾虾");
        set_summary(out, chat.screen_summary);
        break;
    case CHAT_STATE_CONNECTING:
    case CHAT_STATE_THINKING:
        out->state = VOICE_STATE_THINKING;
        set_title(out, "笑虾虾");
        set_summary(out, chat_state_text(chat.state));
        break;
    case CHAT_STATE_IDLE:
        out->state = VOICE_STATE_IDLE;
        set_title(out, "笑虾虾");
        set_summary(out, "准备就绪");
        break;
    case CHAT_STATE_CANCELLED:
        out->state = VOICE_STATE_IDLE;
        set_title(out, "笑虾虾");
        set_summary(out, "已取消");
        break;
    case CHAT_STATE_NOT_CONFIGURED:
        out->state = VOICE_STATE_ERROR;
        set_title(out, "未配置");
        set_summary(out, "请填写 deepseek_secrets.h");
        break;
    case CHAT_STATE_WAITING_FOR_WIFI:
        out->state = VOICE_STATE_ERROR;
        set_title(out, "等待联网");
        set_summary(out, "联网后即可提问");
        break;
    case CHAT_STATE_CONTENT_FILTERED:
        out->state = VOICE_STATE_ERROR;
        set_title(out, "暂时不能回答");
        set_summary(out, "换个话题试试");
        break;
    case CHAT_STATE_RATE_LIMITED:
        out->state = VOICE_STATE_ERROR;
        set_title(out, "请求太频繁");
        set_summary(out, "稍等一会再问");
        break;
    case CHAT_STATE_INSUFFICIENT_BALANCE:
        out->state = VOICE_STATE_ERROR;
        set_title(out, "余额不足");
        set_summary(out, "请充值后再试");
        break;
    case CHAT_STATE_AUTH_ERROR:
        out->state = VOICE_STATE_ERROR;
        set_title(out, "密钥无效");
        set_summary(out, "请检查 API Key");
        break;
    case CHAT_STATE_PERMISSION_ERROR:
        out->state = VOICE_STATE_ERROR;
        set_title(out, "无访问权限");
        set_summary(out, "请检查账号权限");
        break;
    case CHAT_STATE_PARSE_ERROR:
        out->state = VOICE_STATE_ERROR;
        set_title(out, "回答格式异常");
        set_summary(out, "请再问一次");
        break;
    case CHAT_STATE_ERROR:
    default:
        out->state = VOICE_STATE_ERROR;
        set_title(out, "出了点问题");
        set_summary(out, "检查网络后再试");
        break;
    }
}

void assistant_ui_on_enter(void)
{
    /* V1 文字模式不自动发起请求，等待串口 chat.send */
}

void assistant_ui_on_leave(void)
{
    chat_service_cancel();
}

void assistant_ui_tick(void)
{
}

/* V1 文字模式：麦克风隐藏，PTT 不生效 */
void assistant_ui_ptt_press(void)
{
}

void assistant_ui_ptt_release(void)
{
}

void assistant_ui_ptt_cancel(void)
{
}

#else /* !CONFIG_ANYUE_CHAT_V1 */

#include "voice_service.h"

bool assistant_ui_is_text_mode(void)
{
    return false;
}

void assistant_ui_get_snapshot(voice_snapshot_t *out)
{
    voice_service_get_snapshot(out);
}

void assistant_ui_on_enter(void)
{
}

void assistant_ui_on_leave(void)
{
    voice_service_cancel();
}

void assistant_ui_tick(void)
{
    voice_service_tick();
}

void assistant_ui_ptt_press(void)
{
    voice_service_start_listening();
}

void assistant_ui_ptt_release(void)
{
    voice_service_stop_and_submit();
}

void assistant_ui_ptt_cancel(void)
{
    voice_service_cancel();
}

#endif
