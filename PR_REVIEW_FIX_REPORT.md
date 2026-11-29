# PR #1 修复与品牌开关机动画重做 — 报告

- **PR**：<https://github.com/lycheejet-ui/anyuepixel/pull/1>
- **head 分支**：`liuhao320:feat/boot-shutdown-logo-splash`
- **基线**：`main` @ `9ba16b7`（已合入本 PR 分支，保留原作者提交）
- **工具链**：ESP-IDF v6.0.2 / Waveshare BSP 2.0.1 / LVGL 9.6.0 / esp_lvgl_adapter 0.6.4
- **本次提交**：`c72349b` — `fix: implement Anyue logo transitions and harden shutdown rollback`
- **同步提交**：`b6afac8` — `chore: 同步 main 分支（角色改名与品牌素材包）至 PR 分支`

> 重要：本报告中的**实机验证项全部标记为 NOT TESTED**。本次仅完成代码实现、编译验证与静态/离线校验，未烧录、未在真实硬件上运行。不得将任何离线校验描述为硬件测试。

---

## 1. 修复前后的代码差异

| 文件 | 变更 | 说明 |
|---|---|---|
| `main/ui/ui_splash.c` | 重写（+558 / −229） | 品牌动画按方案 B 重做；移除 `opa_layered`；新增 `ui_splash_shutdown_settle()` / `ui_splash_abort()`；删除死代码 |
| `main/ui/ui_splash.h` | 重写接口 | 新增 settle/abort；删除 `ui_splash_is_active()` |
| `main/ui/assets/img_brand_logo.c/.h` | **新增** | 由生成脚本产出的 A8 品牌资源（52.1 KB） |
| `main/ui/assets/img_company_logo.c/.h` | **删除** | 原 316×126 单张 RGB565 图（79,632 字节）不再使用，已按原始字形拆分替代 |
| `main/services/power_manager.c` | +109 | 关机前状态快照、完整回滚、动画等待时长修正 |
| `main/board/board_pmu.cpp` | +7 | 新增可选故障注入开关（默认编译排除） |
| `main/CMakeLists.txt` | +9 / −1 | 资源文件名替换；故障注入编译开关 |
| `tools/gen_brand_assets.py` | **新增** | 从原始 Logo 生成 A8 资源，含覆盖率自检 |
| `AGENTS.md` | +5 / −1 | 动画实现约束、LVGL 并发动画陷阱、关机回滚规则 |
| `PRODUCT_SPEC.md` | +3 | 实现说明、软件关机与失败回滚要求 |

**未改动**：BSP、Waveshare 官方仓库、第三方组件、分区表、`sdkconfig.defaults`、其余业务模块。

### 1.1 素材替换的依据

原 PR 使用一张 316×126 的整幅 RGB565 Logo，无法做「三字依次浮现 / 依次隐去」的独立动画，且无法在不产生矩形色块的前提下淡入淡出。按任务书 3.2 的授权（"如果现有素材是单张完整 Logo，可以将其准确拆分为三个独立文字资源"），改为从 `logo_anim_pack/logo_layers/logo_dark_transparent_480.png` 拆分。

拆分**只做位图裁剪，不重绘、不换字体、不改比例、不改弧线**。生成脚本以「可见像素（alpha > 16）的列投影」自动定位三段字形区间，并把各元素在原图 480×480 中的绝对坐标写入头文件，运行时按原坐标摆放，因此版式与原始 Logo 完全一致。

离线校验（可复现）：把四个 A8 资源按记录坐标重新合成，与原图 alpha 通道逐像素比对——**可见像素零丢失**，最大 alpha 差 10/255，平均差 0.006。生成脚本内置覆盖率自检，只要有可见像素未被任何资源覆盖就以退出码 2 失败。

---

## 2. 开机动画最终实现方式（4000 ms）

