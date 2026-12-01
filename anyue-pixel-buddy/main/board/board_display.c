#include "board_display.h"
#include <string.h>
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_co5300.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "bsp/touch.h"
#include "esp_lv_adapter.h"

static const char *TAG = "board_display";

#define GRAM_CLEAR_STRIP_LINES  20

/*
 * 复用 Waveshare ESP32-S3-Touch-AMOLED-2.16 v2.0.1 验证过的 CO5300 寄存器序列，
 * 仅做一处冷启动防闪光调整：将 0x51 初始亮度设为 0x00（原 BSP 为 0xFF 满亮度）。
 * 面板在 0% 亮度下正常完成 0x29 (DISPON) 上电时序并接收 GRAM 清黑与纯黑首帧，
 * 避免未就绪写 GRAM 导致的雪花乱码，也避免开屏瞬间的满亮度白闪。
 */
static const co5300_lcd_init_cmd_t s_co5300_init_cmds[] = {
    {0x11, (uint8_t[]){0x00}, 0, 600}, /* Sleep out */

    {0xFE, (uint8_t[]){0x20}, 1, 0},
    {0x19, (uint8_t[]){0x10}, 1, 0},
    {0x1C, (uint8_t[]){0xA0}, 1, 0},

    {0xFE, (uint8_t[]){0x00}, 1, 0},
    {0xC4, (uint8_t[]){0x80}, 1, 0},
    {0x3A, (uint8_t[]){0x55}, 1, 0},
    {0x35, (uint8_t[]){0x00}, 1, 0},
    {0x53, (uint8_t[]){0x20}, 1, 0},
    {0x51, (uint8_t[]){0x00}, 1, 0},   /* 初始亮度为 0，在 0 发光纯黑态完成开屏时序 */
    {0x63, (uint8_t[]){0xFF}, 1, 0},
    {0x2A, (uint8_t[]){0x00, 0x00, 0x01, 0xDF}, 4, 0},
    {0x2B, (uint8_t[]){0x00, 0x00, 0x01, 0xDF}, 4, 0},
    {0x36, (uint8_t[]){0xA0}, 1, 0},
    {0x29, (uint8_t[]){0x00}, 0, 120}, /* Display ON at 0% brightness */
};

static esp_lcd_panel_handle_t s_panel = NULL;
static esp_lcd_panel_io_handle_t s_panel_io = NULL;
static esp_lcd_touch_handle_t s_touch = NULL;
static lv_display_t *s_disp = NULL;
static int s_brightness_percent = 0;
static bool s_display_enabled = false;

static int clamp_percent(int val, int min_val, int max_val)
{
    if (val < min_val) {
        return min_val;
    }
    if (val > max_val) {
        return max_val;
    }
    return val;
}

/* CO5300 要求局部刷屏起止坐标按 2 像素对齐（与 Waveshare BSP 一致） */
static void rounder_event_cb(lv_event_t *e)
{
    lv_area_t *area = (lv_area_t *)lv_event_get_param(e);
    uint16_t x1 = area->x1;
    uint16_t x2 = area->x2;
    uint16_t y1 = area->y1;
    uint16_t y2 = area->y2;

    area->x1 = (x1 >> 1) << 1;
    area->y1 = (y1 >> 1) << 1;
    area->x2 = ((x2 >> 1) << 1) + 1;
    area->y2 = ((y2 >> 1) << 1) + 1;
}

