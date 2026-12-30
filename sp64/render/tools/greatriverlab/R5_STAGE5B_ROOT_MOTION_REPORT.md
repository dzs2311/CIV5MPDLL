# R5 阶段 5B：船体 root 运动模型离线验证（2026-12-30）

要求：**船移动要光滑；中心线无所谓**。上一版 `b19c8958` 把 root 平滑并投影到走廊，
真实 trace 中模型 root 与 stock root/旗子距离平均 3.24、最大 15.7，结果旗子与模型不同步、轨迹也怪。
`e18fd1b7` 的 yaw-only 模型把 root 放回 stock root（旗子同步），但 root 仍按 stock 记录逐帧跳变。
本报告验证一个只平滑 root、不拉中心线的方案：**alpha-beta 预测-校正滤波**。

工具与产物：

- 真实 trace 对比：`sp64/render/tools/greatriverlab/r5_ship_motion_lab.py`
  → `BuildTemp/RiverScene/stage5-trace-view/root_lab/`
  （`root_models.png`、`root_summary.json`、`ship_old_vs_new_full.gif`、
  `ship_hold_vs_ab_bend.gif`、`ship_hold_vs_ab_fast.gif`）
- 合成压力测试：`sp64/render/tools/greatriverlab/r5_ship_synth_lab.py`
  → `BuildTemp/RiverScene/stage5-trace-view/synth_lab/`
  （`synth_summary.csv`、`synth_curves.png`、`synth_coarse.gif`）
- 第二份真实 trace（11:28，3 个单位）：`BuildTemp/RiverScene/stage5-trace-view/second_trace/<id>/metrics.txt`

## 1. 真实 trace 数据（主 trace）

`BuildTemp/RiverScene/stage5-trace-view/river-ship-trace.csv`：6791 帧、45.12 s，单位 0/122893，
embarked 运输船；移动段约 0–19.4 s，on-river 4.57–16.06 s。

- 位置记录 1787 次更新；移动中更新间隔 p50 **8.8 ms**、p90 12.8 ms、p99 15.3 ms，
  偶有 25 ms 左右和一次 242.6 ms（慢速）。
- 更新步长 p50 0.94、p90 2.47、p99 3.40、最大 **7.37** 单位；开头 32 帧没有 root。
- 旧 B 输出（trace 的 `outRootX/Y`，partial 走廊 blend + root 平滑）在 60 fps 下：
  同步误差平均 **4.45**、p90 **12.95**、最大 **16.92**；单帧步长 p99 8.49、>6 有 49 帧、>8 有 10 帧。
  这是“旗子与模型不同步、轨迹奇怪”的基线。

参考“旗子位置”取 stock 记录的线性插值（`gap>40 ms` 视为不移动）；模型在 trace 帧上更新，
按 60 fps 取样后统计移动帧。所有数值单位：位置/步长为世界单位，加速度为世界单位/s²。

## 2. 对比的 root 模型

- `hold`：直接用最新 stock root（yaw-only 版本的 root 行为；旗子同步，但跟随记录台阶）。
- `interp10`：位置记录多段线延迟 10 ms 线性插值。
- `follow300`：`interp10` 再以 300 单位/s 限速跟随。
- `ema15`：stock root 的 15 ms 指数平滑。
- `ab`：**alpha-beta 滤波**（本次方案）：预测 `p = x + v·dt`，`e = stock - p`，
  `x = p + αe`，`v += β·e/dt`，α=0.5、β=0.15；首帧/传送（step≥30）直接 snap，
  `hasRoot=false` 时复位。等速运动几乎零滞后，台阶/顿挫被速度和位置的连续修正吸收。

### 真实 trace，60 fps 对比

