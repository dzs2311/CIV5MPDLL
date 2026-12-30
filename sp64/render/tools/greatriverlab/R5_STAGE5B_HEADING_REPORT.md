# R5 阶段 5B：船头朝向修正——朝航行方向，而不是只在河心线上转向（2026-12-30）

问题反馈：**船头没有朝向航行方向，一直向着一个方向**。

原因：之前的 yaw-only（`e18fd1b7`）只在 **Great River 地块**上把船头指向走廊切线；
离开 Great River 地块就回到 stock facing，而 stock facing 在整段离河航行中常常不变；
另外走廊切线本身在弯道处也与实际运动方向有偏差（真实 trace 上一段弯道偏差到 110°）。
真实 trace 中 19.4 s 的移动只有约 4.6–16.0 s 在 Great River 地块上，16.0 s 之后
（包括 16.6–18.0 s 的快速段）全是 off-river——正是“一直一个方向”的来源。

## 1. 新模型

船头指向**实际运动方向**，河上/河下都生效：

- 用同一个 alpha-beta root 的速度 `(abVX, abVY)`（root 预测-校正的状态）作为方向源；
- 速度 ≥ `kHeadingSpeedMin=10` 单位/s 时，目标 yaw = `atan2(abVY, abVX) + π/2`
  （模型 front = `(sin yaw, -cos yaw)`，所以 front 正好等于速度方向）；
- 速度更低（停船/转向过零）时保持上一个朝向；
- 朝向以 `kYawRate=360°/s` 限速转向（180° 约 0.5 s），不再用 stock facing 硬切；
- 仅对 `boat && alive && hasRoot && haveAb && !rootTaken` 生效；泊位/前序 extra 的 root/heading 不覆盖；
- 走廊仍然只用于 onRiver 时的水面高程（rootZ/riverWater）与 scale，**不再用于 yaw 目标**。

## 2. 离线验证（真实 trace，60 fps 取样，移动帧 = stock 位移速度 > 20 单位/s）

偏差 = 船头 front 与 stock root 实际运动方向（记录插值 ±3 ms）的夹角绝对值，单位度；n=2284 帧。

| 模型 | mean | p90 | p99 | max | >30° | >60° | 河上 mean/max | 离河 mean/max |
|---|---|---|---|---|---|---|---|---|
| old B（trace 的 outYaw） | 13.9 | 34.6 | 112.6 | 176 | 307 | 51 | 14.9/176 | 12.4/59 |
| corridor yaw-only（`e18fd1b7`，之前部署） | **25.2** | **69.8** | 147.8 | 173 | **696** | **332** | 29.1/173 | **19.4/66** |
| movement yaw 200°/s | 11.9 | 41.7 | 165.7 | 179 | 257 | 185 | 18.8/179 | 1.7/59 |
| movement yaw 300°/s | 8.1 | 2.2 | 159.1 | 178.7 | 168 | 123 | 12.6/178.7 | 1.4/59 |
| **movement yaw 360°/s（采用）** | **6.9** | **1.8** | 154.9 | 178.4 | 141 | 103 | 10.6/178.4 | **1.3/59** |
| movement yaw 450°/s | 5.7 | 1.5 | 148.6 | 178 | 114 | 83 | 8.7/178 | 1.1/59 |

360°/s 下 >30° 只有 3 段：

| 时间 (s) | 持续 | 最大偏差 | 说明 |
|---|---|---|---|
| 0.26–0.33 | 0.07 s | 59° | 起步：从 stock facing 转到运动方向 |
| 4.60–5.02 | 0.42 s | 178° | 第一次掉头（反向航行） |
| 13.07–13.42 | 0.36 s | 178° | 第二次掉头 |

- 正常航行（直航、弯道、离河快速段）偏差 p90 **1.8°**；离河平均 **1.3°**，不再出现旧模型
  16.7–17.9 s 那段 66° 的“一直朝一个方向”。
- 只有掉头瞬间会短暂反向（360°/s，0.36–0.42 s）；这是有意的平滑掉头，不是持续方向错误。
- 旧 corridor yaw-only 在 4.6–5.86（1.26 s）、6.76–7.41（弯道 110°）、13.07–13.79（0.72 s）、
  16.67–17.86（离河 66°）都明显不朝运动方向；这就是本次反馈的来源。

图件（`BuildTemp/RiverScene/stage5-trace-view/heading_lab/`）：

- `heading_models.png`：各模型船头角度 vs 实际航向、偏差曲线、指标表、Great River 区间底色；
- `heading_old_vs_new_fast.gif`：15.8–19.2 s 快速段，左 = 旧 corridor yaw，右 = 新运动方向 yaw；
  同一 alpha-beta root、旗子固定在 stock 位置；灰箭头 = 实际运动方向；
- `heading_old_vs_new_bend.gif`：4.4–8.0 s，含第一次掉头和弯道。

工具：`sp64/render/tools/greatriverlab/r5_ship_heading_lab.py`。
`r5_ship_motion_lab.py` 的 root GIF 也已改用 movement yaw（`--yaw-rate` 默认 360）。

## 3. 实现与构建

- `srv_unit_great_river_scale.cpp`：`kYawRate` 200→360°/s，新增 `kHeadingSpeedMin=10`；
  yaw 目标由 `cp.yaw` 改为 `atan2(abVY, abVX)+π/2`；对所有 `boat && alive && hasRoot && haveAb && !rootTaken`
  生效（不再要求 `riverActive`）；停止时保持上一朝向；离河时不再切回 stock facing。
  corridor 跟踪只保留给 rootZ 水面高程/`riverWater`；scale 逻辑不变。
- 构建/部署：与 root 平滑使用同一 `stage5-root-ab-server` 构建，release `server.exe` SHA-256
  **`35622D942736EB1B23F3FE79691B68168978CA1205069BD16DB44C64513CFCE1`**，
  2026-12-30 12:17:14 部署（部署前无 Civilization/server 进程）；
  上一版 `8A919C48…`（root 平滑 + 走廊 yaw）备份 `server.exe.bak_before_heading_20261230_121714`。
  构建/部署细节与 lab 回放见 `R5_STAGE5B_ROOT_MOTION_REPORT.md` 第 7 节。