/* 在开屏（DISPON）前用全 0 RGB565 条带清零 480x480 GRAM */
static esp_err_t clear_panel_gram_black(void)
{
    size_t strip_bytes = (size_t)BSP_LCD_H_RES * GRAM_CLEAR_STRIP_LINES * (BSP_LCD_BITS_PER_PIXEL / 8U);
    uint8_t *black_buf = heap_caps_calloc(1, strip_bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (black_buf == NULL) {
        black_buf = heap_caps_calloc(1, strip_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (black_buf == NULL) {
        ESP_LOGE(TAG, "申请全黑清屏条带缓冲失败 (%u B)", (unsigned)strip_bytes);
        return ESP_ERR_NO_MEM;
    }

    esp_err_t ret = ESP_OK;
    for (int y = 0; y < BSP_LCD_V_RES; y += GRAM_CLEAR_STRIP_LINES) {
        ret = esp_lcd_panel_draw_bitmap(s_panel, 0, y, BSP_LCD_H_RES, y + GRAM_CLEAR_STRIP_LINES,
                                        black_buf);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "清零 GRAM 行 [%d..%d) 失败: %s",
                     y, y + GRAM_CLEAR_STRIP_LINES, esp_err_to_name(ret));
            break;
        }
    }

    /* 通过同步参数传输排空 SPI DMA 队列后再释放 black_buf，防止 DMA 读到已释放内存 */
    esp_err_t drain_ret = esp_lcd_panel_co5300_set_brightness(s_panel, 0);
    if (ret == ESP_OK && drain_ret != ESP_OK) {
        ret = drain_ret;
    }

    free(black_buf);
    return ret;
}

lv_display_t *board_display_init(void)
{
    if (s_disp != NULL) {
        return s_disp;
    }

    int64_t t0_us = esp_timer_get_time();

    bsp_display_cfg_t bsp_cfg = {
        .lv_adapter_cfg = ESP_LV_ADAPTER_DEFAULT_CONFIG(),
        .rotation = ESP_LV_ADAPTER_ROTATE_0,
        .tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_NONE,
        .touch_flags = {
            .swap_xy = 1,
            .mirror_x = 0,
            .mirror_y = 1,
        },
    };

    if (esp_lv_adapter_init(&bsp_cfg.lv_adapter_cfg) != ESP_OK) {
        ESP_LOGE(TAG, "esp_lv_adapter_init 失败");
        return NULL;
    }

    const int max_transfer_sz = BSP_LCD_H_RES * 30 * (BSP_LCD_BITS_PER_PIXEL / 8);
    const spi_bus_config_t buscfg = CO5300_PANEL_BUS_QSPI_CONFIG(
        BSP_LCD_PCLK, BSP_LCD_DATA0, BSP_LCD_DATA1, BSP_LCD_DATA2, BSP_LCD_DATA3, max_transfer_sz);
    if (spi_bus_initialize(BSP_LCD_SPI_NUM, &buscfg, SPI_DMA_CH_AUTO) != ESP_OK) {
        ESP_LOGE(TAG, "初始化 QSPI 总线失败");
        return NULL;
    }

    esp_lcd_panel_io_spi_config_t io_config = CO5300_PANEL_IO_QSPI_CONFIG(BSP_LCD_CS, NULL, NULL);
    io_config.trans_queue_depth = 3;
    if (esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)BSP_LCD_SPI_NUM,
                                 &io_config, &s_panel_io) != ESP_OK) {
        ESP_LOGE(TAG, "创建 QSPI panel IO 失败");
        return NULL;
    }

    co5300_vendor_config_t vendor_config = {
        .init_cmds = s_co5300_init_cmds,
        .init_cmds_size = sizeof(s_co5300_init_cmds) / sizeof(s_co5300_init_cmds[0]),
        .flags = {
            .use_qspi_interface = 1,
        },
    };
    const esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = BSP_LCD_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = BSP_LCD_BITS_PER_PIXEL,
        .vendor_config = &vendor_config,
    };
    if (esp_lcd_new_panel_co5300(s_panel_io, &panel_config, &s_panel) != ESP_OK) {
        ESP_LOGE(TAG, "创建 CO5300 面板失败");
        return NULL;
    }

    if (esp_lcd_panel_reset(s_panel) != ESP_OK || esp_lcd_panel_init(s_panel) != ESP_OK) {
        ESP_LOGE(TAG, "复位/初始化 CO5300 面板失败");
        return NULL;
    }
    s_display_enabled = true;

    if (clear_panel_gram_black() != ESP_OK) {
        ESP_LOGE(TAG, "冷启动清黑 GRAM 失败");
        return NULL;
    }
    ESP_LOGI(TAG, "CO5300 零亮度初始化与 GRAM 清黑完成 (t=%lld ms, brightness=0%%)",
             (long long)(esp_timer_get_time() / 1000LL));

    esp_lv_adapter_display_config_t disp_cfg = {
        .panel = s_panel,
        .panel_io = s_panel_io,
        .profile = {
            .interface = ESP_LV_ADAPTER_PANEL_IF_OTHER,
            .rotation = bsp_cfg.rotation,
            .hor_res = BSP_LCD_H_RES,
            .ver_res = BSP_LCD_V_RES,
            .buffer_height = 20,          /* 480 * 20 * 2 = 19,200 B，偶数行满足 CO5300 2px 对齐 */
            .use_psram = false,           /* 内部 DMA 直传，消除 spicommon_dma_setup_priv_buffer OOM */
            .enable_ppa_accel = false,
            .require_double_buffer = false,
        },
        .tear_avoid_mode = bsp_cfg.tear_avoid_mode,
    };
    s_disp = esp_lv_adapter_register_display(&disp_cfg);
    if (s_disp == NULL) {
        ESP_LOGE(TAG, "注册 LVGL 显示设备失败");
        return NULL;
    }
    lv_display_add_event_cb(s_disp, rounder_event_cb, LV_EVENT_INVALIDATE_AREA, NULL);

    if (bsp_touch_new(&bsp_cfg, &s_touch) != ESP_OK || s_touch == NULL) {
        ESP_LOGE(TAG, "初始化触摸控制器失败");
        return NULL;
    }
    const esp_lv_adapter_touch_config_t touch_cfg =
        ESP_LV_ADAPTER_TOUCH_DEFAULT_CONFIG(s_disp, s_touch);
    if (esp_lv_adapter_register_touch(&touch_cfg) == NULL) {
        ESP_LOGE(TAG, "注册 LVGL 触摸设备失败");
        return NULL;
    }

    /* 在启动 LVGL 渲染任务前将默认活动屏设为纯黑，防止默认浅色主题闪出白屏 */
    if (board_display_lock(-1)) {
        lv_obj_t *scr = lv_screen_active();
        if (scr != NULL) {
            lv_obj_set_style_bg_color(scr, lv_color_black(), LV_PART_MAIN);
            lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, LV_PART_MAIN);
            lv_obj_invalidate(scr);
        }
        board_display_unlock();
    }

    if (esp_lv_adapter_start() != ESP_OK) {
        ESP_LOGE(TAG, "启动 LVGL 渲染任务失败");
        return NULL;
    }

    if (esp_lv_adapter_refresh_now(s_disp) != ESP_OK) {
        ESP_LOGW(TAG, "首帧纯黑强制刷新返回异常");
    }

    s_brightness_percent = 0;
    ESP_LOGI(TAG, "AMOLED 零亮度就绪 (%dx%d, 耗时 %lld ms, DMA 可用=%u B, 最大连续块=%u B)",
             BSP_LCD_H_RES, BSP_LCD_V_RES,
             (long long)((esp_timer_get_time() - t0_us) / 1000LL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    return s_disp;
}

esp_err_t board_display_enable_output(int brightness_percent)
{
    if (s_panel == NULL || s_disp == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    int target = clamp_percent(brightness_percent, 0, 100);
    if (!board_display_lock(-1)) {
        ESP_LOGE(TAG, "开屏前获取 LVGL 锁失败");
        return ESP_ERR_TIMEOUT;
    }

    /* 1. 强制将已构建好的纯黑开机动画首帧完整刷入 CO5300 GRAM */
    lv_refr_now(s_disp);

    /* 2. 在 0% 亮度下排空可能尚未结束的 QSPI DMA 颜色传输 */
    esp_err_t ret = esp_lcd_panel_co5300_set_brightness(s_panel, 0);
    if (ret == ESP_OK && !s_display_enabled) {
        /* 3. 开启 CO5300 显示输出 (0x29 DISPON) */
        ret = esp_lcd_panel_disp_on_off(s_panel, true);
        if (ret == ESP_OK) {
            s_display_enabled = true;
        }
    }
    if (ret == ESP_OK) {
        /* 4. 一步直设持久化目标亮度，避免先亮 100% 再降亮度的闪光 */
        ret = esp_lcd_panel_co5300_set_brightness(s_panel, (uint8_t)target);
        if (ret == ESP_OK) {
            s_brightness_percent = target;
        }
    }

    board_display_unlock();

    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "面板已开启显示 (t=%lld ms, brightness=%d%%)",
                 (long long)(esp_timer_get_time() / 1000LL), target);
    } else {
        ESP_LOGE(TAG, "开启面板显示失败: %s", esp_err_to_name(ret));
    }
    return ret;
}

