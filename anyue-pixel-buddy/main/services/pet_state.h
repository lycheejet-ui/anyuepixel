#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#include "pet_anim_data.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PET_MOOD_MAX            100U
#define PET_INTERACTIONS_PER_LEVEL 50U
#define PET_LEVEL_MAX           20U

/**
 * @brief 宠物状态快照
 */
typedef struct {
    pet_anim_id_t anim;      /*!< 当前应播放的动画 */
    uint32_t seq;            /*!< 动画序号，变化即表示需要从头播放 */
    uint8_t mood;            /*!< 心情 0~100 */
    uint8_t level;           /*!< 等级 1~20，由累计互动次数推导 */
    uint32_t interactions;   /*!< 累计互动次数 */
    bool dirty;              /*!< 是否有尚未写入 NVS 的变更 */
} pet_snapshot_t;

/**
 * @brief 初始化宠物状态并从 NVS 载入持久化数据
 */
esp_err_t pet_state_init(void);

/**
 * @brief 周期驱动（建议 200 ms 调用一次）
 *
 * 负责：瞬时状态到期回落、久置入睡、低电量覆盖、随机眨眼、批量持久化。
 *
 * @param battery_pct 电量百分比，<0 表示未知
 * @param charging    是否正在充电
 */
void pet_state_tick(int battery_pct, bool charging);

/**
 * @brief 轻触互动
 */
void pet_state_on_tap(void);

/**
 * @brief 滑动互动
 */
void pet_state_on_swipe(void);

/**
 * @brief 摇晃互动（由 UI 层检测加速度后调用）
 */
void pet_state_on_shake(void);

/**
 * @brief 读取状态快照
 */
void pet_state_get(pet_snapshot_t *out);

/**
 * @brief 立即把待写入数据落盘（关机前可调用）
 */
esp_err_t pet_state_flush(void);

#ifdef __cplusplus
}
#endif