| 模型 | 同步误差 mean / p90 / p99 / max | 单帧步长 p99 / max | 步长>6 / >7 / >8 帧数 | 卡顿帧 | 加速度 p90 / p99 / max |
|---|---|---|---|---|---|
| old B（trace 输出） | 4.45 / 12.95 / 15.02 / 16.92 | 8.49 / 9.91 | 49 / 19 / 10 | 5 | 10048 / 17352 / 31582 |
| hold（最新 stock root） | 0.66 / 1.53 / 2.34 / 4.47 | 6.86 / 9.17 | 25 / 7 / 5 | 2 | 9399 / 16669 / 29584 |
| interp10 | 1.80 / 3.77 / 5.98 / 10.70 | 9.42 / 15.76 | 77 / 43 / 22 | 19 | 17558 / 33363 / 56749 |
| follow300 | 3.24 / 6.51 / 11.10 / 13.40 | 6.58 / 7.68 | 29 / 2 / 0 | 8 | 9589 / 19181 / 21168 |
| ema15 | 2.83 / 4.80 / 6.32 / 8.99 | 6.23 / 9.85 | 11 / 2 / 1 | 2 | 7261 / 13391 / 23429 |
| **ab（采用）** | **0.69 / 1.31 / 2.61 / 4.37** | **6.43 / 10.80** | **15 / 5 / 2** | **2** | **6780 / 14128 / 24997** |

结论：

- **同步**：ab 的平均误差 0.69（hold 0.66，几乎相同），p90 1.31 优于 hold 1.53，
  最大 4.37 略优于 hold 4.47；远小于 old B 的 4.45 / 12.95 / 16.92。旗子和模型不再被拉开。
- **平滑**：ab 单帧步长 p99 6.43（hold 6.86），>6/>7/>8 的帧数为 15/5/2（hold 25/7/5），
  加速度 p90 6780（hold 9399，-28%）、p99 14128（hold 16669）、max 24997（hold 29584）。
- **最大步长**：ab 单帧 max 10.80，略高于 hold 的 9.17（18.34 s 处 7.37 单位跳变后追平），
  但 p99 和超阈值帧数都更低；若更看重 max，可对 ab 输出加 350–400 单位/s 限速
  （实测 max 降到 7.78–8.89，但误差 max 会涨到 6.5 左右）。
- `interp10`/`follow300`/`ema15` 的滞后明显更大（平均 1.8–3.2、p90 3.8–6.5），
  且 interp/follow 在记录间隔处会停顿（卡顿 8–19 帧）；`follow300` 在 600 单位/s
  的合成场景下误差会发散到 200+。因此不采用它们。

## 3. 第二份真实 trace（11:28，3 个单位）

`river-ship-trace-1128.csv`（68395 行；单位 122893 / 131086 / 155665），60 fps、移动帧：

| 单位 | 模型 | 同步误差 mean / p90 / max | 单帧步长 p99 / max | 加速度 p90 / max |
|---|---|---|---|---|
| 122893 | hold | 0.45 / 0.99 / 1.60 | 3.32 / 4.07 | 5769 / 13573 |
| 122893 | **ab** | 0.49 / 1.07 / 1.48 | 3.45 / 3.89 | 5541 / 9385 |
| 122893 | old B 输出 | 3.19 / 9.53 / 12.80 | 4.07 / 6.02 | 6188 / 13853 |
| 131086 | hold | 0.23 / 0.51 / 1.73 | 4.68 / 6.69 | 7592 / 24067 |
| 131086 | **ab** | 0.32 / 0.52 / 2.07 | 4.65 / 6.44 | 7407 / 23191 |
| 131086 | old B 输出 | 3.05 / 11.65 / 16.24 | 5.82 / 8.16 | 7978 / 24066 |
| 155665 | hold | 0.14 / 0.32 / 0.38 | 2.56 / 2.56 | 3940 / 4864 |
| 155665 | **ab** | 0.29 / 0.53 / 0.61 | 2.48 / 2.48 | 3027 / 5127 |
| 155665 | old B 输出 | 3.71 / 10.28 / 12.64 | 3.76 / 3.76 | 4864 / 6571 |

ab 在三个单位上误差仍在 0.3–0.6 平均、最大 2.1 以内；最大步长均不高于 hold；
峰值加速度在 122893/131086 更低（122893: 9385 vs 13573），155665 略高
（5127 vs 4864，但 p90 更低 3027 vs 3940）；
慢速单位上 ab 的误差比 hold 略大（0.29 vs 0.14），这是预测超前带来的小代价，仍远小于 old B。

## 4. 合成压力测试（已知真值路径，166 Hz 位置流，60 fps 统计）

四个代表性场景的曲线见 `synth_curves.png`；全部 10 个场景 × 5 个模型在 `synth_summary.csv`。