| 阶段 | 时间 | 实现 |
|---|---|---|
| 背景渐入 | 0–300 ms | 舞台 `bg_color` 由纯黑混合到品牌深色 `#0B1620`（动画颜色而非 `bg_opa`，既不产生图层，也避免主界面透出） |
| 红弧绘制 | 250–1150 ms | 红弧放在固定裁剪容器内，容器宽度 1 px → 115 px 展开，形成自左向右"绘制"效果 |
| 三字浮现 | 700 / 900 / 1100 ms 起，各 650 ms | 「悦」「先」「行」各自从 +16 px 上浮到原位，`image_opa` 0 → 255，`ease_out` |
| 高光掠过 | 2100–2750 ms | 56×150 的高斯衰减高光条在 Logo 包围盒内自左向右平移，透明度固定 `LV_OPA_50` |
| 整体淡出 | 3250–4000 ms | 每个字形、红弧、高光分别 `image_opa` → 0；舞台 `bg_opa` → 0 露出主界面 |

总时长由 `_Static_assert(BOOT_FADE_DELAY_MS + BOOT_FADE_MS == 4000U)` 在编译期强制约束。

---

## 3. 关机动画最终实现方式（3600 ms）

| 阶段 | 时间 | 实现 |
|---|---|---|
| 舞台切入 | 0–300 ms | `bg_opa` 0 → 255，完整 Logo 直接呈现 |
| 高光减弱 | 300–800 ms | 高光条居中，`image_opa` 由 `LV_OPA_50` 淡至 0 |
| 依次隐去 | 行 700 / 先 900 / 悦 1100 ms 起，各 950 ms | 每个字形下沉 18 px 且 `image_opa` → 0，顺序为「行」「先」「悦」 |
| 红弧收缩 | 1500–2350 ms | 容器宽度 115 → 1 且 x 同步右移，右边缘保持不动，形成自右向左收回 |
| 背景渐暗 | 2200–3600 ms | `bg_color` 由品牌深色混合至纯黑 |
| 断电 | 3600 ms 完成回调 | 回调仅释放信号量，由电源管理任务执行 PMU 断电 |

总时长由 `_Static_assert(SHUT_BG_DIM_DELAY_MS + SHUT_BG_DIM_MS == 3600U)` 强制约束。

---

## 4. 两个严重 Bug 的修复细节

### BUG-001：关机失败后 power_manager 永久假死

**原缺陷**：`s_shutting_down = true` 之后无任何复位路径；`board_pmu_shutdown()` 失败时走 `board_display_enter_off()` 回退，任务在循环顶部永久 `continue`，PWR 短按、自动息屏、唤醒全部失效，静音与超时抑制也不会恢复。

**修复**：

1. 新增 `shutdown_ctx_t` 快照，在进入关机流程前记录 `muted` / `timeout_inhibited` / `state`；
2. 失败时调用 `shutdown_rollback(anim_played)`，按快照**精确还原**而不是无条件取消静音；
3. 回滚中复位 `s_shutting_down`、`s_shutdown_requested`、`s_toggle_requested`、`s_force_off_requested`，并将 `s_last_activity_us` 重置为当前时刻（重新开始息屏计时）；
4. 回滚后恢复显示亮度，保证触摸可用；
5. 输出 `ESP_LOGE` 明确记录失败原因与回滚完成状态。

### BUG-002：关机失败后黑色遮罩残留

**原缺陷**：`shutdown_fadeout_done_cb` 只清标志位，从不删除 `s_shutdown_backdrop` / `s_shutdown_stage`，失败后全屏黑色层永久盖住界面。

**修复**：

1. 新增 `ui_splash_abort()`：删除 boot 与 shutdown 两套舞台、清空所有全局指针、清除完成回调、复位 `s_shutdown_active`，且**幂等**（可重复调用）；
2. 删除前对每个对象显式 `lv_anim_delete(obj, NULL)`，避免对象释放后仍有动画引用其内存；
3. 失败路径在持有显示锁时调用 `ui_splash_abort()`；若拿不到锁，降级为 `board_display_enter_off()` 并记录错误，避免"黑屏但未断电"的中间态；
4. 成功路径调用新增的 `ui_splash_shutdown_settle()`，释放舞台与品牌对象但**保留纯黑底板**——这样既满足资源释放要求，又不会在断电前让主界面闪出。

### 4.1 统一的回滚设计

