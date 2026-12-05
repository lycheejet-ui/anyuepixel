#pragma once

/*
 * 语音流水线 V2+V3：按住说话 → ASR → V1 Chat → TTS → ES8311 播放
 *
 * - 单一后台任务串行执行，天然保证半双工；
 * - 录音/播放大缓冲全部 PSRAM，任务栈不放大数组；
 * - 播放中再次按下立即打断并进入新一轮录音；
 * - 不修改 V1 Chat Service，只通过其公开快照接口取结果。
 */

#include <stdbool.h>

#include "esp_err.h"
#include "voice_logic.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t voice_pipeline_init(void);

/** 按下麦克风：打断当前播报并开始录音 */
void voice_pipeline_start_listening(void);

/** 松开：结束录音并提交 ASR → Chat → TTS */
void voice_pipeline_stop_and_submit(void);

/** 取消当前录音/请求/播报（切页或失活） */
void voice_pipeline_cancel(void);

void voice_pipeline_get_snapshot(voice_snapshot_t *out);

/** UI 周期驱动：成功/错误态静默后归位 IDLE */
void voice_pipeline_tick(void);

bool voice_pipeline_is_active(void);

/** 打印最近一次交互的阶段时间线（录音/ASR/Chat/TTS/播放） */
void voice_pipeline_dump_trace(void);

#ifdef __cplusplus
}
#endif