| 场景 | 模型 | 卡顿帧 | 同步误差 mean / p90 / max | 步长 p99 / max | 加速度 p90 / max |
|---|---|---|---|---|---|
| straight_300（300 u/s 直航） | hold | 0 | 1.22 / 2.46 / 2.78 | 7.59 / 7.61 | 13180 / 13975 |
| | **ab** | 0 | 1.24 / 2.46 / 2.89 | 7.61 / 7.79 | 13139 / 14354 |
| s_bend_150（S 弯） | hold | 0 | 0.81 / 1.73 / 2.17 | 5.91 / 6.06 | 8595 / 20423 |
| | **ab** | 0 | 0.82 / 1.74 / 2.31 | 5.92 / 6.20 | 8607 / 17420 |
| zigzag（连续 90° 折角） | hold | 0 | 1.01 / 2.08 / 2.31 | 6.36 / 6.41 | 11098 / 19485 |
| | **ab** | 0 | 1.03 / 2.10 / 2.49 | 6.36 / 6.49 | 11094 / 16207 |
| reverse（反向） | hold | 0 | 0.82 / 1.68 / 1.85 | 5.09 / 5.13 | 8894 / 15164 |
| | **ab** | 0 | 0.83 / 1.68 / 2.27 | 5.09 / 5.19 | 8894 / 12568 |
| stop_go（停走） | hold | 0 | 0.82 / 2.25 / 2.77 | 7.52 / 7.58 | 12830 / 13726 |
| | **ab** | 0 | 0.84 / 2.26 / 2.77 | 7.52 / 7.58 | 12830 / 13726 |
| **coarse_20ms**（~20 ms 一条记录，200 u/s） | hold | **62** | 2.64 / 4.57 / 5.06 | 5.18 / 5.20 | 18502 / 18705 |
| | **ab** | **1** | 2.55 / 3.88 / 4.46 | 5.24 / 5.33 | 14098 / 14569 |
| **burst_gap**（移动中 25 ms 无新记录，300 u/s） | hold | 0 | 1.26 / 2.57 / 5.30 | 7.63 / 9.69 | 13378 / 31957 |
| | **ab** | 0 | 1.28 / 2.60 / 4.77 | 7.79 / 8.72 | 13341 / 16895 |

补充：`straight_600`（600 u/s）下 hold 误差 2.48/4.91/5.55，ab 2.52/4.91/5.79；
`interp10` 8.48/10.91/11.55、`follow300` 232/415/454（速度限速跟不上）。
说明：

- 正常直航/弯道/停走/折角/反向：ab 与 hold 的同步误差基本相同（差 ≤0.2 单位），
  加速度峰值更低（弯道 max 20423→17420，折角 19485→16207，反向 15164→12568）。
- 记录粗（20 ms）或断流 25 ms 时：hold 会“停住再跳”（62 个卡顿帧），
  ab 预测穿过间隙（1 个卡顿帧），误差与 hold 相当，加速度峰值更低。
- 传送/换根：所有模型都按 snap 处理（不滑过 200 单位的传送）。
- 代价：在 25 ms 断流时 ab 最大误差 4.77（hold 5.30），优于 hold；在慢速短移动上
  ab 超前 0.4–0.9 单位（见单位 155665 与 s_bend），但远小于旗子模型容差。

## 5. 图件

- `root_models.png`：真实 trace 的 60 fps 步长/同步误差曲线、指标表、全程路线与 15.6–18.8 s 放大。
- `ship_old_vs_new_full.gif`：全程旧 B（红，`outRoot` + 旧 yaw）vs 新模型（绿，ab root + 运动方向 yaw 360°/s）；
  黄旗固定在 stock 插值位置。旧 B 的轨迹在 4 s、16 s 附近明显偏离旗子，新模型沿旗子路径平滑跟随。
- `ship_hold_vs_ab_bend.gif`（4.4–8.0 s，30 fps）与 `ship_hold_vs_ab_fast.gif`（15.8–19.2 s，30 fps）：
  hold vs ab，旗子固定在 stock 位置，船体按 yaw-only 走廊模型朝向；底栏实时显示同步误差和单帧步长。
