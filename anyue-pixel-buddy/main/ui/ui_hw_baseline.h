#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 创建第二阶段完整 BSP 硬件基线仪表盘与系统设置入口（需在持有 board_display_lock 时调用）
 */
void ui_hw_baseline_create(void);

#ifdef __cplusplus
}
#endif