```
REQUEST_SHUTDOWN  (s_shutdown_requested / PWR 长按)
      ↓
PREPARE_SHUTDOWN  (快照 muted / timeout_inhibited / state)
      ↓
PLAY_LOGO_ANIMATION  (持锁启动，解锁后由信号量等待，不阻塞 LVGL 任务)
      ↓
ATTEMPT_PMU_SHUTDOWN  (board_pmu_shutdown，含 200 ms 互斥锁超时)
      ↓
  ┌───────────────┴───────────────┐
SUCCESS                        FAILURE
  ↓                               ↓
ui_splash_shutdown_settle     ui_splash_abort（删遮罩）
  ↓                               ↓
PMU 断电                      恢复静音（按快照）
                                  ↓
                              恢复超时抑制 + 重置活动计时
                                  ↓
                              复位 s_shutting_down
                                  ↓
                              恢复显示亮度 → ACTIVE，可再次关机
```

动画完成通知使用二值信号量，回调只在 LVGL 任务上下文给信号量，不做任何阻塞操作；PMU 调用发生在电源管理任务，不在 LVGL 动画回调内。

### 4.2 断电未生效的兜底

`board_pmu_shutdown()` 返回 `ESP_OK` 只代表寄存器写入成功。当设备由 VBUS 供电时，AXP2101 可能拒绝切断电源——此时界面已黑、`s_shutting_down` 仍为真，会退化成另一种"假死"。

因此在下发断电指令后追加 3 s 存活校验：正常情况下电源立即切断，后续代码不会执行；若仍能继续运行，说明断电未生效，直接复用同一套 `shutdown_rollback()` 回滚到 `ACTIVE` 并记录错误。**正常关机路径不执行回滚**，两条路径互斥。

---

## 5. 内存与 LVGL 渲染优化

| 优化 | 说明 |
|---|---|
| 移除全屏 `opa_layered` | 原实现对 480×480 对象做图层透明度动画，会申请约 460 KB 图层缓冲（`LV_DRAW_LAYER_MAX_MEMORY=0` 未限制）。现改为逐对象 `image_opa` + 舞台 `bg_opa` / `bg_color`，**不产生任何图层缓冲** |
| A8 掩码替代 RGB565 | 52.1 KB（A8）替代 79.6 KB（RGB565），且支持逐元素独立透明度 |
| 文字颜色不占存储 | A8 通过 `image_recolor` 上色，三种品牌色不重复存储像素 |
| 无阻塞延时 | 全部动画由 `lv_anim` 驱动，无 `vTaskDelay` 参与动画节奏，UI 任务不被占用 |
| 裁剪代替遮罩 | 红弧绘制与收缩、高光掠过均用父容器默认裁剪实现，无额外缓冲 |

**关键陷阱（已规避并写入 AGENTS.md）**：LVGL 9 在 `lv_anim_start` 时会移除「同对象 + 同 `exec_cb`」的既有动画（`lv_anim.c: remove_concurrent_anims`），与时间区间无关。因此「先淡入、后淡出」不能同时排入两条 `image_opa` 动画——后一条会直接顶掉前一条，导致元素永远不出现。开机淡出改为在最后一个字形淡入完成的回调里链式启动。

---

## 6. 编译结果与固件体积

构建命令（ESP-IDF v6.0.2）：

```bash
cd anyue-pixel-buddy
idf.py fullclean
idf.py build
```

**执行说明（如实记录）**：`idf.py fullclean` 被本机环境的批量删除保护钩子中断（`SAFE_DELETE_BULK_CONFIRM_REQUIRED`，2635 个文件超过阈值），导致 `build/` 残留半删除状态。为不绕过该安全机制，改用全新构建目录完成等效的 clean build：

```bash
idf.py -B build_clean build
```

| 指标 | 原 PR | 本次 | 变化 |
|---|---|---|---|
| `anyue_pixel_buddy.bin` | 0xd5630（874,032 B） | 0xcf2c0（848,576 B） | **−25,456 B** |
| Total image size | 873,909 B | 848,453 B | −25,456 B |
| Flash Data / `.rodata` | 233,904 / 233,632 B | 208,176 / 207,904 B | −25,728 B |
| Flash Code / `.text` | 446,360 B | 446,632 B | +272 B |
| DIRAM | 197,633 B（57.83%） | 197,665 B（57.84%） | +32 B |
| App 分区占用 | 10% | 10%（余 0x730d40） | — |

- **编译错误**：0
- **编译告警**：0（含原先的 `lv_obj_add_flag` 弃用告警，已改用 `lv_obj_set_clickable`）
- **分区表**：未改动
- **Waveshare 官方仓库**：未改动