- `synth_curves.png` / `synth_coarse.gif`：合成 coarse_20ms 的 hold 停顿-跳变 vs ab 连续运动。

## 6. 实现（server）

`sp64/server/src/extras/units/srv_unit_great_river_scale.cpp`（在 `e18fd1b7` yaw-only 基础上）：

- 常量：`kAbAlpha=0.5f`、`kAbBeta=0.15f`、`kRootTeleport=30.0f`。
- `unit()`：对 `boat && alive` 且 `u.hasRoot` 的船，按上面的 alpha-beta 每帧更新
  `abX/abY/abVX/abVY`；首帧或 `stepDist >= 30` 直接对齐 stock root 并清零速度；
  `hasRoot=false`（到港/下船）时复位。
- **尊重前序 extra**：若进入本 extra 时 `io.root` 已被前面的 extra 设置（例如 ShipsMoored 的泊位），
  本 extra 不再覆盖 root/heading，并复位 ab 状态；普通船（`io.root=false`）才平滑 stock root。
- 输出：`io.root=true; io.rootX/Y=abX/Y`；若 `onRiver && cp.valid`，
  `io.rootZ=cp.z; io.riverWater=true`（大河水面上），离河后按正常地形高度。
- **yaw 改为沿实际运动方向**（见 `R5_STAGE5B_HEADING_REPORT.md`）：`abVX/abVY` 的方向，
  360°/s 限速，速度 <10 保持上一朝向；河上/河下都生效，不再用走廊切线（corridor 只保留给 rootZ 水面高程）。
- scale 逻辑不变；`animating()` 增加 ab 未收敛判断
  （`|ab-root|>0.02` 或 `|v|>0.5`），保证位置记录间隙继续重绘。
- 临时 trace 钩子保持移除。

## 7. 构建 / 部署

- 构建：主工作区当前树执行 `build_server.py ... --out BuildTemp/RiverScene/stage5-root-ab-server --config release`，
  `compile srv_unit_great_river_scale.cpp: rc=0`。root 平滑 + 航向修正的最终**干净构建**（无 trace）
  SHA-256 **`5EB136BDB5AE7A25018689B6BB0894D7AC4785EC2CED6660E9B4E343F9D7A4E0`**，已就绪。
- 当前部署的是**临时 trace 构建**（含同样的 root/heading 修复 + 13:03 trace 诊断后的“静止后起步 snap”），
  SHA-256 **`AFDFE4E536BF70701230F0372D0021F0A61B6727B6F1951EC40BE6D53DCFE663`**，13:10:52 部署，
  `river-ship-trace.enable` 存在；上一版 trace 构建 `689123C7…` 备份
  `server.exe.bak_before_snap_20261230_131052`。更早备份：`3E424F7D…` →
  `server.exe.bak_before_rootab_20261230_120610`；`A6BC0474…` → `server.exe.bak_before_rootab2_20261230_120845`；
  `8A919C48…` → `server.exe.bak_before_heading_20261230_121714`。
- 航向修正与 13:03 trace 验证见 `R5_STAGE5B_HEADING_REPORT.md`；干净构建部署后再删除 trace enable 文件。
- lab 回放（stage5-root-ab-server/replay）：`river ship anchors 26/26`、水边净空 356、
  共享边 7/7、共享岸边 34、最大生成面积 30.56，与改动前一致（本次只改移动船 root 输出）。

## 8. 仍待实机确认 / 已知边界

- 实机验收：旗子与船体是否同步；长距离多弯路线是否明显落后；到港（`hasRoot=false`）切换
  5A 锚点时是否还有小落点；快速 7.37 单位跳变处（18.3 s）是否仍有可感知的单帧加速。
- ab 不改变船体路线（不再拉向河道中心线）；yaw 跟随实际运动方向（河上/河下都生效）；
  停船 ≥0.2 s 后重新出发时船头在静止中直接对齐新航向，航行中转向限速 720°/s。
- 如实机仍嫌最大单帧步长 10.8 大，可在 ab 输出加 350–400 单位/s 限速（离线代价：误差 max 5.5–6.6）。
- 路线感知时间扭曲（用 `kUnitMoved` 路径取终点并按整段行程归一化）仍未实现；本轮优先解决
  root 光滑与旗子同步。