bool board_display_lock(int32_t timeout_ms)
{
    return esp_lv_adapter_lock(timeout_ms) == ESP_OK;
}

void board_display_unlock(void)
{
    esp_lv_adapter_unlock();
}

esp_err_t board_display_set_brightness(int brightness_percent)
{
    if (s_panel == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    int clamped = clamp_percent(brightness_percent, 0, 100);
    esp_err_t ret = esp_lcd_panel_co5300_set_brightness(s_panel, (uint8_t)clamped);
    if (ret == ESP_OK) {
        s_brightness_percent = clamped;
    }
    return ret;
}

int board_display_get_brightness(void)
{
    if (s_panel == NULL) {
        return -1;
    }
    return s_brightness_percent;
}

esp_err_t board_display_enter_off(void)
{
    esp_err_t ret = board_display_set_brightness(0);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "息屏关闭亮度失败: %s", esp_err_to_name(ret));
    }

    esp_err_t pause_ret = esp_lv_adapter_pause(200);
    if (pause_ret != ESP_OK) {
        ESP_LOGW(TAG, "暂停 LVGL 任务失败: %s", esp_err_to_name(pause_ret));
        return pause_ret;
    }
    return ESP_OK;
}

esp_err_t board_display_exit_off(int restore_brightness_percent)
{
    esp_err_t resume_ret = esp_lv_adapter_resume();
    if (resume_ret != ESP_OK) {
        ESP_LOGW(TAG, "恢复 LVGL 任务失败: %s", esp_err_to_name(resume_ret));
    }

    int target = clamp_percent(restore_brightness_percent, 10, 100);
    esp_err_t br_ret = board_display_set_brightness(target);
    if (br_ret != ESP_OK) {
        ESP_LOGW(TAG, "恢复屏幕亮度失败: %s", esp_err_to_name(br_ret));
        return br_ret;
    }
    return resume_ret;
}