---

## 7. 自动化 / 离线测试结果

| 项目 | 方式 | 结果 |
|---|---|---|
| 素材覆盖率自检 | `tools/gen_brand_assets.py` 内置断言 | **PASS**（可见像素零遗漏） |
| 字形还原度 | 四个 A8 资源按坐标重组，与原图 alpha 逐像素比对 | **PASS**（最大差 10/255，平均 0.006，可见像素零丢失） |
| 动画总时长 | 编译期 `_Static_assert` | **PASS**（开机 4000 ms / 关机 3600 ms） |
| 全量编译 | `idf.py -B build_clean build` | **PASS**（0 error / 0 warning） |
| 故障注入可编译性 | `idf.py -B build_fault -DANYUE_FAULT_INJECT_SHUTDOWN_FAIL=1 build` | **PASS**（并触发预期的 CMake 警告） |
| 发布固件无故障注入 | 二进制字符串检索 | **PASS**（`故障注入` 计数为 0） |
| 弃用 API 清理 | 源码检索 `lv_obj_add_flag` | **PASS**（无残留） |
| 全屏 `opa_layered` 清理 | 源码检索 | **PASS**（仅注释中出现） |
| 死代码清理 | 源码检索 `ui_splash_is_active` | **PASS**（已删除） |

### 实机测试 — 全部 NOT TESTED

| 编号 | 项目 | 状态 |
|---|---|---|
| A | 正常开机：4.0 s、红弧绘制、三字依次浮现、高光、进入主界面 | **NOT TESTED** |
| B | 正常关机：完整 Logo、3.6 s、依次隐去、AXP2101 断电 | **NOT TESTED** |
| C | PMU 关机失败回滚（标志复位、遮罩删除、静音/超时恢复、短按仍有效、可再次关机） | **NOT TESTED**（仅完成可编译性验证） |
| D | 反复关机 / 唤醒循环，无对象泄漏与重复回调 | **NOT TESTED** |
| E | 动画前后 free heap / PSRAM、掉帧、任务死锁、看门狗 | **NOT TESTED** |

**测试 C 的故障注入开关**（默认不参与编译）：

```bash
idf.py -B build_fault -DANYUE_FAULT_INJECT_SHUTDOWN_FAIL=1 build
idf.py -B build_fault -p /dev/cu.usbmodemXXXX flash monitor
```

开启后 `board_pmu_shutdown()` 恒定返回 `ESP_ERR_TIMEOUT`，可观察回滚日志：

```
E (xxxx) power_manager: PMU 关机指令失败: ESP_ERR_TIMEOUT
E (xxxx) power_manager: 开始回滚关机流程（动画已播放=1）
W (xxxx) ui_splash: 关机动画已回滚清理
W (xxxx) power_manager: 关机回滚完成，系统恢复正常运行（静音=0，超时抑制=0）
```

验收后请确认 `idf.py build`（不带 `-D`）产物中不含该开关。

---

## 8. 待确认事项

1. **视觉验收**：动画节奏、字号位置、红弧绘制速度均按规范参数实现，但最终观感需在 480×480 AMOLED 上确认，可能需要微调 `ui_splash.c` 顶部的时间宏。
2. **`build/` 残留**：原 `build/` 目录被安全钩子中断后处于不完整状态（约 245 MB）。它已被 `.gitignore` 排除，不影响仓库；如需清理请在本地执行 `rm -rf anyue-pixel-buddy/build`（本机安全策略要求人工确认）。
3. **`build_clean` / `build_fault`**：两个临时构建目录同样被 `.gitignore` 排除，可随时删除。

---

## 9. 提交与 PR

- 本次修改作为**独立提交**追加在原作者的提交之后，未 amend、未 rebase、未 force push，原作者提交历史完整保留。
- `main` 的两个新提交通过 merge commit 合入 PR 分支，未改写历史。

| 提交 | 说明 |
|---|---|
| `0f5d1ee` | 原作者：`feat: 添加悦先行 Logo 开机浮现与关机渐隐画面`（未改动） |
| `b6afac8` | 同步 `main`（角色改名 + 品牌素材包）至 PR 分支 |
| `c72349b` | 本次修复与动画重做 |

- PR 地址：<https://github.com/lycheejet-ui/anyuepixel/pull/1>
